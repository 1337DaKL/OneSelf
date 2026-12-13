#include "pch.h"
#include "Modules/Savings/SavingsRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>
#include <cmath>

namespace savings {

namespace {

std::wstring Trim(const std::wstring& s)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::wstring::npos)
        return L"";
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

constexpr char kDepSelect[] =
    "SELECT id, uid, name, place, kind, principal, rate, term_months, start_date, closed, closed_date, actual_interest, note, funded FROM sav_deposits ";

Deposit ReadDeposit(one::IStatement& st)
{
    Deposit d;
    d.id = st.GetInt64(0);
    d.uid = st.GetText(1);
    d.name = st.GetText(2);
    d.place = st.GetText(3);
    d.kind = st.GetText(4) == L"flexible" ? DepositKind::Flexible : DepositKind::Term;
    d.principal = st.GetInt64(5);
    d.rate = st.GetOptDouble(6).value_or(0);
    d.termMonths = st.GetInt(7);
    d.start = st.GetDate(8).value_or(one::Date::Today());
    d.closed = st.GetInt(9) != 0;
    d.closedDate = st.GetDate(10);
    d.actualInterest = st.GetInt64(11);
    d.note = st.GetText(12);
    d.funded = st.GetInt(13) != 0;
    return d;
}

} // namespace

int64_t InterestFor(int64_t principal, double rate, int64_t days)
{
    if (days <= 0 || principal <= 0 || rate <= 0)
        return 0;
    return static_cast<int64_t>(std::llround(static_cast<double>(principal) * rate / 100.0 * static_cast<double>(days) / 365.0));
}

const wchar_t* KindLabel(DepositKind k)
{
    return k == DepositKind::Term ? L"Có kỳ hạn" : L"Không kỳ hạn";
}

void SavingsRepository::Publish()
{
    core_.Events().Publish({ "savings.changed", L"", one::Json::object() });
}

DepositRow SavingsRepository::MakeDepositRow(const Deposit& d)
{
    DepositRow r;
    r.d = d;
    const one::Date today = one::Date::Today();
    if (d.kind == DepositKind::Term && d.termMonths > 0 && d.start.IsValid())
        r.maturity = d.start.AddMonths(d.termMonths);
    if (r.maturity) {
        r.daysToMaturity = static_cast<int>(r.maturity->ToSerial() - today.ToSerial());
        r.matured = !d.closed && r.daysToMaturity <= 0;
    }
    if (d.closed) {
        r.accrued = d.actualInterest;
    } else {
        int64_t end = today.ToSerial();
        if (r.maturity)
            end = (std::min)(end, r.maturity->ToSerial());   // quá đáo hạn không tính thêm (không tái tục)
        r.accrued = InterestFor(d.principal, d.rate, end - d.start.ToSerial());
    }
    if (d.closed) {
        r.interest = d.actualInterest;
    } else if (r.maturity) {
        r.interest = InterestFor(d.principal, d.rate, r.maturity->ToSerial() - d.start.ToSerial());
    } else {
        r.interest = InterestFor(d.principal, d.rate, today.ToSerial() - d.start.ToSerial());
    }
    return r;
}

std::vector<DepositRow> SavingsRepository::Deposits(bool openOnly)
{
    std::vector<Deposit> list;
    {
        auto st = core_.Db().Prepare(std::string(kDepSelect) + (openOnly ? "WHERE closed = 0 " : "") + "ORDER BY closed, start_date DESC");
        while (st->Step())
            list.push_back(ReadDeposit(*st));
    }
    std::vector<DepositRow> out;
    for (const auto& d : list)
        out.push_back(MakeDepositRow(d));
    std::stable_sort(out.begin(), out.end(), [](const DepositRow& a, const DepositRow& b) {
        if (a.d.closed != b.d.closed)
            return !a.d.closed;
        const bool am = a.maturity.has_value(), bm = b.maturity.has_value();
        if (am != bm)
            return am;
        if (am && bm)
            return a.daysToMaturity < b.daysToMaturity;
        return false;
    });
    return out;
}

std::optional<DepositRow> SavingsRepository::GetDeposit(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kDepSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return MakeDepositRow(ReadDeposit(*st));
}

std::optional<DepositRow> SavingsRepository::FindDepositByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kDepSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return MakeDepositRow(ReadDeposit(*st));
}

int64_t SavingsRepository::SaveDepositUnfunded(Deposit d)
{
    legacy_ = true;
    try {
        const int64_t id = SaveDeposit(std::move(d));
        legacy_ = false;
        return id;
    } catch (...) {
        legacy_ = false;
        throw;
    }
}

