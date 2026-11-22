#include "pch.h"
#include "Modules/Finance/Service/DepositStore.h"
#include "Modules/Finance/Model/FinanceTypes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"

namespace finance {

namespace {
constexpr char kSelect[] =
    "SELECT id, uid, name, place, kind, principal, rate, term_months, start_date, interest_mode, rollover, fund_id, "
    "closed, closed_date, actual_interest, note FROM fin_deposits ";

Deposit Read(one::IStatement& st)
{
    Deposit d;
    d.id = st.GetInt64(0);
    d.uid = st.GetText(1);
    d.name = st.GetText(2);
    d.place = st.IsNull(3) ? L"" : st.GetText(3);
    d.kind = st.GetUtf8(4) == "flexible" ? DepositKind::Flexible : DepositKind::Term;
    d.principal = st.GetInt64(5);
    d.rate = st.GetDouble(6);
    d.termMonths = st.GetInt(7);
    if (auto s = Date::Parse(st.GetUtf8(8)))
        d.startDate = *s;
    d.mode = st.GetUtf8(9) == "monthly" ? InterestMode::Monthly : InterestMode::AtMaturity;
    d.rollover = st.GetBool(10);
    d.fundId = st.GetOptInt64(11);
    d.closed = st.GetBool(12);
    if (!st.IsNull(13))
        if (auto c = Date::Parse(st.GetUtf8(13)))
            d.closedDate = *c;
    d.actualInterest = st.GetInt64(14);
    d.note = st.IsNull(15) ? L"" : st.GetText(15);
    return d;
}
} // namespace

const char* DepositKindCode(DepositKind k) { return k == DepositKind::Flexible ? "flexible" : "term"; }
const char* InterestModeCode(InterestMode m) { return m == InterestMode::Monthly ? "monthly" : "maturity"; }
std::wstring DepositKindText(DepositKind k) { return k == DepositKind::Flexible ? L"Không kỳ hạn" : L"Có kỳ hạn"; }
std::wstring InterestModeText(InterestMode m) { return m == InterestMode::Monthly ? L"Lĩnh lãi hằng tháng" : L"Lĩnh lãi cuối kỳ"; }

std::vector<Deposit> DepositStore::List(bool includeClosed)
{
    std::vector<Deposit> v;
    auto st = core_.Db().Prepare(std::string(kSelect) + (includeClosed ? "" : "WHERE closed = 0 ") +
                                 "ORDER BY closed, start_date, id");
    while (st->Step())
        v.push_back(Read(*st));
    return v;
}

std::optional<Deposit> DepositStore::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (st->Step())
        return Read(*st);
    return std::nullopt;
}

std::optional<Deposit> DepositStore::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (st->Step())
        return Read(*st);
    return std::nullopt;
}

void DepositStore::Validate(const Deposit& d)
{
    if (d.name.empty())
        throw one::Error(L"Sổ tiết kiệm cần có tên (ví dụ \"Sổ VCB 6 tháng\").");
    if (d.principal <= 0)
        throw one::Error(L"Số tiền gốc phải lớn hơn 0.");
    if (d.rate < 0 || d.rate > 50)
        throw one::Error(L"Lãi suất phải từ 0 đến 50 %/năm.");
    if (d.kind == DepositKind::Term && (d.termMonths < 1 || d.termMonths > 120))
        throw one::Error(L"Kỳ hạn phải từ 1 đến 120 tháng.");
    if (!d.startDate.IsValid())
        throw one::Error(L"Ngày gửi không hợp lệ.");
}

int64_t DepositStore::Save(Deposit d)
{
    Validate(d);
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    const bool create = d.id == 0;
    if (create) {
        if (d.uid.empty())
            d.uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO fin_deposits(uid, name, place, kind, principal, rate, term_months, start_date, interest_mode, "
            "rollover, fund_id, closed, closed_date, actual_interest, note, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?16)");
        st->Bind(1, d.uid).Bind(2, d.name).Bind(3, d.place).BindUtf8(4, DepositKindCode(d.kind)).Bind(5, d.principal)
            .Bind(6, d.rate).Bind(7, d.termMonths).BindDate(8, d.startDate).BindUtf8(9, InterestModeCode(d.mode))
            .BindBool(10, d.rollover).BindOpt(11, d.fundId).BindBool(12, d.closed)
            .BindDate(13, d.closed ? std::optional<Date>(d.closedDate) : std::nullopt).Bind(14, d.actualInterest)
            .Bind(15, d.note).Bind(16, now);
        st->Step();
        d.id = db.LastInsertId();
        core_.History().Record(L"deposit", d.uid, one::ChangeAction::Create, L"", L"",
                               d.name + L" — " + one::FormatMoney(d.principal));
    } else {
        auto old = Get(d.id);
        if (!old)
            throw one::Error(L"Sổ tiết kiệm không còn tồn tại.");
        d.uid = old->uid;
        auto st = db.Prepare(
            "UPDATE fin_deposits SET name = ?2, place = ?3, kind = ?4, principal = ?5, rate = ?6, term_months = ?7, "
            "start_date = ?8, interest_mode = ?9, rollover = ?10, fund_id = ?11, note = ?12, updated_at = ?13 WHERE id = ?1");
        st->Bind(1, d.id).Bind(2, d.name).Bind(3, d.place).BindUtf8(4, DepositKindCode(d.kind)).Bind(5, d.principal)
            .Bind(6, d.rate).Bind(7, d.termMonths).BindDate(8, d.startDate).BindUtf8(9, InterestModeCode(d.mode))
            .BindBool(10, d.rollover).BindOpt(11, d.fundId).Bind(12, d.note).Bind(13, now);
        st->Step();
        if (old->principal != d.principal)
            core_.History().Record(L"deposit", d.uid, one::ChangeAction::Update, L"principal",
                                   one::FormatMoney(old->principal), one::FormatMoney(d.principal));
        if (old->rate != d.rate)
            core_.History().Record(L"deposit", d.uid, one::ChangeAction::Update, L"rate", std::to_wstring(old->rate),
                                   std::to_wstring(d.rate));
    }
    core_.Events().Publish({ create ? "finance.deposit.created" : "finance.deposit.updated", L"", one::Json{ { "id", d.id } } });
    tx.Commit();
    SyncReminders();
    return d.id;
}

