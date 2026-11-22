#pragma once
// Nghiệp vụ + truy cập dữ liệu module Học tập (module nhỏ nên gộp repository vào service).

#include <functional>
#include <map>
#include <optional>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Lookup.h"
#include "Modules/Study/Model/StudyTypes.h"

namespace study {

class StudyService {
public:
    explicit StudyService(one::ICoreServices& core) : core_(core), db_(core.Db()) {}
    one::ICoreServices& Core() { return core_; }

    // ---- Môn học
    std::vector<Subject>   Subjects(bool includeArchived = true);
    std::optional<Subject> FindSubjectByUid(const std::wstring& uid);
    int64_t                UpsertSubject(const Subject& s, int sortOrder);   // theo uid (dùng khi nhập JSON)
    one::LookupDescriptor  SubjectLookup() const;

    // ---- Nhật ký học
    std::vector<Session>   Sessions(std::optional<Date> from, std::optional<Date> to);
    std::optional<Session> GetSession(int64_t id);
    std::optional<Session> FindSessionByUid(const std::wstring& uid);
    int64_t                SaveSession(Session s);
    void                   DeleteSession(int64_t id);
    std::map<int64_t, int> SecondsByDay(const Date& from, const Date& to);         // serial -> giây
    HourStats              SecondsByHour(const Date& from, const Date& to, int subjectFilter = 0);   // học vào giờ nào
    std::map<int64_t, int> SecondsBySubject(const Date& from, const Date& to);     // subjectId -> giây
    StreakInfo             Streak();

    // ---- Kỳ thi & điểm
    std::vector<Exam>      Exams(bool includeArchived = true);
    std::optional<Exam>    GetExam(int64_t id);
    std::optional<Exam>    FindExamByUid(const std::wstring& uid);
    int64_t                SaveExam(Exam e);
    void                   DeleteExam(int64_t id);
    std::vector<Attempt>   Attempts(int64_t examId);   // theo ngày tăng dần
    std::optional<Attempt> GetAttempt(int64_t id);
    std::optional<Attempt> FindAttemptByUid(const std::wstring& uid);
    int64_t                SaveAttempt(Attempt a);
    void                   DeleteAttempt(int64_t id);

    // ---- Cài đặt & nhắc học
    int  MaxMissedDays() { return static_cast<int>(core_.Settings().GetInt("streak.maxMissedDays", 1)); }
    // Số giây tối thiểu để một ngày tính là "có học" (mặc định 1: học 1 giây cũng là học).
    // Cài đặt cũ "streak.minMinutes" (phút) vẫn được hiểu nếu chưa có "streak.minSeconds".
    int  MinSeconds()
    {
        auto& st = core_.Settings();
        if (st.GetRaw("streak.minSeconds"))
            return static_cast<int>(st.GetInt("streak.minSeconds", 1));
        const int64_t legacy = st.GetInt("streak.minMinutes", 1);
        return static_cast<int>(legacy <= 1 ? 1 : legacy * 60);   // mặc định cũ 1 phút nghĩa là "có học là tính" -> 1 giây
    }
    bool ReminderEnabled() { return core_.Settings().GetBool("reminder.enabled", true); }
    bool SkipIfStudied() { return core_.Settings().GetBool("reminder.skipIfStudied", true); }
    int  ReminderMinute();   // phút trong ngày từ "reminder.time" (mặc định 21:00)
    void SyncReminder();

    std::function<std::wstring(const one::ChangeEntry&)> HistoryDescriber();

private:
    static Session ReadSession(one::IStatement& st);
    void           LoadSkills(Exam& e);
    std::wstring   SubjectName(int64_t id);
    void           Publish(const char* topic, one::Json payload);

    one::ICoreServices& core_;
    one::IDatabase&     db_;
};

} // namespace study
