#include "pch.h"
#include "Modules/Finance/Service/TelegramIntake.h"
#include "Modules/Finance/Service/FinanceService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"

namespace finance {

namespace {

std::wstring Trim(std::wstring s)
{
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && iswspace(s[i]))
        ++i;
    return s.substr(i);
}

// Chữ thường, bỏ dấu tiếng Việt (mỗi ký tự đổi 1-1, độ dài không đổi): "Tiền Phòng Trọ" -> "tien phong tro".
std::wstring Fold(std::wstring s)
{
    if (!s.empty())
        ::CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    static const struct { const wchar_t* from; wchar_t to; } kMap[] = {
        { L"àáạảãâầấậẩẫăằắặẳẵ", L'a' }, { L"èéẹẻẽêềếệểễ", L'e' }, { L"ìíịỉĩ", L'i' },
        { L"òóọỏõôồốộổỗơờớợởỡ", L'o' }, { L"ùúụủũưừứựửữ", L'u' }, { L"ỳýỵỷỹ", L'y' }, { L"đ", L'd' },
    };
    for (auto& ch : s)
        for (const auto& m : kMap)
            if (wcschr(m.from, ch)) {
                ch = m.to;
                break;
            }
    return s;
}

std::vector<std::wstring> Lines(const std::wstring& text)
{
    std::vector<std::wstring> v;
    std::wstring cur;
    for (wchar_t c : text) {
        if (c == L'\n' || c == L'\r') {
            if (!cur.empty())
                v.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty())
        v.push_back(cur);
    return v;
}

std::vector<std::wstring> Tokens(const std::wstring& s)
{
    std::vector<std::wstring> v;
    std::wstring cur;
    for (wchar_t c : s) {
        if (iswspace(c)) {
            if (!cur.empty())
                v.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty())
        v.push_back(cur);
    return v;
}

// "Khóa : giá trị" -> (khóa đã bỏ dấu, giá trị). Không có dấu ':' thì tách ở khoảng trắng đầu tiên.
bool SplitKeyValue(const std::wstring& line, std::wstring& key, std::wstring& value)
{
    size_t pos = line.find(L':');
    if (pos == std::wstring::npos)
        pos = line.find_first_of(L" \t");
    if (pos == std::wstring::npos)
        return false;
    key = Fold(Trim(line.substr(0, pos)));
    value = Trim(line.substr(pos + 1));
    return !key.empty();
}

std::vector<BudgetItem> ActiveFunds(FinanceService& svc)
{
    std::vector<BudgetItem> v;
    for (const auto& b : svc.Budgets())
        if (b.active)
            v.push_back(b);
    return v;
}

// "Q1 = Tiền phòng trọ" mỗi quỹ một dòng; mã = thứ tự trong danh sách quỹ đang dùng.
std::wstring FundCodes(FinanceService& svc)
{
    std::wstring s;
    int i = 0;
    for (const auto& b : ActiveFunds(svc))
        s += (s.empty() ? L"" : L"\n") + std::wstring(L"Q") + std::to_wstring(++i) + L" = " + b.name;
    return s;
}

std::wstring Help(FinanceService& svc)
{
    std::wstring t = L"Chưa hiểu tin nhắn. Gửi nhanh theo mẫu:\n"
                     L"T 10000000 N Lương MT tiền lương\n"
                     L"C 50000 Q1 MT ăn sáng\n\n"
                     L"T = thu, C = chi, N = nguồn thu, Q = quỹ (số), MT = mô tả. N và MT có thể bỏ.";
    try {
        const std::wstring codes = FundCodes(svc);
        if (!codes.empty())
            t += L"\n\nMã quỹ:\n" + codes;
    } catch (const std::exception&) {
    }
    return t;
}

struct Entry {
    bool         income = false;
    int64_t      amount = 0;
    std::wstring fundName, source, desc;
    int          fundCode = 0;   // Q<số>; 0 = không có
};

// Mẫu nhanh: "T 10000 N nguồn MT mô tả" / "C 100000 Q1 MT mô tả". Trả false nếu không phải dạng này.
bool ParseShort(const std::wstring& text, Entry& e, std::wstring& error)
{
    const std::wstring t = Trim(text);
    const size_t sp = t.find_first_of(L" \t\r\n:");
    if (sp == std::wstring::npos)
        return false;
    const std::wstring first = Fold(t.substr(0, sp));
    if (first != L"t" && first != L"c")
        return false;
    e.income = first == L"t";
    std::wstring rest = Trim(t.substr(sp));
    if (!rest.empty() && rest[0] == L':')
        rest = Trim(rest.substr(1));
    if (rest.empty())
        return false;

    // Tìm "MT" (đứng riêng, theo sau là ':' hoặc khoảng trắng): từ đó đến hết tin là mô tả.
    const std::wstring folded = Fold(rest);
    std::wstring head = rest;
    for (size_t i = 0; i + 1 < folded.size(); ++i) {
        if (folded[i] != L'm' || folded[i + 1] != L't' || (i > 0 && !iswspace(folded[i - 1])))
            continue;
        size_t j = i + 2;
        if (j < folded.size() && folded[j] != L':' && !iswspace(folded[j]))
            continue;   // "mtxx" không phải marker
        while (j < folded.size() && iswspace(folded[j]))
            ++j;
        if (j < folded.size() && folded[j] == L':')
            ++j;
        head = rest.substr(0, i);
        e.desc = Trim(rest.substr(j));
        break;
    }
    auto toks = Tokens(head);
    if (toks.empty())
        return false;
    const auto amount = one::ParseMoney(toks[0]);
    if (!amount || *amount <= 0) {
        error = L"Số tiền chưa đúng: \"" + toks[0] + L"\". Ví dụ: 10000, 50k, 2tr.";
        return true;
    }
    e.amount = *amount;
    bool inSource = false;
    std::wstring extra;
    for (size_t i = 1; i < toks.size(); ++i) {
        const std::wstring f = Fold(toks[i]);
        const bool isCode = f.size() >= 2 && f[0] == L'q' && f.find_first_not_of(L"0123456789", 1) == std::wstring::npos;
        if (f == L"n") {
            inSource = true;
        } else if (isCode) {
            e.fundCode = _wtoi(f.c_str() + 1);
            inSource = false;
        } else if (inSource) {
            e.source += (e.source.empty() ? L"" : L" ") + toks[i];
        } else {
            extra += (extra.empty() ? L"" : L" ") + toks[i];   // từ lạ: coi là phần đầu của mô tả
        }
    }
    if (!extra.empty())
        e.desc = e.desc.empty() ? extra : extra + L" " + e.desc;
    return true;
}

// Mẫu đầy đủ nhiều dòng: "Thu : ..." / "Chi : ..." + "Quỹ :" + "Nguồn :" + "Mô tả :".
bool ParseLong(const std::wstring& text, Entry& e, std::wstring& error)
{
    const auto lines = Lines(text);
    if (lines.empty())
        return false;
    std::wstring kindKey, amountText;
    if (!SplitKeyValue(lines[0], kindKey, amountText) || (kindKey != L"thu" && kindKey != L"chi"))
        return false;
    e.income = kindKey == L"thu";
    const auto amount = one::ParseMoney(amountText);
    if (!amount || *amount <= 0) {
        error = L"Số tiền chưa đúng: \"" + amountText + L"\". Ví dụ: 10.000.000đ, 500k, 2tr.";
        return true;
    }
    e.amount = *amount;
    for (size_t i = 1; i < lines.size(); ++i) {
        std::wstring k, v;
        if (SplitKeyValue(lines[i], k, v) && (k == L"quy" || k == L"nguon" || k == L"mo ta" || k == L"mota" || k == L"ghi chu" || k == L"noi dung")) {
            if (k == L"quy")
                e.fundName = v;
            else if (k == L"nguon")
                e.source = v;
            else
                e.desc = v;
        } else {
            e.desc += (e.desc.empty() ? L"" : L" ") + Trim(lines[i]);
        }
    }
    return true;
}

} // namespace

std::vector<std::wstring> ActiveFundNames(FinanceService& svc)
{
    std::vector<std::wstring> v;
    for (const auto& b : ActiveFunds(svc))
        v.push_back(b.name);
    return v;
}

std::wstring DescribeFundChanges(const std::vector<std::wstring>& before, const std::vector<std::wstring>& after)
{
    if (before.empty() || before == after)
        return {};   // lần đồng bộ đầu tiên / không đổi: không làm phiền
    const bool appended = after.size() > before.size() && std::equal(before.begin(), before.end(), after.begin());
    std::wstring t;
    if (appended) {
        t = L"🆕 Quỹ mới:";
        for (size_t i = before.size(); i < after.size(); ++i)
            t += L"\nQ" + std::to_wstring(i + 1) + L" = " + after[i];
        t += L"\nGhi chi vào quỹ này: C 50000 Q" + std::to_wstring(before.size() + 1) + L" MT mô tả";
        return t;
    }
    t = L"🔄 Danh sách quỹ đã thay đổi, mã quỹ hiện tại:";
    for (size_t i = 0; i < after.size(); ++i)
        t += L"\nQ" + std::to_wstring(i + 1) + L" = " + after[i];
    return t;
}

std::wstring BuildDailyReminder(FinanceService& svc, const one::Date& today)
{
    std::wstring t = L"☀️ Chào buổi sáng! Hôm nay bạn thu chi như thế nào? Nhắn nhanh theo mẫu:\n\n"
                     L"T 10000000 N Lương MT tiền lương\n"
                     L"C 50000 Q1 MT ăn sáng\n\n"
                     L"T = thu, C = chi, N = nguồn thu, Q = quỹ (số), MT = mô tả. N và MT có thể bỏ.";
    try {
        const std::wstring codes = FundCodes(svc);
        if (!codes.empty())
            t += L"\n\nMã quỹ:\n" + codes;
        const one::Date y = today.AddDays(-1);
        if (y.y == today.y && y.m == today.m) {   // tháng trước đã khóa nên chỉ tổng kết hôm qua khi cùng tháng
            int64_t in = 0, out = 0;
            int n = 0;
            for (const auto& x : svc.Transactions(y.y * 100 + y.m, std::nullopt)) {
                if (!(x.date == y))
                    continue;
                ++n;
                if (x.kind == TxnKind::Income)
                    in += x.amount;
                else if (x.kind == TxnKind::Expense)
                    out += x.amount;
            }
            t += n == 0 ? L"\n\nHôm qua bạn chưa ghi giao dịch nào."
                        : L"\n\nHôm qua: thu " + one::FormatMoney(in) + L", chi " + one::FormatMoney(out) + L".";
        }
    } catch (const std::exception&) {
        // lời nhắc vẫn gửi được dù không đọc được số liệu
    }
    return t;
}

std::wstring HandleTelegramText(FinanceService& svc, const std::wstring& text, const one::Date& when)
{
    Entry e;
    std::wstring error;
    if (!ParseShort(text, e, error) && !ParseLong(text, e, error))
        return Help(svc);
    if (!error.empty())
        return error;

    const one::Date today = one::Date::Today();
    if (!when.IsValid() || when.y != today.y || when.m != today.m)
        return L"Tin nhắn thuộc tháng đã khóa (" + (when.IsValid() ? when.ToDisplay() : std::wstring(L"không rõ ngày")) + L"). Thu-Chi chỉ ghi cho tháng hiện tại; vào OneSelf nhập tay nếu cần.";

    try {
        Transaction t;
        t.amount = e.amount;
        t.date = when;
        t.description = e.desc;
        std::wstring where;
        if (e.income) {
            t.kind = TxnKind::Income;
            t.toFund = svc.PendingFundId();
            t.incomeSource = svc.EnsureIncomeSource(e.source.empty() ? L"Telegram" : e.source);
            where = L"vào Chờ chia" + (e.source.empty() ? std::wstring() : L" (nguồn " + e.source + L")");
        } else {
            const auto funds = ActiveFunds(svc);
            const std::wstring codes = FundCodes(svc);
            const BudgetItem* pick = nullptr;
            if (e.fundCode > 0) {
                if (e.fundCode > static_cast<int>(funds.size()))
                    throw one::Error(L"Không có quỹ Q" + std::to_wstring(e.fundCode) + L". Mã quỹ:\n" + codes);
                pick = &funds[static_cast<size_t>(e.fundCode - 1)];
            } else if (!e.fundName.empty()) {
                const std::wstring want = Fold(e.fundName);
                std::vector<const BudgetItem*> hits;
                for (const auto& b : funds) {
                    const std::wstring f = Fold(b.name);
                    if (f == want) {
                        hits.assign(1, &b);
                        break;
                    }
                    if (want.size() >= 3 && (f.find(want) != std::wstring::npos || want.find(f) != std::wstring::npos))
                        hits.push_back(&b);
                }
                if (hits.size() != 1)
                    throw one::Error((hits.empty() ? L"Không tìm thấy quỹ \"" : L"Có nhiều quỹ khớp \"") + e.fundName + L"\". Mã quỹ:\n" + codes);
                pick = hits[0];
            } else {
                throw one::Error(L"Thiếu quỹ (Q1, Q2...). Mã quỹ:\n" + codes);
            }
            t.kind = TxnKind::Expense;
            t.fromFund = svc.PendingFundId();
            t.budgetItem = pick->id;
            where = L"từ quỹ " + pick->name;
        }
        svc.SaveTransaction(t);
        return L"✅ Đã ghi " + std::wstring(e.income ? L"Thu " : L"Chi ") + one::FormatMoney(e.amount) + L" " + where + L" (" + when.ToDisplay() + L")" +
               (e.desc.empty() ? L"" : L"\n" + e.desc);
    } catch (const std::exception& ex) {
        return L"❌ Không ghi được: " + one::WhatW(ex);
    }
}

} // namespace finance
