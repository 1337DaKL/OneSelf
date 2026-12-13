#include "pch.h"
#include "Modules/Debts/DebtRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace debts {

namespace {

std::wstring Lower(std::wstring s)
{
    for (auto& c : s)
        c = static_cast<wchar_t>(::towlower(c));
    return s;
}

std::wstring Trim(const std::wstring& s)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::wstring::npos)
        return L"";
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

constexpr char kDebtSelect[] = "SELECT id, uid, direction, person, principal, start_date, due_date, rate, note FROM debts_items ";

Debt ReadDebt(one::IStatement& st)
{
    Debt d;
    d.id = st.GetInt64(0);
    d.uid = st.GetText(1);
    d.direction = DirectionFromCode(one::ToUtf8(st.GetText(2))).value_or(Direction::Owe);
    d.person = st.GetText(3);
    d.principal = st.GetInt64(4);
    d.startDate = st.GetDate(5).value_or(one::Date::Today());
    d.dueDate = st.GetDate(6);
    d.ratePct = st.GetOptDouble(7);
    d.note = st.GetText(8);
    return d;
}

Payment ReadPayment(one::IStatement& st)
{
    Payment p;
    p.id = st.GetInt64(0);
    p.uid = st.GetText(1);
    p.debtId = st.GetInt64(2);
    p.date = st.GetDate(3).value_or(one::Date::Today());
    p.amount = st.GetInt64(4);
    p.note = st.GetText(5);
    return p;
}

constexpr char kPaySelect[] = "SELECT id, uid, debt_id, pay_date, amount, note FROM debts_payments ";

} // namespace

const wchar_t* DirectionLabel(Direction d)
{
    return d == Direction::Owe ? L"Mình nợ" : L"Họ nợ mình";
}

const char* DirectionCode(Direction d)
{
    return d == Direction::Owe ? "owe" : "lent";
}

std::optional<Direction> DirectionFromCode(const std::string& c)
{
    if (c == "owe")
        return Direction::Owe;
    if (c == "lent")
        return Direction::Lent;
    return std::nullopt;
}

int DefaultQuyIndex(const std::vector<QuyOption>& quy)
{
    int best = quy.empty() ? -1 : 0;
    for (size_t i = 0; i < quy.size(); ++i) {
        std::wstring lo = quy[i].name;
        if (!lo.empty())
            ::CharLowerBuffW(lo.data(), static_cast<DWORD>(lo.size()));
        if (lo.find(L"dự phòng") != std::wstring::npos)
            return static_cast<int>(i);
        if (best >= 0 && quy[i].Remaining() > quy[static_cast<size_t>(best)].Remaining())
            best = static_cast<int>(i);
    }
    return best;
}

