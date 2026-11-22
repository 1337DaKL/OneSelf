#include "pch.h"
#include "Modules/Letters/LettersRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace letters {

namespace {

constexpr char kLetterSelect[] =
    "SELECT id, uid, title, body, open_date, sealed, opened_at, reflection, created_at, updated_at FROM letters_letters ";
Letter ReadLetter(one::IStatement& st)
{
    Letter l;
    l.id = st.GetInt64(0);
    l.uid = st.GetText(1);
    l.title = st.GetText(2);
    l.body = st.GetText(3);
    l.openDate = st.GetText(4);
    l.sealed = st.GetBool(5);
    l.openedAt = st.GetText(6);
    l.reflection = st.GetText(7);
    l.createdAt = st.GetText(8);
    l.updatedAt = st.GetText(9);
    return l;
}

std::wstring Shorten(const std::wstring& s, size_t n)
{
    return s.size() <= n ? s : s.substr(0, n) + L"…";
}

} // namespace

LetterState Letter::State(const one::Date& today) const
{
    if (!openedAt.empty())
        return LetterState::Opened;
    if (!sealed)
        return LetterState::Draft;
    auto d = one::Date::Parse(openDate);
    return d && *d <= today ? LetterState::Ready : LetterState::Sealed;
}

void LettersRepository::Publish(const char* topic)
{
    core_.Events().Publish({ topic, L"", one::Json::object() });
}

// ===========================================================================
// Thư
// ===========================================================================

std::vector<Letter> LettersRepository::ListLetters()
{
    std::vector<Letter> v;
    auto st = core_.Db().Prepare(std::string(kLetterSelect) + "ORDER BY id");
    while (st->Step())
        v.push_back(ReadLetter(*st));
    const one::Date today = one::Date::Today();
    auto rank = [&](const Letter& l) {
        switch (l.State(today)) {
        case LetterState::Ready:  return 0;
        case LetterState::Sealed: return 1;
        case LetterState::Draft:  return 2;
        default:                  return 3;
        }
    };
    std::stable_sort(v.begin(), v.end(), [&](const Letter& a, const Letter& b) {
        const int ra = rank(a), rb = rank(b);
        if (ra != rb)
            return ra < rb;
        if (ra <= 1)
            return a.openDate < b.openDate;           // sắp mở trước
        if (ra == 3)
            return a.openedAt > b.openedAt;           // mở gần đây trước
        return a.updatedAt > b.updatedAt;
    });
    return v;
}

std::optional<Letter> LettersRepository::GetLetter(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kLetterSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (st->Step())
        return ReadLetter(*st);
    return std::nullopt;
}

std::optional<Letter> LettersRepository::FindLetterByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kLetterSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (st->Step())
        return ReadLetter(*st);
    return std::nullopt;
}

int64_t LettersRepository::SaveDraft(Letter l)
{
    if (l.title.empty())
        l.title = L"(Chưa đặt tiêu đề)";
    if (l.title.size() > 200)
        throw one::Error(L"Tiêu đề quá dài (tối đa 200 ký tự).");
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    if (l.id == 0) {
        l.uid = l.uid.empty() ? one::NewUid() : l.uid;
        auto st = db.Prepare(
            "INSERT INTO letters_letters(uid, title, body, open_date, sealed, opened_at, reflection, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, 0, '', '', ?5, ?5)");
        st->Bind(1, l.uid).Bind(2, l.title).Bind(3, l.body).Bind(4, l.openDate).Bind(5, now);
        st->Step();
        l.id = db.LastInsertId();
        core_.History().Record(L"letter", l.uid, one::ChangeAction::Create, L"", L"", l.title);
    } else {
        auto old = GetLetter(l.id);
        if (!old)
            throw one::Error(L"Thư không còn tồn tại.");
        if (old->sealed)
            throw one::Error(L"Thư đã niêm phong nên không sửa được nữa.");
        auto st = db.Prepare("UPDATE letters_letters SET title = ?2, body = ?3, open_date = ?4, updated_at = ?5 WHERE id = ?1");
        st->Bind(1, l.id).Bind(2, l.title).Bind(3, l.body).Bind(4, l.openDate).Bind(5, now);
        st->Step();
        if (old->title != l.title || old->body != l.body || old->openDate != l.openDate)
            core_.History().Record(L"letter", old->uid, one::ChangeAction::Update, L"nháp", L"", Shorten(l.title, 60));
    }
    Publish("letters.changed");
    tx.Commit();
    return l.id;
}

