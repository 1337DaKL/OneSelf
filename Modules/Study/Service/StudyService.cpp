#include "pch.h"
#include "Modules/Study/Service/StudyService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <set>

namespace study {

namespace {

void BindOptText(one::IStatement& st, int idx, const std::wstring& v)
{
    if (v.empty())
        st.Bind(idx, nullptr);
    else
        st.Bind(idx, v);
}

one::LookupColumn Col(const char* column, const wchar_t* label, one::LookupColumnType type, bool required = false,
                      const wchar_t* def = L"")
{
    one::LookupColumn c;
    c.column = column;
    c.label = label;
    c.type = type;
    c.required = required;
    c.defaultValue = def;
    return c;
}

constexpr char kSessionCols[] = "id, uid, session_date, subject_id, seconds, note, start_minute";
constexpr char kExamCols[] =
    "id, uid, name, subject_id, total_mode, total_min, total_max, total_step, target_total, target_date, description, archived";
constexpr char kAttemptCols[] = "id, uid, exam_id, attempt_date, kind, total_override, source, note";

Exam ReadExam(one::IStatement& st)
{
    Exam e;
    e.id = st.GetInt64(0);
    e.uid = st.GetText(1);
    e.name = st.GetText(2);
    e.subjectId = st.GetOptInt64(3);
    e.mode = ParseMode(st.GetUtf8(4));
    e.totalMin = st.GetDouble(5);
    e.totalMax = st.GetDouble(6);
    e.totalStep = st.GetDouble(7);
    e.target = st.GetOptDouble(8);
    e.targetDate = st.GetDate(9);
    e.description = st.GetText(10);
    e.archived = st.GetBool(11);
    return e;
}

Attempt ReadAttempt(one::IStatement& st)
{
    Attempt a;
    a.id = st.GetInt64(0);
    a.uid = st.GetText(1);
    a.examId = st.GetInt64(2);
    a.date = st.GetDate(3).value_or(Date::Today());
    a.kind = ParseKind(st.GetUtf8(4));
    a.totalOverride = st.GetOptDouble(5);
    a.source = st.GetText(6);
    a.note = st.GetText(7);
    return a;
}

} // namespace

void StudyService::Publish(const char* topic, one::Json payload)
{
    core_.Events().Publish({ topic, L"", std::move(payload) });
}

// ===========================================================================
// Môn học
// ===========================================================================

std::vector<Subject> StudyService::Subjects(bool includeArchived)
{
    std::vector<Subject> out;
    auto st = db_.Prepare(std::string("SELECT id, uid, name, color, daily_goal_minutes, archived FROM study_subjects") +
                          (includeArchived ? "" : " WHERE archived = 0") + " ORDER BY sort_order, id");
    while (st->Step()) {
        Subject s;
        s.id = st->GetInt64(0);
        s.uid = st->GetText(1);
        s.name = st->GetText(2);
        s.color = st->IsNull(3) ? 0x1A73E8 : st->GetInt64(3);
        if (!st->IsNull(4))
            s.dailyGoal = st->GetInt(4);
        s.archived = st->GetBool(5);
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<Subject> StudyService::FindSubjectByUid(const std::wstring& uid)
{
    for (auto& s : Subjects())
        if (s.uid == uid)
            return s;
    return std::nullopt;
}

std::wstring StudyService::SubjectName(int64_t id)
{
    auto st = db_.Prepare("SELECT name FROM study_subjects WHERE id = ?1");
    st->Bind(1, id);
    return st->Step() ? st->GetText(0) : L"?";
}

int64_t StudyService::UpsertSubject(const Subject& s, int sortOrder)
{
    auto existing = FindSubjectByUid(s.uid);
    if (existing) {
        auto st = db_.Prepare(
            "UPDATE study_subjects SET name = ?2, color = ?3, daily_goal_minutes = ?4, archived = ?5, sort_order = ?6 WHERE id = ?1");
        st->Bind(1, existing->id).Bind(2, s.name).Bind(3, s.color).BindOpt(4, s.dailyGoal).BindBool(5, s.archived)
            .Bind(6, sortOrder);
        st->Step();
        return existing->id;
    }
    auto st = db_.Prepare(
        "INSERT INTO study_subjects(uid, name, color, daily_goal_minutes, archived, sort_order) VALUES(?1, ?2, ?3, ?4, ?5, ?6)");
    st->Bind(1, s.uid).Bind(2, s.name).Bind(3, s.color).BindOpt(4, s.dailyGoal).BindBool(5, s.archived).Bind(6, sortOrder);
    st->Step();
    return db_.LastInsertId();
}

one::LookupDescriptor StudyService::SubjectLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"subject";
    d.title = L"Môn học";
    d.table = "study_subjects";
    auto goal = Col("daily_goal_minutes", L"Mục tiêu phút/ngày", T::Integer);
    goal.maxValue = 24 * 60;
    d.columns = { Col("name", L"Tên", T::Text, true), Col("color", L"Màu", T::Color, false, L"#1A73E8"), goal,
                  Col("archived", L"Ngừng học", T::Bool) };
    d.inUseSql = "SELECT (SELECT COUNT(*) FROM study_sessions WHERE subject_id = ?1)"
                 " + (SELECT COUNT(*) FROM study_exams WHERE subject_id = ?1)";
    d.changedTopic = "study.catalog.changed";
    return d;
}

// ===========================================================================
// Nhật ký học
// ===========================================================================

Session StudyService::ReadSession(one::IStatement& st)
{
    Session s;
    s.id = st.GetInt64(0);
    s.uid = st.GetText(1);
    s.date = st.GetDate(2).value_or(Date::Today());
    s.subjectId = st.GetInt64(3);
    s.seconds = st.GetInt(4);
    s.note = st.GetText(5);
    if (auto m = st.GetOptInt64(6))
        s.startMinute = static_cast<int>(*m);
    return s;
}

std::vector<Session> StudyService::Sessions(std::optional<Date> from, std::optional<Date> to)
{
    auto st = db_.Prepare(std::string("SELECT ") + kSessionCols +
                          " FROM study_sessions WHERE (?1 IS NULL OR session_date >= ?1) AND (?2 IS NULL OR session_date <= ?2)"
                          " ORDER BY session_date DESC, id DESC");
    st->BindDate(1, from).BindDate(2, to);
    std::vector<Session> out;
    while (st->Step())
        out.push_back(ReadSession(*st));
    return out;
}

std::optional<Session> StudyService::GetSession(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kSessionCols + " FROM study_sessions WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadSession(*st);
}

std::optional<Session> StudyService::FindSessionByUid(const std::wstring& uid)
{
    auto st = db_.Prepare(std::string("SELECT ") + kSessionCols + " FROM study_sessions WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadSession(*st);
}

int64_t StudyService::SaveSession(Session s)
{
    if (s.seconds <= 0 || s.seconds > 24 * 3600)
        throw one::Error(L"Thời gian học phải từ 1 giây đến 24 giờ");
    if (!s.date.IsValid())
        throw one::Error(L"Ngày không hợp lệ");
    if (SubjectName(s.subjectId) == L"?")
        throw one::Error(L"Chưa chọn môn học");

    one::Transaction tx(db_);
    const std::wstring desc = s.date.ToDisplay() + L" · " + SubjectName(s.subjectId) + L" · " + FormatDuration(s.seconds);
    const bool isNew = s.id == 0;
    if (isNew) {
        if (s.uid.empty())
            s.uid = one::NewUid();
        auto st = db_.Prepare(
            "INSERT INTO study_sessions(uid, session_date, subject_id, seconds, note, created_at, updated_at, start_minute) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?6, ?7)");
        st->Bind(1, s.uid).BindDate(2, s.date).Bind(3, s.subjectId).Bind(4, s.seconds);
        BindOptText(*st, 5, s.note);
        st->Bind(6, one::NowIso());
        st->BindOpt(7, s.startMinute);
        st->Step();
        s.id = db_.LastInsertId();
        core_.History().Record(L"session", s.uid, one::ChangeAction::Create, L"Buổi học", L"", desc);
    } else {
        auto old = GetSession(s.id);
        if (!old)
            throw one::Error(L"Buổi học không còn tồn tại");
        s.uid = old->uid;
        auto st = db_.Prepare(
            "UPDATE study_sessions SET session_date = ?2, subject_id = ?3, seconds = ?4, note = ?5, updated_at = ?6, start_minute = ?7 WHERE id = ?1");
        st->Bind(1, s.id).BindDate(2, s.date).Bind(3, s.subjectId).Bind(4, s.seconds);
        BindOptText(*st, 5, s.note);
        st->Bind(6, one::NowIso());
        st->BindOpt(7, s.startMinute);
        st->Step();
        core_.History().Record(L"session", s.uid, one::ChangeAction::Update, L"Buổi học",
                               old->date.ToDisplay() + L" · " + SubjectName(old->subjectId) + L" · " + FormatDuration(old->seconds),
                               desc);
    }
    const StreakInfo streak = Streak();
    Publish(isNew ? "study.session.logged" : "study.session.updated",
            { { "uid", one::ToUtf8(s.uid) }, { "date", s.date.ToIso() }, { "seconds", s.seconds },
              { "todaySeconds", streak.todaySeconds }, { "streak", streak.current } });
    tx.Commit();
    return s.id;
}

void StudyService::DeleteSession(int64_t id)
{
    auto s = GetSession(id);
    if (!s)
        return;
    one::Transaction tx(db_);
    auto st = db_.Prepare("DELETE FROM study_sessions WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"session", s->uid, one::ChangeAction::Delete, L"Buổi học",
                           s->date.ToDisplay() + L" · " + SubjectName(s->subjectId) + L" · " + FormatDuration(s->seconds), L"");
    Publish("study.session.deleted", { { "uid", one::ToUtf8(s->uid) } });
    tx.Commit();
}

std::map<int64_t, int> StudyService::SecondsByDay(const Date& from, const Date& to)
{
    std::map<int64_t, int> out;
    auto st = db_.Prepare(
        "SELECT session_date, SUM(seconds) FROM study_sessions WHERE session_date >= ?1 AND session_date <= ?2 GROUP BY session_date");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step())
        if (auto d = st->GetDate(0))
            out[d->ToSerial()] = st->GetInt(1);
    return out;
}

std::map<int64_t, int> StudyService::SecondsBySubject(const Date& from, const Date& to)
{
    std::map<int64_t, int> out;
    auto st = db_.Prepare(
        "SELECT subject_id, SUM(seconds) FROM study_sessions WHERE session_date >= ?1 AND session_date <= ?2 GROUP BY subject_id");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step())
        out[st->GetInt64(0)] = st->GetInt(1);
    return out;
}

// Phân bổ thời gian học vào 24 khung giờ (theo giờ bắt đầu + thời lượng; buổi vắt qua nửa đêm chia tiếp sang giờ sau).
// Buổi chưa ghi giờ bắt đầu cộng vào unknownSeconds.
HourStats StudyService::SecondsByHour(const Date& from, const Date& to, int subjectFilter)
{
    HourStats out;
    for (const auto& s : Sessions(from, to)) {
        if (subjectFilter && s.subjectId != subjectFilter)
            continue;
        if (!s.startMinute) {
            out.unknownSeconds += s.seconds;
            continue;
        }
        ++out.sessions;
        int pos = *s.startMinute * 60;   // giây từ 0h
        int left = s.seconds;
        while (left > 0) {
            const int hour = (pos / 3600) % 24;
            const int chunk = (std::min)(left, 3600 - pos % 3600);
            out.seconds[static_cast<size_t>(hour)] += chunk;
            pos += chunk;
            left -= chunk;
        }
    }
    return out;
}

StreakInfo StudyService::Streak()
{
    const Date today = Date::Today();
    auto seconds = SecondsByDay(Date(1970, 1, 1), today);
    return ComputeStreak(seconds, today, (std::max)(0, MaxMissedDays()), (std::max)(1, MinSeconds()));
}

// ===========================================================================
// Kỳ thi
// ===========================================================================

void StudyService::LoadSkills(Exam& e)
{
    auto st = db_.Prepare(
        "SELECT id, uid, name, score_min, score_max, score_step, target_score FROM study_exam_skills WHERE exam_id = ?1 "
        "ORDER BY sort_order, id");
    st->Bind(1, e.id);
    const std::wstring prefix = e.uid + L".";
    while (st->Step()) {
        Skill k;
        k.id = st->GetInt64(0);
        const std::wstring uid = st->GetText(1);
        k.key = uid.rfind(prefix, 0) == 0 ? uid.substr(prefix.size()) : uid;
        k.name = st->GetText(2);
        k.min = st->GetDouble(3);
        k.max = st->GetDouble(4);
        k.step = st->GetDouble(5);
        k.target = st->GetOptDouble(6);
        e.skills.push_back(std::move(k));
    }
}

std::vector<Exam> StudyService::Exams(bool includeArchived)
{
    std::vector<Exam> out;
    auto st = db_.Prepare(std::string("SELECT ") + kExamCols + " FROM study_exams" +
                          (includeArchived ? "" : " WHERE archived = 0") + " ORDER BY sort_order, id");
    while (st->Step())
        out.push_back(ReadExam(*st));
    for (auto& e : out)
        LoadSkills(e);
    return out;
}

std::optional<Exam> StudyService::GetExam(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kExamCols + " FROM study_exams WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    Exam e = ReadExam(*st);
    LoadSkills(e);
    return e;
}

std::optional<Exam> StudyService::FindExamByUid(const std::wstring& uid)
{
    auto st = db_.Prepare("SELECT id FROM study_exams WHERE uid = ?1");
    st->Bind(1, uid);
    return st->Step() ? GetExam(st->GetInt64(0)) : std::nullopt;
}

int64_t StudyService::SaveExam(Exam e)
{
    if (e.name.empty())
        throw one::Error(L"Kỳ thi cần có tên");
    if (!(e.totalMax > e.totalMin) || e.totalStep <= 0)
        throw one::Error(L"Thang điểm tổng không hợp lệ (cần tối đa > tối thiểu, bước > 0)");
    if (e.target && (*e.target < e.totalMin || *e.target > e.totalMax))
        throw one::Error(L"Điểm mục tiêu phải nằm trong thang điểm tổng");
    if (e.mode != TotalMode::Manual && e.skills.empty())
        throw one::Error(L"Cần ít nhất một kỹ năng (hoặc chọn cách tính \"Chỉ nhập điểm tổng\")");
    std::set<std::wstring> keys;
    for (const auto& k : e.skills) {
        if (k.key.empty() || k.name.empty())
            throw one::Error(L"Kỹ năng cần có mã và tên");
        if (!keys.insert(k.key).second)
            throw one::Error(L"Trùng mã kỹ năng \"" + k.key + L"\"");
        if (!(k.max > k.min) || k.step <= 0)
            throw one::Error(L"Thang điểm kỹ năng \"" + k.name + L"\" không hợp lệ");
        if (k.target && (*k.target < k.min || *k.target > k.max))
            throw one::Error(L"Mục tiêu kỹ năng \"" + k.name + L"\" nằm ngoài thang điểm");
    }

    one::Transaction tx(db_);
    const bool isNew = e.id == 0;
    if (isNew) {
        if (e.uid.empty())
            e.uid = one::NewUid();
        auto st = db_.Prepare(
            "INSERT INTO study_exams(uid, name, subject_id, total_mode, total_min, total_max, total_step, target_total, "
            "target_date, description, archived, sort_order) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, "
            "(SELECT COALESCE(MAX(sort_order), 0) + 1 FROM study_exams))");
        st->Bind(1, e.uid).Bind(2, e.name).BindOpt(3, e.subjectId).BindUtf8(4, ModeCode(e.mode)).Bind(5, e.totalMin)
            .Bind(6, e.totalMax).Bind(7, e.totalStep).BindOpt(8, e.target).BindDate(9, e.targetDate);
        BindOptText(*st, 10, e.description);
        st->BindBool(11, e.archived);
        st->Step();
        e.id = db_.LastInsertId();
        core_.History().Record(L"exam", e.uid, one::ChangeAction::Create, L"Kỳ thi", L"", e.name);
    } else {
        auto old = GetExam(e.id);
        if (!old)
            throw one::Error(L"Kỳ thi không còn tồn tại");
        e.uid = old->uid;
        auto st = db_.Prepare(
            "UPDATE study_exams SET name = ?2, subject_id = ?3, total_mode = ?4, total_min = ?5, total_max = ?6, "
            "total_step = ?7, target_total = ?8, target_date = ?9, description = ?10, archived = ?11 WHERE id = ?1");
        st->Bind(1, e.id).Bind(2, e.name).BindOpt(3, e.subjectId).BindUtf8(4, ModeCode(e.mode)).Bind(5, e.totalMin)
            .Bind(6, e.totalMax).Bind(7, e.totalStep).BindOpt(8, e.target).BindDate(9, e.targetDate);
        BindOptText(*st, 10, e.description);
        st->BindBool(11, e.archived);
        st->Step();
        if (old->target != e.target)
            core_.History().Record(L"exam", e.uid, one::ChangeAction::Update, L"Mục tiêu",
                                   old->target ? FormatScore(*old->target) : L"", e.target ? FormatScore(*e.target) : L"");
        // Kỹ năng bị bỏ -> xóa (điểm của kỹ năng đó xóa theo).
        for (const auto& k : old->skills) {
            if (keys.count(k.key))
                continue;
            auto del = db_.Prepare("DELETE FROM study_exam_skills WHERE id = ?1");
            del->Bind(1, k.id);
            del->Step();
            core_.History().Record(L"exam", e.uid, one::ChangeAction::Update, L"Kỹ năng", k.name, L"(đã xóa)");
        }
    }
    int order = 1;
    for (auto& k : e.skills) {
        const std::wstring uid = e.uid + L"." + k.key;
        auto find = db_.Prepare("SELECT id FROM study_exam_skills WHERE uid = ?1");
        find->Bind(1, uid);
        if (find->Step()) {
            k.id = find->GetInt64(0);
            auto st = db_.Prepare(
                "UPDATE study_exam_skills SET name = ?2, score_min = ?3, score_max = ?4, score_step = ?5, target_score = ?6, "
                "sort_order = ?7 WHERE id = ?1");
            st->Bind(1, k.id).Bind(2, k.name).Bind(3, k.min).Bind(4, k.max).Bind(5, k.step).BindOpt(6, k.target).Bind(7, order);
            st->Step();
        } else {
            auto st = db_.Prepare(
                "INSERT INTO study_exam_skills(uid, exam_id, name, score_min, score_max, score_step, target_score, sort_order) "
                "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
            st->Bind(1, uid).Bind(2, e.id).Bind(3, k.name).Bind(4, k.min).Bind(5, k.max).Bind(6, k.step).BindOpt(7, k.target)
                .Bind(8, order);
            st->Step();
            k.id = db_.LastInsertId();
        }
        ++order;
    }
    Publish("study.exam.saved", { { "uid", one::ToUtf8(e.uid) } });
    tx.Commit();
    return e.id;
}

void StudyService::DeleteExam(int64_t id)
{
    auto e = GetExam(id);
    if (!e)
        return;
    one::Transaction tx(db_);
    auto st = db_.Prepare("DELETE FROM study_exams WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"exam", e->uid, one::ChangeAction::Delete, L"Kỳ thi", e->name, L"");
    Publish("study.exam.deleted", { { "uid", one::ToUtf8(e->uid) } });
    tx.Commit();
}

std::vector<Attempt> StudyService::Attempts(int64_t examId)
{
    std::vector<Attempt> out;
    {
        auto st = db_.Prepare(std::string("SELECT ") + kAttemptCols +
                              " FROM study_attempts WHERE exam_id = ?1 ORDER BY attempt_date, id");
        st->Bind(1, examId);
        while (st->Step())
            out.push_back(ReadAttempt(*st));
    }
    auto sc = db_.Prepare("SELECT skill_id, score FROM study_attempt_scores WHERE attempt_id = ?1");
    for (auto& a : out) {
        sc->Reset();
        sc->Bind(1, a.id);
        while (sc->Step())
            a.scores[sc->GetInt64(0)] = sc->GetDouble(1);
    }
    return out;
}

std::optional<Attempt> StudyService::GetAttempt(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kAttemptCols + " FROM study_attempts WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    Attempt a = ReadAttempt(*st);
    auto sc = db_.Prepare("SELECT skill_id, score FROM study_attempt_scores WHERE attempt_id = ?1");
    sc->Bind(1, a.id);
    while (sc->Step())
        a.scores[sc->GetInt64(0)] = sc->GetDouble(1);
    return a;
}

std::optional<Attempt> StudyService::FindAttemptByUid(const std::wstring& uid)
{
    auto st = db_.Prepare("SELECT id FROM study_attempts WHERE uid = ?1");
    st->Bind(1, uid);
    return st->Step() ? GetAttempt(st->GetInt64(0)) : std::nullopt;
}

int64_t StudyService::SaveAttempt(Attempt a)
{
    auto exam = GetExam(a.examId);
    if (!exam)
        throw one::Error(L"Kỳ thi không tồn tại");
    if (!a.date.IsValid())
        throw one::Error(L"Ngày thi không hợp lệ");
    for (const auto& kv : a.scores) {
        const Skill* skill = nullptr;
        for (const auto& k : exam->skills)
            if (k.id == kv.first)
                skill = &k;
        if (!skill)
            throw one::Error(L"Điểm cho kỹ năng không thuộc kỳ thi này");
        if (!ValidScore(kv.second, skill->min, skill->max, skill->step))
            throw one::Error(L"Điểm " + skill->name + L" = " + FormatScore(kv.second) + L" không hợp lệ (thang " +
                             FormatScore(skill->min) + L"–" + FormatScore(skill->max) + L", bước " + FormatScore(skill->step) + L")");
    }
    if (a.totalOverride && (*a.totalOverride < exam->totalMin || *a.totalOverride > exam->totalMax))
        throw one::Error(L"Điểm tổng nằm ngoài thang điểm");
    if (exam->mode == TotalMode::Manual && !a.totalOverride)
        throw one::Error(L"Kỳ thi này cần nhập điểm tổng");
    if (!a.totalOverride && a.scores.size() != exam->skills.size())
        throw one::Error(L"Cần nhập điểm đủ các kỹ năng (hoặc nhập điểm tổng)");

    one::Transaction tx(db_);
    const bool isNew = a.id == 0;
    if (isNew) {
        if (a.uid.empty())
            a.uid = one::NewUid();
        auto st = db_.Prepare(
            "INSERT INTO study_attempts(uid, exam_id, attempt_date, kind, total_override, source, note, created_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
        st->Bind(1, a.uid).Bind(2, a.examId).BindDate(3, a.date).BindUtf8(4, KindCode(a.kind)).BindOpt(5, a.totalOverride);
        BindOptText(*st, 6, a.source);
        BindOptText(*st, 7, a.note);
        st->Bind(8, one::NowIso());
        st->Step();
        a.id = db_.LastInsertId();
    } else {
        auto old = GetAttempt(a.id);
        if (!old)
            throw one::Error(L"Lần thi không còn tồn tại");
        a.uid = old->uid;
        auto st = db_.Prepare(
            "UPDATE study_attempts SET exam_id = ?2, attempt_date = ?3, kind = ?4, total_override = ?5, source = ?6, note = ?7 "
            "WHERE id = ?1");
        st->Bind(1, a.id).Bind(2, a.examId).BindDate(3, a.date).BindUtf8(4, KindCode(a.kind)).BindOpt(5, a.totalOverride);
        BindOptText(*st, 6, a.source);
        BindOptText(*st, 7, a.note);
        st->Step();
    }
    auto del = db_.Prepare("DELETE FROM study_attempt_scores WHERE attempt_id = ?1");
    del->Bind(1, a.id);
    del->Step();
    auto ins = db_.Prepare("INSERT INTO study_attempt_scores(attempt_id, skill_id, score) VALUES(?1, ?2, ?3)");
    for (const auto& kv : a.scores) {
        ins->Reset();
        ins->Bind(1, a.id).Bind(2, kv.first).Bind(3, kv.second);
        ins->Step();
    }
    const auto total = ComputeTotal(*exam, a);
    core_.History().Record(L"attempt", a.uid, isNew ? one::ChangeAction::Create : one::ChangeAction::Update,
                           exam->name, L"", KindLabel(a.kind) + L" " + a.date.ToDisplay() + L": " +
                                                (total ? FormatScore(*total) : L"?"));
    one::Json payload{ { "uid", one::ToUtf8(a.uid) }, { "exam", one::ToUtf8(exam->uid) }, { "kind", KindCode(a.kind) } };
    if (total)
        payload["total"] = *total;
    Publish("study.attempt.saved", std::move(payload));
    tx.Commit();
    return a.id;
}

void StudyService::DeleteAttempt(int64_t id)
{
    auto a = GetAttempt(id);
    if (!a)
        return;
    one::Transaction tx(db_);
    auto st = db_.Prepare("DELETE FROM study_attempts WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"attempt", a->uid, one::ChangeAction::Delete, L"Lần thi", a->date.ToDisplay(), L"");
    Publish("study.attempt.deleted", { { "uid", one::ToUtf8(a->uid) } });
    tx.Commit();
}

// ===========================================================================
// Nhắc học
// ===========================================================================

int StudyService::ReminderMinute()
{
    const std::wstring t = core_.Settings().GetString("reminder.time", L"21:00");
    int h = 21, m = 0;
    if (swscanf_s(t.c_str(), L"%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60)
        return h * 60 + m;
    return 21 * 60;
}

void StudyService::SyncReminder()
{
    auto& rem = core_.Reminders();
    if (!ReminderEnabled()) {
        rem.Remove(L"daily");
        return;
    }
    one::ReminderSpec s;
    s.refKey = L"daily";
    s.title = L"Đến giờ học";
    s.message = L"Hôm nay chưa ghi nhật ký học. Ghi lại để giữ chuỗi ngày học.";
    s.kind = one::ReminderKind::Daily;
    s.date = Date::Today();
    s.minuteOfDay = ReminderMinute();
    s.onClick = one::OpenTarget{ kModuleId, {} };
    rem.Upsert(s);
}

std::function<std::wstring(const one::ChangeEntry&)> StudyService::HistoryDescriber()
{
    return [](const one::ChangeEntry& e) -> std::wstring {
        if (e.entityType == L"session") return L"Nhật ký học";
        if (e.entityType == L"exam") return L"Kỳ thi";
        if (e.entityType == L"attempt") return L"Điểm thi";
        if (e.entityType == L"subject") return L"Môn học";
        if (e.entityType == L"catalog") return L"Dữ liệu học tập";
        return L"";
    };
}

} // namespace study
