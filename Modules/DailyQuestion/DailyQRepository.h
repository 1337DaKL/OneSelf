#pragma once
// Module Câu hỏi mỗi ngày: mỗi ngày một câu hỏi để tự suy ngẫm, lưu câu trả lời theo ngày, chuỗi ngày liên tiếp.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace dailyq {

inline constexpr wchar_t kModuleId[] = L"dailyq";

struct Answer {
    int64_t      id = 0;
    std::wstring uid, day;        // day: "YYYY-MM-DD"
    std::wstring question, answer;
    bool         starred = false; // đáng nhớ
    std::wstring createdAt, updatedAt;
};

// Câu hỏi của một ngày (shift > 0: người dùng đã bấm "Câu hỏi khác").
std::wstring QuestionFor(const one::Date& day, int shift);

class DailyQRepository {
public:
    explicit DailyQRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<Answer>   ListAnswers();   // mới nhất trước
    std::optional<Answer> GetAnswer(const std::wstring& day);
    void SaveAnswer(const std::wstring& day, const std::wstring& question, const std::wstring& answer, bool starred);
    void DeleteAnswer(const std::wstring& day);
    bool AnsweredToday();
    int  Streak();                         // số ngày liên tiếp có trả lời (tính tới hôm nay hoặc hôm qua)

    int  QuestionShift(const one::Date& day);
    void SetQuestionShift(const one::Date& day, int shift);
    bool DailyReminderOn();
    void SetDailyReminder(bool on);
    void SyncReminders();                  // idempotent

    void UpsertAnswer(const Answer& a, bool& created);
    void ClearAll();

private:
    void Publish(const char* topic);
    one::ICoreServices& core_;
};

} // namespace dailyq