void LettersRepository::Seal(int64_t id)
{
    auto l = GetLetter(id);
    if (!l)
        throw one::Error(L"Thư không còn tồn tại.");
    if (l->sealed)
        return;
    if (l->body.empty())
        throw one::Error(L"Thư còn trống. Hãy viết vài dòng trước khi niêm phong.");
    auto d = one::Date::Parse(l->openDate);
    if (!d || *d <= one::Date::Today())
        throw one::Error(L"Ngày mở thư phải sau hôm nay.");
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("UPDATE letters_letters SET sealed = 1, updated_at = ?2 WHERE id = ?1");
    st->Bind(1, id).Bind(2, one::NowIso());
    st->Step();
    core_.History().Record(L"letter", l->uid, one::ChangeAction::Update, L"niêm phong", L"", l->openDate);
    Publish("letters.changed");
    tx.Commit();
    SyncReminders();
}

void LettersRepository::OpenLetter(int64_t id)
{
    auto l = GetLetter(id);
    if (!l || !l->sealed || !l->openedAt.empty())
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("UPDATE letters_letters SET opened_at = ?2, updated_at = ?2 WHERE id = ?1");
    st->Bind(1, id).Bind(2, one::NowIso());
    st->Step();
    core_.History().Record(L"letter", l->uid, one::ChangeAction::Update, L"mở thư", L"", one::Date::Today().ToIsoW());
    Publish("letters.changed");
    tx.Commit();
    SyncReminders();
}

void LettersRepository::SaveReflection(int64_t id, const std::wstring& text)
{
    auto l = GetLetter(id);
    if (!l || l->openedAt.empty() || l->reflection == text)
        return;
    auto st = core_.Db().Prepare("UPDATE letters_letters SET reflection = ?2, updated_at = ?3 WHERE id = ?1");
    st->Bind(1, id).Bind(2, text).Bind(3, one::NowIso());
    st->Step();
    Publish("letters.changed");
}

void LettersRepository::DeleteLetter(int64_t id)
{
    auto l = GetLetter(id);
    if (!l)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM letters_letters WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"letter", l->uid, one::ChangeAction::Delete, L"", l->title, L"");
    Publish("letters.changed");
    tx.Commit();
    SyncReminders();
}

// ===========================================================================
// Nhìn lại một năm & nhắc nhở
// ===========================================================================

bool ReviewOpen(const one::Date& day, int hour)
{
    return day.m == kReviewMonth && day.d >= kReviewFirstDay && day.d <= kReviewLastDay && hour >= kReviewFromHour;
}

std::vector<YearAnswer> LettersRepository::ReadAnswersForYear(int year)
{
    std::vector<YearAnswer> v;
    try {
        auto st = core_.Db().Prepare(
            "SELECT day, question, answer, starred FROM dailyq_answers WHERE day LIKE ?1 AND answer <> '' ORDER BY day");
        st->Bind(1, std::to_wstring(year) + L"-%");
        while (st->Step())
            v.push_back({ st->GetText(0), st->GetText(1), st->GetText(2), st->GetBool(3) });
    } catch (...) {
        v.clear();   // bảng chưa tồn tại (module Câu hỏi mỗi ngày bị tắt/chưa chạy)
    }
    return v;
}

