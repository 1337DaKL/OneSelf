#include "pch.h"
#include "Modules/Study/Json/StudyJson.h"
#include "Modules/Study/Service/StudyService.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/Errors.h"
#include <set>

namespace study {

using one::Json;
using one::FromUtf8;
using one::ToUtf8;

namespace {

std::string Idx(const std::string& p, size_t i)
{
    return p + "[" + std::to_string(i) + "]";
}

class Importer {
public:
    Importer(StudyService& svc, const one::ImportOptions& opt, one::ImportReport& rep)
        : svc_(svc), db_(svc.Core().Db()), opt_(opt), rep_(rep), r_(rep)
    {
    }

    void Run(const Json& data)
    {
        if (!data.is_object()) {
            r_.Fail("data", L"phải là object");
            return;
        }
        r_.CheckKeys(data, "data", { "subjects", "exams", "sessions", "attempts" });
        if (opt_.mode == one::ImportMode::Replace)
            ClearAll();

        if (const Json* arr = r_.Array(data, "subjects", "data"))
            for (size_t i = 0; i < arr->size(); ++i)
                ImportSubject((*arr)[i], Idx("data.subjects", i), i);
        if (r_.Errors())
            return;
        if (const Json* arr = r_.Array(data, "exams", "data"))
            for (size_t i = 0; i < arr->size(); ++i)
                ImportExam((*arr)[i], Idx("data.exams", i));
        if (r_.Errors())
            return;
        if (const Json* arr = r_.Array(data, "sessions", "data"))
            for (size_t i = 0; i < arr->size(); ++i)
                ImportSession((*arr)[i], Idx("data.sessions", i));
        if (const Json* arr = r_.Array(data, "attempts", "data"))
            for (size_t i = 0; i < arr->size(); ++i)
                ImportAttempt((*arr)[i], Idx("data.attempts", i));
        if (!r_.Errors()) {
            svc_.Core().History().Record(L"catalog", L"study", one::ChangeAction::Import, L"Dữ liệu học tập", L"",
                                         L"nhập từ JSON");
            svc_.SyncReminder();   // cài đặt nhắc học có thể vừa đổi
        }
    }

private:
    void ClearAll()
    {
        int64_t removed = 0;
        for (const char* t : { "study_attempt_scores", "study_attempts", "study_exam_skills", "study_exams",
                               "study_sessions", "study_subjects" }) {
            removed += one::QueryInt(db_, std::string("SELECT COUNT(*) FROM ") + t);
            db_.Exec(std::string("DELETE FROM ") + t);
        }
        rep_.removed += static_cast<int>(removed);
    }

    bool Unique(std::set<std::wstring>& seen, const std::wstring& id, const std::string& path)
    {
        if (!seen.insert(id).second) {
            r_.Fail(path + ".id", L"trùng id \"" + id + L"\"");
            return false;
        }
        return true;
    }

    void ImportSubject(const Json& o, const std::string& p, size_t i)
    {
        if (!o.is_object()) {
            r_.Fail(p, L"phải là object");
            return;
        }
        r_.CheckKeys(o, p, { "id", "name", "color", "dailyGoal", "archived" });
        const int before = r_.Errors();
        Subject s;
        auto id = r_.Str(o, "id", p, true);
        s.name = r_.Str(o, "name", p, true).value_or(L"");
        s.color = r_.Color(o, "color", p).value_or(0x1A73E8);
        if (auto g = r_.Int(o, "dailyGoal", p, 1, 24 * 60))
            s.dailyGoal = static_cast<int>(*g);
        s.archived = r_.Bool(o, "archived", p).value_or(false);
        if (!id || r_.Errors() != before || !Unique(subjects_, *id, p))
            return;
        s.uid = *id;
        const bool existed = svc_.FindSubjectByUid(s.uid).has_value();
        svc_.UpsertSubject(s, static_cast<int>(i) + 1);
        existed ? ++rep_.updated : ++rep_.added;
    }

