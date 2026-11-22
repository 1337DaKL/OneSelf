#pragma once
// Module Tập trung: ghi nhận (cục bộ) hôm nay bạn dùng ứng dụng nào, vào trang web nào bao lâu,
// và nhắc khi thời gian dùng mạng xã hội vượt hạn mức. Chỉ lưu TỔNG SỐ GIÂY theo ngày/tên ứng dụng/tên trang
// (không lưu tiêu đề cửa sổ, không lưu địa chỉ trang).

#include <map>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace focus {

inline constexpr wchar_t kModuleId[] = L"focus";

enum class Kind { App, Site };

struct UsageRow {
    Kind         kind = Kind::App;
    std::wstring name;
    int          seconds = 0;
    bool         social = false;
};

// Quy tắc nhận diện: "Nhãn|từ khóa1;từ khóa2|1" (1 = tính là mạng xã hội, 0 = không).
// Trình duyệt: từ khóa khớp với tiêu đề tab. Ứng dụng khác: từ khóa khớp với tên file .exe.
struct Rule {
    std::wstring              label;
    std::vector<std::wstring> keywords;   // đã hạ chữ thường
    bool                      social = false;
};

std::wstring       DefaultRulesText();
std::vector<Rule>  ParseRules(const std::wstring& text, std::wstring* errors = nullptr);

struct Settings {
    bool enabled = true;
    int  limitMinutes = 30;     // hạn mức mạng xã hội mỗi ngày
    int  repeatMinutes = 10;    // sau khi vượt, cứ thêm từng này phút dùng lại nhắc
};

class FocusRepository {
public:
    explicit FocusRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    Settings Load();
    void     Save(const Settings& s);
    std::wstring RulesText();                  // trống -> mặc định
    void         SaveRulesText(const std::wstring& text);

    void AddUsage(const std::wstring& dayIso, Kind kind, const std::wstring& name, int seconds, bool social);
    std::vector<UsageRow> Usage(const one::Date& from, const one::Date& to);   // gộp nhiều ngày, giảm dần theo giây
    int  SocialSeconds(const one::Date& day);
    int  TotalSeconds(const one::Date& day);   // tổng thời gian dùng máy (cộng theo ứng dụng)
    std::map<int64_t, int> SocialByDay(const one::Date& from, const one::Date& to);   // serial -> giây
    void ClearAll();
    void Prune(int keepDays = 400);

    void Publish(const char* topic);

private:
    one::ICoreServices& core_;
};

} // namespace focus