int64_t SavingsRepository::SaveDeposit(Deposit d)
{
    d.name = Trim(d.name);
    d.place = Trim(d.place);
    d.note = Trim(d.note);
    if (d.name.empty())
        throw one::Error(L"Chưa nhập tên sổ");
    if (d.principal <= 0 || d.principal > 1000000000000LL)
        throw one::Error(L"Tiền gốc phải lớn hơn 0");
    if (d.rate < 0 || d.rate > 100)
        throw one::Error(L"Lãi suất phải từ 0 đến 100 %/năm");
    if (!d.start.IsValid())
        throw one::Error(L"Ngày gửi không hợp lệ");
    if (d.kind == DepositKind::Term && (d.termMonths < 1 || d.termMonths > 600))
        throw one::Error(L"Kỳ hạn phải từ 1 đến 600 tháng");
    if (d.kind == DepositKind::Flexible)
        d.termMonths = 0;
    // Sổ mới chỉ gửi được bằng số tiền đã chia cho quỹ Tiết kiệm; sổ đã có (funded) sửa gốc thì cũng không vượt số còn lại.
    if (legacy_) {
        // sổ cũ: không kiểm tra, giữ nguyên trạng thái funded hiện có
    } else if (d.id == 0) {
        d.funded = true;
        const int64_t avail = AvailableToDeposit();
        if (d.principal > avail)
            throw one::Error(L"Số tiền gửi vượt số tiền được chia cho Tiết kiệm (còn " + one::FormatMoney(avail) + L"). Vào Chia tiêu dùng để chia thêm vào quỹ Tiết kiệm.");
    } else if (auto old = GetDeposit(d.id); old && old->d.funded) {
        d.funded = true;
        const int64_t avail = AvailableToDeposit() + old->d.principal;
        if (d.principal > avail)
            throw one::Error(L"Số tiền gửi vượt số tiền được chia cho Tiết kiệm (còn " + one::FormatMoney(avail) + L").");
    }
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    const std::string kind = d.kind == DepositKind::Term ? "term" : "flexible";
    const std::wstring desc = d.name + L" · " + one::FormatMoney(d.principal);
    if (d.id == 0) {
        if (d.uid.empty())
            d.uid = one::NewUid();
        auto st = db.Prepare("INSERT INTO sav_deposits(uid, name, place, kind, principal, rate, term_months, start_date, closed, closed_date, actual_interest, note, created_at, funded) "
                             "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14)");
        st->Bind(1, d.uid).Bind(2, d.name).Bind(3, d.place).BindUtf8(4, kind).Bind(5, d.principal).Bind(6, d.rate).Bind(7, static_cast<int64_t>(d.termMonths));
        st->BindDate(8, d.start).Bind(9, static_cast<int64_t>(d.closed ? 1 : 0)).BindDate(10, d.closedDate).Bind(11, d.actualInterest).Bind(12, d.note).Bind(13, now).Bind(14, static_cast<int64_t>(d.funded ? 1 : 0));
        st->Step();
        d.id = db.LastInsertId();
        core_.History().Record(L"deposit", d.uid, one::ChangeAction::Create, L"Sổ gửi", L"", desc);
    } else {
        auto old = GetDeposit(d.id);
        if (!old)
            throw one::Error(L"Sổ này không còn tồn tại");
        d.uid = old->d.uid;
        auto st = db.Prepare("UPDATE sav_deposits SET name = ?2, place = ?3, kind = ?4, principal = ?5, rate = ?6, term_months = ?7, start_date = ?8, note = ?9 WHERE id = ?1");
        st->Bind(1, d.id).Bind(2, d.name).Bind(3, d.place).BindUtf8(4, kind).Bind(5, d.principal).Bind(6, d.rate).Bind(7, static_cast<int64_t>(d.termMonths));
        st->BindDate(8, d.start).Bind(9, d.note);
        st->Step();
        core_.History().Record(L"deposit", d.uid, one::ChangeAction::Update, L"Sổ gửi", old->d.name + L" · " + one::FormatMoney(old->d.principal), desc);
    }
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
    return d.id;
}

void SavingsRepository::DeleteDeposit(int64_t id)
{
    auto old = GetDeposit(id);
    if (!old)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM sav_deposits WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"deposit", old->d.uid, one::ChangeAction::Delete, L"Sổ gửi", old->d.name + L" · " + one::FormatMoney(old->d.principal), L"");
    Publish();
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
}

void SavingsRepository::CloseDeposit(int64_t id, const one::Date& when, int64_t actualInterest)
{
    auto old = GetDeposit(id);
    if (!old)
        throw one::Error(L"Sổ này không còn tồn tại");
    if (old->d.closed)
        throw one::Error(L"Sổ này đã tất toán rồi");
    if (!when.IsValid() || when < old->d.start)
        throw one::Error(L"Ngày tất toán không được trước ngày gửi");
    if (actualInterest < 0)
        throw one::Error(L"Lãi không được âm");
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("UPDATE sav_deposits SET closed = 1, closed_date = ?2, actual_interest = ?3 WHERE id = ?1");
    st->Bind(1, id).BindDate(2, when).Bind(3, actualInterest);
    st->Step();
    core_.History().Record(L"deposit", old->d.uid, one::ChangeAction::Update, L"Tất toán sổ", L"",
                           old->d.name + L" · gốc " + one::FormatMoney(old->d.principal) + L" + lãi " + one::FormatMoney(actualInterest));
    Publish();
    // Tất toán: gốc + lãi quay về "Chờ chia" (Thu-Chi ghi thành một khoản thu). Chỉ gửi tên event + số liệu.
    core_.Events().Publish({ "savings.deposit.closed", L"",
                             one::Json{ { "uid", one::ToUtf8(old->d.uid) }, { "name", one::ToUtf8(old->d.name) },
                                        { "amount", old->d.funded ? actualInterest : old->d.principal + actualInterest }, { "funded", old->d.funded },
                                        { "date", when.ToIso() } } });
    tx.Commit();
    try {
        SyncReminders();
    } catch (...) {
    }
}