    std::optional<int64_t> SubjectRef(const Json& o, const std::string& p, bool required)
    {
        auto uid = r_.Str(o, "subject", p, required);
        if (!uid)
            return std::nullopt;
        auto s = svc_.FindSubjectByUid(*uid);
        if (!s) {
            r_.Fail(p + ".subject", L"không có môn học \"" + *uid + L"\"");
            return std::nullopt;
        }
        return s->id;
    }

    void ImportExam(const Json& o, const std::string& p)
    {
        if (!o.is_object()) {
            r_.Fail(p, L"phải là object");
            return;
        }
        r_.CheckKeys(o, p, { "id", "name", "subject", "totalMode", "total", "target", "targetDate", "description",
                             "archived", "skills" });
        const int before = r_.Errors();
        Exam e;
        auto id = r_.Str(o, "id", p, true);
        e.name = r_.Str(o, "name", p, true).value_or(L"");
        e.subjectId = SubjectRef(o, p, false);
        bool ok = true;
        e.mode = ParseMode(ToUtf8(r_.Str(o, "totalMode", p).value_or(L"sum")), &ok);
        if (!ok)
            r_.Fail(p + ".totalMode", L"phải là sum, average, ielts_band hoặc manual");
        if (one::JsonReader::Has(o, "total")) {
            const Json& t = o["total"];
            const std::string tp = p + ".total";
            r_.CheckKeys(t, tp, { "min", "max", "step" });
            e.totalMin = r_.Number(t, "min", tp, -1e9, 1e9, true).value_or(0);
            e.totalMax = r_.Number(t, "max", tp, -1e9, 1e9, true).value_or(100);
            e.totalStep = r_.Number(t, "step", tp, 1e-6, 1e9).value_or(1);
        }
        e.target = r_.Number(o, "target", p, -1e9, 1e9);
        e.targetDate = r_.DateIso(o, "targetDate", p);
        e.description = r_.Str(o, "description", p).value_or(L"");
        e.archived = r_.Bool(o, "archived", p).value_or(false);
        if (const Json* skills = r_.Array(o, "skills", p)) {
            for (size_t k = 0; k < skills->size(); ++k) {
                const Json& x = (*skills)[k];
                const std::string sp = Idx(p + ".skills", k);
                r_.CheckKeys(x, sp, { "id", "name", "min", "max", "step", "target" });
                Skill s;
                s.key = r_.Str(x, "id", sp, true).value_or(L"");
                s.name = r_.Str(x, "name", sp, true).value_or(L"");
                s.min = r_.Number(x, "min", sp, -1e9, 1e9, true).value_or(0);
                s.max = r_.Number(x, "max", sp, -1e9, 1e9, true).value_or(100);
                s.step = r_.Number(x, "step", sp, 1e-6, 1e9).value_or(1);
                s.target = r_.Number(x, "target", sp, -1e9, 1e9);
                e.skills.push_back(s);
            }
        }
        if (!id || r_.Errors() != before || !Unique(exams_, *id, p))
            return;
        e.uid = *id;
        auto existing = svc_.FindExamByUid(e.uid);
        if (existing)
            e.id = existing->id;
        try {
            svc_.SaveExam(e);
        } catch (const std::exception& ex) {
            r_.Fail(p, one::WhatW(ex));
            return;
        }
        existing ? ++rep_.updated : ++rep_.added;
    }