void LettersRepository::SyncReminders()
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"letter:");
    for (const auto& l : ListLetters()) {
        if (!l.sealed || !l.openedAt.empty())
            continue;
        auto d = one::Date::Parse(l.openDate);
        if (!d)
            continue;
        one::ReminderSpec s;
        s.refKey = L"letter:" + l.uid;
        s.title = L"Một lá thư gửi chính mình đã đến ngày mở";
        s.message = L"\"" + l.title + L"\" — mở ra xem bạn đã viết gì cho hôm nay.";
        s.kind = one::ReminderKind::Once;
        s.date = *d;
        s.minuteOfDay = 9 * 60;
        s.onClick = one::OpenTarget{ kModuleId, one::ViewRequest{ L"", one::Json{ { "select", one::ToUtf8(l.uid) } } } };
        rem.Upsert(s);
    }

    // Đếm ngược 7 ngày trước đêm nhìn lại năm + chính các đêm đó (20:00), cho lần sắp tới.
    rem.RemoveByPrefix(L"year:");
    const one::Date today = one::Date::Today();
    const int year = today <= one::Date(today.y, kReviewMonth, kReviewLastDay) ? today.y : today.y + 1;
    const one::Date first(year, kReviewMonth, kReviewFirstDay);
    for (int64_t s = first.ToSerial() - kReviewCountdownDays; s <= one::Date(year, kReviewMonth, kReviewLastDay).ToSerial(); ++s) {
        const one::Date d = one::Date::FromSerial(s);
        if (d < today)
            continue;
        const int64_t left = first.ToSerial() - s;
        one::ReminderSpec r;
        r.refKey = L"year:" + d.ToIsoW();
        r.kind = one::ReminderKind::Once;
        r.date = d;
        r.minuteOfDay = 20 * 60;
        if (left > 0) {
            r.title = L"Sắp đến đêm Nhìn lại một năm";
            r.message = L"Còn " + std::to_wstring(left) + L" ngày nữa là đến đêm " + first.ToDisplay() + L" — bạn đã sẵn sàng tổng kết năm " +
                        std::to_wstring(year) + L" chưa? Hãy viết thêm vài lá thư và câu trả lời đáng nhớ.";
        } else {
            r.title = L"Đêm Nhìn lại một năm đã mở";
            r.message = L"Mở báo cáo năm " + std::to_wstring(year) + L" của bạn: thư, câu trả lời đáng nhớ và chuỗi ngày kiên trì.";
            r.onClick = one::OpenTarget{ kModuleId, one::ViewRequest{ L"", one::Json{ { "tab", "year" } } } };
        }
        if (left > 0)
            r.onClick = one::OpenTarget{ kModuleId, one::ViewRequest{} };
        rem.Upsert(r);
    }
}

// ===========================================================================
// Nhập/xuất
// ===========================================================================

void LettersRepository::UpsertLetter(const Letter& l, bool& created)
{
    created = !FindLetterByUid(l.uid);
    const std::wstring now = one::NowIso();
    auto st = core_.Db().Prepare(
        "INSERT INTO letters_letters(uid, title, body, open_date, sealed, opened_at, reflection, created_at, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
        "ON CONFLICT(uid) DO UPDATE SET title = excluded.title, body = excluded.body, open_date = excluded.open_date, "
        "sealed = excluded.sealed, opened_at = excluded.opened_at, reflection = excluded.reflection, "
        "updated_at = excluded.updated_at");
    st->Bind(1, l.uid).Bind(2, l.title).Bind(3, l.body).Bind(4, l.openDate).BindBool(5, l.sealed).Bind(6, l.openedAt)
        .Bind(7, l.reflection).Bind(8, l.createdAt.empty() ? now : l.createdAt).Bind(9, l.updatedAt.empty() ? now : l.updatedAt);
    st->Step();
}

void LettersRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM letters_letters;");
}

} // namespace letters