// Tiền trong các quỹ Tiết kiệm (Chia tiêu dùng): đã chia (cộng dồn mọi tháng) - đã chi - gốc của các sổ đã tất toán (tiền đó đã về Chờ chia).
int64_t SavingsRepository::AvailableToDeposit()
{
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('bud_limits', 'bud_items')") < 2)
        return 0;
    int64_t held = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'");
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('fin_transactions', 'fin_budget_items')") >= 2)
        held -= one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                  "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
    held -= one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 1 AND funded = 1");
    const int64_t openFunded = one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 0 AND funded = 1");
    return (std::max)(static_cast<int64_t>(0), held - openFunded);
}

Totals SavingsRepository::Summarize()
{
    Totals t;
    auto& db = core_.Db();
    t.fromBudget = AvailableToDeposit();
    for (const auto& d : Deposits(true)) {
        t.depositsPrincipal += d.d.principal;
        t.interestExpected += d.interest;
        ++t.openDeposits;
        if (d.matured)
            ++t.matured;
        else if (d.maturity && d.daysToMaturity <= 30)
            ++t.dueSoon;
    }
    return t;
}

void SavingsRepository::SyncReminders()
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"dep:");
    for (const auto& r : Deposits(true)) {
        if (!r.maturity || r.daysToMaturity < 0)
            continue;
        const std::wstring msg = r.d.name + L" · " + one::FormatMoney(r.d.principal) + L" + lãi dự kiến " + one::FormatMoney(r.interest);
        for (int lead : { 7, 0 }) {
            if (lead > r.daysToMaturity)
                continue;
            one::ReminderSpec s;
            s.refKey = L"dep:" + r.d.uid + (lead ? L":lead" : L":day");
            s.title = lead ? L"Sổ tiết kiệm sắp đáo hạn" : L"Hôm nay sổ tiết kiệm đáo hạn";
            s.message = msg;
            s.kind = one::ReminderKind::BeforeDue;
            s.date = *r.maturity;
            s.leadDays = lead;
            s.minuteOfDay = 9 * 60;
            s.onClick = one::OpenTarget{ kModuleId, {} };
            rem.Upsert(s);
        }
    }
}

bool SavingsRepository::HasLegacyData()
{
    auto& db = core_.Db();
    if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_deposits'") == 0)
        return false;
    return one::QueryInt(db, "SELECT COUNT(*) FROM fin_deposits") > 0;
}

int SavingsRepository::ImportFromFinance()
{
    int deps = 0;
    auto& db = core_.Db();
    if (!HasLegacyData())
        return 0;
    one::Transaction tx(db);
    auto st = db.Prepare("SELECT uid, name, COALESCE(place, ''), kind, principal, rate, term_months, start_date, closed, closed_date, actual_interest, COALESCE(note, '') FROM fin_deposits");
    std::vector<Deposit> deposits;
    while (st->Step()) {
        Deposit d;
        d.uid = st->GetText(0);
        d.name = st->GetText(1);
        d.place = st->GetText(2);
        d.kind = st->GetText(3) == L"flexible" ? DepositKind::Flexible : DepositKind::Term;
        d.principal = st->GetInt64(4);
        d.rate = st->GetOptDouble(5).value_or(0);
        d.termMonths = st->GetInt(6);
        d.start = st->GetDate(7).value_or(one::Date::Today());
        d.closed = st->GetInt(8) != 0;
        d.closedDate = st->GetDate(9);
        d.actualInterest = st->GetInt64(10);
        d.note = st->GetText(11);
        deposits.push_back(std::move(d));
    }
    for (Deposit& d : deposits) {
        if (FindDepositByUid(d.uid))
            continue;
        const bool closed = d.closed;
        const auto closedDate = d.closedDate;
        const int64_t interest = d.actualInterest;
        d.closed = false;
        d.closedDate.reset();
        d.id = 0;
        const int64_t id = SaveDepositUnfunded(d);
        if (closed) {
            try {
                CloseDeposit(id, closedDate.value_or(one::Date::Today()), interest);
            } catch (...) {
            }
        }
        ++deps;
    }
    tx.Commit();
    return deps;
}

void SavingsRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM sav_deposits;");
    try {
        SyncReminders();
    } catch (...) {
    }
    Publish();
}

} // namespace savings