    void ImportSession(const Json& o, const std::string& p)
    {
        if (!o.is_object()) {
            r_.Fail(p, L"phải là object");
            return;
        }
        r_.CheckKeys(o, p, { "id", "date", "subject", "seconds", "minutes", "note", "startMinute" });
        const int before = r_.Errors();
        Session s;
        auto id = r_.Str(o, "id", p, true);
        s.date = r_.DateIso(o, "date", p, true).value_or(Date::Today());
        s.subjectId = SubjectRef(o, p, true).value_or(0);
        // "seconds" (mới); "minutes" là định dạng cũ của các bản sao lưu trước đây -> nhân 60.
        if (o.contains("seconds"))
            s.seconds = static_cast<int>(r_.Int(o, "seconds", p, 1, 24 * 3600, true).value_or(0));
        else
            s.seconds = static_cast<int>(r_.Int(o, "minutes", p, 1, 24 * 60, true).value_or(0)) * 60;
        s.note = r_.Str(o, "note", p).value_or(L"");
        if (auto sm = r_.Int(o, "startMinute", p, 0, 1439))
            s.startMinute = static_cast<int>(*sm);
        if (!id || r_.Errors() != before || !Unique(sessions_, *id, p))
            return;
        s.uid = *id;
        auto existing = svc_.FindSessionByUid(s.uid);
        if (existing)
            s.id = existing->id;
        try {
            svc_.SaveSession(s);
        } catch (const std::exception& ex) {
            r_.Fail(p, one::WhatW(ex));
            return;
        }
        existing ? ++rep_.updated : ++rep_.added;
    }

    void ImportAttempt(const Json& o, const std::string& p)
    {
        if (!o.is_object()) {
            r_.Fail(p, L"phải là object");
            return;
        }
        r_.CheckKeys(o, p, { "id", "exam", "date", "kind", "total", "source", "note", "scores" });
        const int before = r_.Errors();
        Attempt a;
        auto id = r_.Str(o, "id", p, true);
        auto examUid = r_.Str(o, "exam", p, true);
        std::optional<Exam> exam = examUid ? svc_.FindExamByUid(*examUid) : std::nullopt;
        if (examUid && !exam)
            r_.Fail(p + ".exam", L"không có kỳ thi \"" + *examUid + L"\"");
        a.date = r_.DateIso(o, "date", p, true).value_or(Date::Today());
        bool ok = true;
        a.kind = ParseKind(ToUtf8(r_.Str(o, "kind", p).value_or(L"mock")), &ok);
        if (!ok)
            r_.Fail(p + ".kind", L"phải là mock hoặc official");
        a.totalOverride = r_.Number(o, "total", p, -1e9, 1e9);
        a.source = r_.Str(o, "source", p).value_or(L"");
        a.note = r_.Str(o, "note", p).value_or(L"");
        if (exam && one::JsonReader::Has(o, "scores")) {
            const Json& sc = o["scores"];
            if (!sc.is_object()) {
                r_.Fail(p + ".scores", L"phải là object {\"mã kỹ năng\": điểm}");
            } else {
                for (auto it = sc.begin(); it != sc.end(); ++it) {
                    const std::wstring key = FromUtf8(it.key());
                    const Skill* skill = nullptr;
                    for (const auto& k : exam->skills)
                        if (k.key == key)
                            skill = &k;
                    if (!skill) {
                        r_.Fail(p + ".scores." + it.key(), L"kỳ thi không có kỹ năng này");
                        continue;
                    }
                    if (!it.value().is_number()) {
                        r_.Fail(p + ".scores." + it.key(), L"phải là số");
                        continue;
                    }
                    a.scores[skill->id] = it.value().get<double>();
                }
            }
        }
        if (!id || !exam || r_.Errors() != before || !Unique(attempts_, *id, p))
            return;
        a.uid = *id;
        a.examId = exam->id;
        auto existing = svc_.FindAttemptByUid(a.uid);
        if (existing)
            a.id = existing->id;
        try {
            svc_.SaveAttempt(a);
        } catch (const std::exception& ex) {
            r_.Fail(p, one::WhatW(ex));
            return;
        }
        existing ? ++rep_.updated : ++rep_.added;
    }