std::vector<QuyOption> DebtRepository::Quy()
{
    std::vector<QuyOption> v;
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('bud_items', 'bud_limits', 'fin_transactions', 'fin_budget_items')") < 4)
        return v;
    const one::Date today = one::Date::Today();
    wchar_t mk[16];
    swprintf_s(mk, L"%04d-%02d", today.y, today.m);
    auto st = db.Prepare("SELECT i.uid, i.name, COALESCE(l.amount, 0) FROM bud_items i LEFT JOIN bud_limits l ON l.item_uid = i.uid AND l.month = ?1 "
                         "WHERE i.active = 1 AND i.kind = 'spend' ORDER BY i.sort_order, i.name");
    st->Bind(1, std::wstring(mk));
    while (st->Step())
        v.push_back({ st->GetText(0), st->GetText(1), st->GetInt64(2), 0 });
    for (auto& q : v) {
        auto sp = db.Prepare("SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                             "WHERE t.kind = 'expense' AND fi.uid = ?1 AND substr(t.txn_date, 1, 7) = ?2");
        sp->Bind(1, q.uid).Bind(2, std::wstring(mk));
        if (sp->Step())
            q.spent = sp->GetInt64(0);
    }
    return v;
}

void DebtRepository::RequireQuy(const std::wstring& quyUid, int64_t amount)
{
    if (quyUid.empty())
        throw one::Error(L"Chọn quỹ để lấy tiền (thêm quỹ trong module Chia tiêu dùng nếu chưa có)");
    for (const auto& q : Quy())
        if (q.uid == quyUid) {
            if (amount > q.Remaining())
                throw one::Error(L"Quỹ \"" + q.name + L"\" tháng này chỉ còn " + one::FormatMoney(q.Remaining()) + L", không đủ " + one::FormatMoney(amount) +
                                 L". Chọn quỹ khác hoặc chia thêm tiền vào quỹ này ở Chia tiêu dùng.");
            return;
        }
    throw one::Error(L"Không tìm thấy quỹ đã chọn");
}

void DebtRepository::CashOut(int64_t amount, const std::wstring& quyUid, const std::wstring& description)
{
    core_.Events().Publish({ "debts.cash.out", L"", one::Json{ { "amount", amount }, { "item", one::ToUtf8(quyUid) }, { "description", one::ToUtf8(description) } } });
}

void DebtRepository::CashIn(int64_t amount, const std::wstring& source, const std::wstring& description)
{
    core_.Events().Publish({ "debts.cash.in", L"", one::Json{ { "amount", amount }, { "source", one::ToUtf8(source) }, { "description", one::ToUtf8(description) } } });
}

void DebtRepository::Publish()
{
    core_.Events().Publish({ "debts.changed", L"", one::Json::object() });
}

DebtRow DebtRepository::MakeRow(const Debt& d, const std::vector<Payment>& pays) const
{
    DebtRow r;
    r.debt = d;
    std::vector<Payment> sorted = pays;
    std::sort(sorted.begin(), sorted.end(), [](const Payment& a, const Payment& b) { return a.date < b.date; });
    int64_t balance = d.principal;
    one::Date last = d.startDate;
    double interest = 0;
    const double rate = d.ratePct.value_or(0);
    for (const auto& p : sorted) {
        r.paid += p.amount;
        if (rate > 0) {
            const int64_t days = (std::max)(static_cast<int64_t>(0), p.date.ToSerial() - last.ToSerial());
            interest += static_cast<double>(balance) * rate / 100.0 * static_cast<double>(days) / 365.0;
        }
        balance -= p.amount;
        last = p.date;
    }
    r.remaining = (std::max)(static_cast<int64_t>(0), d.principal - r.paid);
    const one::Date today = one::Date::Today();
    if (rate > 0 && balance > 0) {
        const int64_t days = (std::max)(static_cast<int64_t>(0), today.ToSerial() - last.ToSerial());
        interest += static_cast<double>(balance) * rate / 100.0 * static_cast<double>(days) / 365.0;
    }
    r.interest = static_cast<int64_t>(std::llround(interest));
    if (d.dueDate) {
        r.daysToDue = static_cast<int>(d.dueDate->ToSerial() - today.ToSerial());
        r.overdue = !r.closed() && r.daysToDue < 0;
    }
    return r;
}

std::vector<DebtRow> DebtRepository::Debts(const Filter& f)
{
    std::map<int64_t, std::vector<Payment>> pays;
    {
        auto st = core_.Db().Prepare(std::string(kPaySelect) + "ORDER BY pay_date, id");
        while (st->Step()) {
            Payment p = ReadPayment(*st);
            pays[p.debtId].push_back(std::move(p));
        }
    }
    std::vector<DebtRow> out;
    const std::wstring needle = Lower(f.search);
    auto st = core_.Db().Prepare(std::string(kDebtSelect));
    while (st->Step()) {
        Debt d = ReadDebt(*st);
        if (f.direction && d.direction != *f.direction)
            continue;
        if (!needle.empty() && Lower(d.person + L" " + d.note).find(needle) == std::wstring::npos)
            continue;
        DebtRow r = MakeRow(d, pays[d.id]);
        if (f.status == Filter::Status::Open && r.closed())
            continue;
        if (f.status == Filter::Status::Closed && !r.closed())
            continue;
        out.push_back(std::move(r));
    }
    // Chưa trả hết trước; quá hạn / gần hạn trước; không hạn sau; rồi theo tên người.
    std::sort(out.begin(), out.end(), [](const DebtRow& a, const DebtRow& b) {
        if (a.closed() != b.closed())
            return !a.closed();
        const bool ad = a.debt.dueDate.has_value(), bd = b.debt.dueDate.has_value();
        if (ad != bd)
            return ad;
        if (ad && bd && a.daysToDue != b.daysToDue)
            return a.daysToDue < b.daysToDue;
        return Lower(a.debt.person) < Lower(b.debt.person);
    });
    return out;
}

std::optional<DebtRow> DebtRepository::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kDebtSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    Debt d = ReadDebt(*st);
    return MakeRow(d, Payments(id));
}

