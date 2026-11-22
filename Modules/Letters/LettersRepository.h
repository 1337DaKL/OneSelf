#pragma once
// Module Thư gửi chính mình: thư niêm phong mở vào ngày định trước, câu hỏi mỗi ngày, nhìn lại một năm.
// Dữ liệu: letters_letters (thư), letters_answers (câu trả lời theo ngày). Mọi thao tác ghi đều ghi lịch sử + phát event.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace letters {

inline constexpr wchar_t kModuleId[] = L"letters";

enum class LetterState { Draft, Sealed, Ready, Opened };   // nháp · đã niêm phong · đến ngày mở · đã mở

struct Letter {
    int64_t      id = 0;
    std::wstring uid, title, body;
    std::wstring openDate;        // "YYYY-MM-DD"
    bool         sealed = false;
    std::wstring openedAt;        // ISO, rỗng = chưa mở
    std::wstring reflection;      // hồi âm của người viết lúc mở thư
    std::wstring createdAt, updatedAt;

    LetterState State(const one::Date& today) const;
};

// Câu trả lời mỗi ngày do module Câu hỏi mỗi ngày giữ; ở đây chỉ ĐỌC để làm báo cáo năm.
struct YearAnswer {
    std::wstring day, question, answer;
    bool         starred = false;
};

// Nhìn lại một năm chỉ mở vào buổi tối các ngày 29 và 30 tháng 12 (từ 18:00); báo đếm ngược trước 7 ngày.
inline constexpr int kReviewMonth = 12;
inline constexpr int kReviewFirstDay = 29;
inline constexpr int kReviewLastDay = 30;
inline constexpr int kReviewFromHour = 18;
inline constexpr int kReviewCountdownDays = 7;
bool ReviewOpen(const one::Date& day, int hour);

class LettersRepository {
public:
    explicit LettersRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    // ---- Thư
    std::vector<Letter>   ListLetters();   // sắp: đến ngày mở → chờ mở (gần nhất trước) → nháp → đã mở (mới nhất trước)
    std::optional<Letter> GetLetter(int64_t id);
    std::optional<Letter> FindLetterByUid(const std::wstring& uid);
    int64_t SaveDraft(Letter l);                 // chỉ thư chưa niêm phong
    void    Seal(int64_t id);                    // cần ngày mở sau hôm nay
    void    OpenLetter(int64_t id);              // ghi thời điểm mở
    void    SaveReflection(int64_t id, const std::wstring& text);
    void    DeleteLetter(int64_t id);

    // Câu trả lời trong một năm (đọc bảng của module Câu hỏi mỗi ngày; rỗng nếu module đó chưa có dữ liệu).
    std::vector<YearAnswer> ReadAnswersForYear(int year);

    // ---- Nhắc nhở (idempotent)
    void SyncReminders();

    // ---- Nhập/xuất JSON
    void UpsertLetter(const Letter& l, bool& created);
    void ClearAll();

private:
    void Publish(const char* topic);

    one::ICoreServices& core_;
};

} // namespace letters