    StudyService&             svc_;
    one::IDatabase&           db_;
    const one::ImportOptions& opt_;
    one::ImportReport&        rep_;
    one::JsonReader           r_;
    std::set<std::wstring>    subjects_, exams_, sessions_, attempts_;
};

} // namespace

void ImportStudyJson(StudyService& service, const Json& data, const one::ImportOptions& options,
                     one::ImportReport& report)
{
    if (options.dataVersion > 1) {
        report.Fail(L"dataVersion " + std::to_wstring(options.dataVersion) + L" mới hơn bản OneSelf này hỗ trợ (1).");
        return;
    }
    Importer(service, options, report).Run(data);
}

Json ExportStudyJson(StudyService& service, const one::ExportOptions& options)
{
    Json data;
    const auto subjects = service.Subjects(true);
    auto subjectUid = [&](std::optional<int64_t> id) -> std::string {
        if (id)
            for (const auto& s : subjects)
                if (s.id == *id)
                    return ToUtf8(s.uid);
        return {};
    };
    Json sj = Json::array();
    for (const auto& s : subjects) {
        Json o{ { "id", ToUtf8(s.uid) }, { "name", ToUtf8(s.name) }, { "color", ToUtf8(one::HexColor(s.color)) } };
        if (s.dailyGoal)
            o["dailyGoal"] = *s.dailyGoal;
        if (s.archived)
            o["archived"] = true;
        sj.push_back(std::move(o));
    }
    data["subjects"] = std::move(sj);

    const auto exams = service.Exams(true);
    Json ej = Json::array();
    for (const auto& e : exams) {
        Json o{ { "id", ToUtf8(e.uid) }, { "name", ToUtf8(e.name) } };
        if (e.subjectId)
            o["subject"] = subjectUid(e.subjectId);
        o["totalMode"] = ModeCode(e.mode);
        o["total"] = { { "min", e.totalMin }, { "max", e.totalMax }, { "step", e.totalStep } };
        if (e.target)
            o["target"] = *e.target;
        if (e.targetDate)
            o["targetDate"] = e.targetDate->ToIso();
        if (!e.description.empty())
            o["description"] = ToUtf8(e.description);
        if (e.archived)
            o["archived"] = true;
        Json skills = Json::array();
        for (const auto& k : e.skills) {
            Json x{ { "id", ToUtf8(k.key) }, { "name", ToUtf8(k.name) }, { "min", k.min }, { "max", k.max }, { "step", k.step } };
            if (k.target)
                x["target"] = *k.target;
            skills.push_back(std::move(x));
        }
        o["skills"] = std::move(skills);
        ej.push_back(std::move(o));
    }
    data["exams"] = std::move(ej);

    Json sessions = Json::array();
    Json attempts = Json::array();
    if (options.includeHistory) {
        auto list = service.Sessions(std::nullopt, std::nullopt);
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            Json o{ { "id", ToUtf8(it->uid) }, { "date", it->date.ToIso() }, { "subject", subjectUid(it->subjectId) },
                    { "seconds", it->seconds } };
            if (it->startMinute)
                o["startMinute"] = *it->startMinute;
            if (!it->note.empty())
                o["note"] = ToUtf8(it->note);
            sessions.push_back(std::move(o));
        }
        for (const auto& e : exams) {
            for (const auto& a : service.Attempts(e.id)) {
                Json o{ { "id", ToUtf8(a.uid) }, { "exam", ToUtf8(e.uid) }, { "date", a.date.ToIso() },
                        { "kind", KindCode(a.kind) } };
                if (a.totalOverride)
                    o["total"] = *a.totalOverride;
                if (!a.source.empty())
                    o["source"] = ToUtf8(a.source);
                if (!a.note.empty())
                    o["note"] = ToUtf8(a.note);
                Json sc = Json::object();
                for (const auto& k : e.skills) {
                    auto f = a.scores.find(k.id);
                    if (f != a.scores.end())
                        sc[ToUtf8(k.key)] = f->second;
                }
                if (!sc.empty())
                    o["scores"] = std::move(sc);
                attempts.push_back(std::move(o));
            }
        }
    }
    data["sessions"] = std::move(sessions);
    data["attempts"] = std::move(attempts);
    return data;
}

} // namespace study