void DepositStore::Delete(int64_t id)
{
    auto d = Get(id);
    if (!d)
        return;
    auto st = core_.Db().Prepare("DELETE FROM fin_deposits WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"deposit", d->uid, one::ChangeAction::Delete, L"", d->name, L"");
    core_.Reminders().RemoveByPrefix(L"deposit:" + d->uid + L":");
    core_.Events().Publish({ "finance.deposit.deleted", L"", one::Json{ { "id", id } } });
}

void DepositStore::Close(int64_t id, const Date& date, int64_t actualInterest)
{
    auto d = Get(id);
    if (!d)
        throw one::Error(L"Sổ tiết kiệm không còn tồn tại.");
    if (!date.IsValid() || date.ToSerial() < d->startDate.ToSerial())
        throw one::Error(L"Ngày tất toán phải sau ngày gửi.");
    if (actualInterest < 0)
        throw one::Error(L"Tiền lãi không được âm.");
    auto st = core_.Db().Prepare(
        "UPDATE fin_deposits SET closed = 1, closed_date = ?2, actual_interest = ?3, updated_at = ?4 WHERE id = ?1");
    st->Bind(1, id).BindDate(2, date).Bind(3, actualInterest).Bind(4, one::NowIso());
    st->Step();
    core_.History().Record(L"deposit", d->uid, one::ChangeAction::Archive, L"closed", L"",
                           L"tất toán, lãi " + one::FormatMoney(actualInterest));
    core_.Reminders().RemoveByPrefix(L"deposit:" + d->uid + L":");
    core_.Events().Publish({ "finance.deposit.closed", L"", one::Json{ { "id", id } } });
}

void DepositStore::SyncReminders()
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"deposit:");
    const Date today = Date::Today();
    for (const auto& d : List(false)) {
        if (d.kind != DepositKind::Term)
            continue;
        const DepositCycle c = CurrentCycle(d, today);
        if (!c.maturity.IsValid() || c.maturity.ToSerial() < today.ToSerial())
            continue;
        const int64_t interest = ExpectedInterest(d, today);
        for (int lead : { 7, 1, 0 }) {
            one::ReminderSpec s;
            s.refKey = L"deposit:" + d.uid + L":" + std::to_wstring(lead);
            s.title = lead == 0 ? L"Sổ tiết kiệm đáo hạn hôm nay: " + d.name
                                : L"Còn " + std::to_wstring(lead) + L" ngày nữa sổ \"" + d.name + L"\" đáo hạn";
            s.message = (d.place.empty() ? L"" : d.place + L" · ") + L"gốc " + one::FormatMoney(c.principal) +
                        L", lãi dự kiến " + one::FormatMoney(interest) + L" · đáo hạn " + c.maturity.ToDisplay() +
                        (d.rollover ? L" (tự tái tục)" : L" — nhớ ra rút hoặc gửi tiếp");
            s.kind = one::ReminderKind::BeforeDue;
            s.date = c.maturity;
            s.leadDays = lead;
            s.minuteOfDay = 8 * 60;
            s.onClick = one::OpenTarget{ L"finance", { L"", one::Json{ { "page", "deposits" } } } };
            rem.Upsert(s);
        }
    }
}

void DepositStore::Upsert(const Deposit& in)
{
    Deposit d = in;
    if (auto e = FindByUid(d.uid)) {
        d.id = e->id;
        Save(d);
    } else {
        d.id = 0;
        Save(d);
    }
    if (in.closed)
        if (auto e = FindByUid(in.uid))
            Close(e->id, in.closedDate, in.actualInterest);
}

void DepositStore::ClearAll()
{
    core_.Db().Exec("DELETE FROM fin_deposits;");
    core_.Reminders().RemoveByPrefix(L"deposit:");
}

} // namespace finance