std::optional<DebtRow> DebtRepository::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kDebtSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    Debt d = ReadDebt(*st);
    return MakeRow(d, Payments(d.id));
}

int64_t DebtRepository::Save(Debt d)
{
    d.person = Trim(d.person);
    d.note = Trim(d.note);
    if (d.person.empty())
        throw one::Error(L"Chưa nhập tên người");
    if (d.principal <= 0 || d.principal > 1000000000000LL)
        throw one::Error(L"Số tiền phải lớn hơn 0");
    if (!d.startDate.IsValid())
        throw one::Error(L"Ngày vay không hợp lệ");
    if (d.dueDate && (!d.dueDate->IsValid() || *d.dueDate < d.startDate))
        throw one::Error(L"Hạn trả không được trước ngày vay");
    if (d.ratePct && (*d.ratePct < 0 || *d.ratePct > 1000))
        throw one::Error(L"Lãi suất phải từ 0 đến 1000 %/năm");
    if (d.id == 0 && d.direction == Direction::Lent)
        RequireQuy(d.quyUid, d.principal);   // cho người khác vay: tiền lấy từ một quỹ (mặc định Dự phòng tháng)

    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    const std::wstring desc = std::wstring(DirectionLabel(d.direction)) + L" · " + d.person + L" · " + one::FormatMoney(d.principal);
    if (d.id == 0) {
        if (d.uid.empty())
            d.uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO debts_items(uid, direction, person, principal, start_date, due_date, rate, note, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?9)");
        st->Bind(1, d.uid);
        st->BindUtf8(2, DirectionCode(d.direction));
        st->Bind(3, d.person).Bind(4, d.principal).BindDate(5, d.startDate).BindDate(6, d.dueDate).BindOpt(7, d.ratePct);
        st->Bind(8, d.note).Bind(9, now);
        st->Step();
        d.id = db.LastInsertId();
        core_.History().Record(L"debt", d.uid, one::ChangeAction::Create, L"Khoản nợ", L"", desc);
        if (d.direction == Direction::Lent)
            CashOut(d.principal, d.quyUid, L"Cho " + d.person + L" vay");   // chi từ quỹ
        else
            CashIn(d.principal, L"Vay nợ", L"Vay " + d.person);           // mình đi vay: tiền về Chờ chia
    } else {
        auto old = Get(d.id);
        if (!old)
            throw one::Error(L"Khoản này không còn tồn tại");
        if (d.principal < old->paid)
            throw one::Error(L"Số tiền gốc không được nhỏ hơn tổng đã trả (" + one::FormatMoney(old->paid) + L")");
        d.uid = old->debt.uid;
        auto st = db.Prepare(
            "UPDATE debts_items SET direction = ?2, person = ?3, principal = ?4, start_date = ?5, due_date = ?6, rate = ?7, "
            "note = ?8, updated_at = ?9 WHERE id = ?1");
        st->Bind(1, d.id);
        st->BindUtf8(2, DirectionCode(d.direction));
        st->Bind(3, d.person).Bind(4, d.principal).BindDate(5, d.startDate).BindDate(6, d.dueDate).BindOpt(7, d.ratePct);
        st->Bind(8, d.note).Bind(9, now);
        st->Step();
        core_.History().Record(L"debt", d.uid, one::ChangeAction::Update, L"Khoản nợ",
                               std::wstring(DirectionLabel(old->debt.direction)) + L" · " + old->debt.person + L" · " + one::FormatMoney(old->debt.principal), desc);
    }
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
    return d.id;
}

void DebtRepository::Delete(int64_t id)
{
    auto old = Get(id);
    if (!old)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto p = db.Prepare("DELETE FROM debts_payments WHERE debt_id = ?1");
    p->Bind(1, id);
    p->Step();
    auto st = db.Prepare("DELETE FROM debts_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"debt", old->debt.uid, one::ChangeAction::Delete, L"Khoản nợ",
                           std::wstring(DirectionLabel(old->debt.direction)) + L" · " + old->debt.person + L" · " + one::FormatMoney(old->debt.principal), L"");
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
}

std::vector<Payment> DebtRepository::Payments(int64_t debtId)
{
    std::vector<Payment> v;
    auto st = core_.Db().Prepare(std::string(kPaySelect) + "WHERE debt_id = ?1 ORDER BY pay_date DESC, id DESC");
    st->Bind(1, debtId);
    while (st->Step())
        v.push_back(ReadPayment(*st));
    return v;
}

int64_t DebtRepository::AddPayment(Payment p)
{
    auto debt = Get(p.debtId);
    if (!debt)
        throw one::Error(L"Khoản nợ không còn tồn tại");
    if (p.amount <= 0)
        throw one::Error(L"Số tiền trả phải lớn hơn 0");
    if (p.amount > debt->remaining)
        throw one::Error(L"Số tiền lớn hơn số còn lại (" + one::FormatMoney(debt->remaining) + L")");
    if (!p.date.IsValid())
        throw one::Error(L"Ngày không hợp lệ");
    p.note = Trim(p.note);
    if (debt->debt.direction == Direction::Owe)
        RequireQuy(p.quyUid, p.amount);   // mình trả nợ: lấy từ một quỹ (mặc định Dự phòng tháng)
    auto& db = core_.Db();
    one::Transaction tx(db);
    if (p.uid.empty())
        p.uid = one::NewUid();
    auto st = db.Prepare("INSERT INTO debts_payments(uid, debt_id, pay_date, amount, note, created_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    st->Bind(1, p.uid).Bind(2, p.debtId).BindDate(3, p.date).Bind(4, p.amount).Bind(5, p.note).Bind(6, one::NowIso());
    st->Step();
    p.id = db.LastInsertId();
    const bool paidOff = debt->remaining - p.amount <= 0;
    core_.History().Record(L"debt", debt->debt.uid, one::ChangeAction::Update, debt->debt.direction == Direction::Owe ? L"Đã trả" : L"Đã thu",
                           L"", debt->debt.person + L" · " + one::FormatMoney(p.amount) + (paidOff ? L" · hết nợ" : L""));
    if (debt->debt.direction == Direction::Lent)
        CashIn(p.amount, L"Thu hồi nợ", debt->debt.person + L" trả nợ");        // họ trả: về thẳng Chờ chia
    else
        CashOut(p.amount, p.quyUid, L"Trả nợ " + debt->debt.person);            // mình trả: chi từ quỹ
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
    return p.id;
}

void DebtRepository::DeletePayment(int64_t paymentId)
{
    auto& db = core_.Db();
    auto st0 = db.Prepare(std::string(kPaySelect) + "WHERE id = ?1");
    st0->Bind(1, paymentId);
    if (!st0->Step())
        return;
    const Payment p = ReadPayment(*st0);
    auto debt = Get(p.debtId);
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM debts_payments WHERE id = ?1");
    st->Bind(1, paymentId);
    st->Step();
    if (debt)
        core_.History().Record(L"debt", debt->debt.uid, one::ChangeAction::Update, L"Xóa lần trả", one::FormatMoney(p.amount), L"");
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
}

std::vector<std::wstring> DebtRepository::Persons()
{
    std::vector<std::wstring> v;
    auto st = core_.Db().Prepare("SELECT person FROM debts_items GROUP BY person ORDER BY MAX(updated_at) DESC");
    while (st->Step())
        v.push_back(st->GetText(0));
    return v;
}

std::vector<PersonNet> DebtRepository::PersonNets()
{
    std::map<std::wstring, PersonNet> m;
    Filter f;
    f.status = Filter::Status::Open;
    for (const auto& r : Debts(f)) {
        const std::wstring key = Lower(r.debt.person);
        auto& p = m[key];
        if (p.person.empty())
            p.person = r.debt.person;
        p.net += r.debt.direction == Direction::Lent ? r.remaining : -r.remaining;
        ++p.count;
    }
    std::vector<PersonNet> out;
    for (auto& kv : m)
        out.push_back(std::move(kv.second));
    std::sort(out.begin(), out.end(), [](const PersonNet& a, const PersonNet& b) { return std::llabs(a.net) > std::llabs(b.net); });
    return out;
}

Totals DebtRepository::Summarize()
{
    Totals t;
    Filter f;
    f.status = Filter::Status::Open;
    for (const auto& r : Debts(f)) {
        if (r.debt.direction == Direction::Owe) {
            t.oweRemaining += r.remaining;
            ++t.oweCount;
        } else {
            t.lentRemaining += r.remaining;
            ++t.lentCount;
        }
        if (r.overdue)
            ++t.overdueCount;
        else if (r.debt.dueDate && r.daysToDue >= 0 && r.daysToDue <= 7)
            ++t.dueSoonCount;
    }
    const one::Date today = one::Date::Today();
    auto st = core_.Db().Prepare("SELECT COALESCE(SUM(amount), 0) FROM debts_payments WHERE pay_date >= ?1 AND pay_date <= ?2");
    st->BindDate(1, today.FirstOfMonth()).BindDate(2, today);
    if (st->Step())
        t.paidThisMonth = st->GetInt64(0);
    return t;
}

// Nhắc trước hạn 3 ngày và đúng ngày hạn, chỉ cho khoản chưa trả hết và chưa quá hạn. Idempotent.
void DebtRepository::SyncReminders()
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"debt:");
    const one::Date today = one::Date::Today();
    Filter f;
    f.status = Filter::Status::Open;
    for (const auto& r : Debts(f)) {
        if (!r.debt.dueDate || r.daysToDue < 0)
            continue;
        const bool owe = r.debt.direction == Direction::Owe;
        const std::wstring title = owe ? L"Sắp đến hạn trả nợ" : L"Sắp đến hạn thu nợ";
        const std::wstring msg = owe ? L"Trả " + r.debt.person + L" " + one::FormatMoney(r.remaining)
                                     : r.debt.person + L" nợ bạn " + one::FormatMoney(r.remaining);
        for (int lead : { 3, 0 }) {
            if (lead > r.daysToDue)
                continue;
            one::ReminderSpec s;
            s.refKey = L"debt:" + r.debt.uid + (lead ? L":lead" : L":day");
            s.title = lead ? title : (owe ? L"Hôm nay đến hạn trả nợ" : L"Hôm nay đến hạn thu nợ");
            s.message = msg;
            s.kind = one::ReminderKind::BeforeDue;
            s.date = *r.debt.dueDate;
            s.leadDays = lead;
            s.minuteOfDay = 9 * 60;
            s.onClick = one::OpenTarget{ kModuleId, {} };
            rem.Upsert(s);
        }
    }
    (void)today;
}

void DebtRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM debts_payments; DELETE FROM debts_items;");
    try {
        SyncReminders();
    } catch (...) {
    }
    Publish();
}

} // namespace debts
