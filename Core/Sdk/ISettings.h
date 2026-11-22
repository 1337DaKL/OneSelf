#pragma once
// Cài đặt key-value của module (bảng core_settings), đã được lõi gắn sẵn moduleId.
// Giá trị lưu dạng chuỗi; các hàm Get*/Set* có kiểu là helper không ảo.

#include <cstdint>
#include <cwchar>
#include <optional>
#include <string>
#include <string_view>
#include "Json.h"

namespace one {

class ISettings {
public:
    virtual ~ISettings() = default;
    virtual std::optional<std::wstring> GetRaw(std::string_view key) = 0;
    virtual void SetRaw(std::string_view key, std::wstring_view value) = 0;
    virtual void Remove(std::string_view key) = 0;

    std::wstring GetString(std::string_view key, std::wstring_view def = {})
    {
        auto v = GetRaw(key);
        return v ? *v : std::wstring(def);
    }
    int64_t GetInt(std::string_view key, int64_t def = 0)
    {
        auto v = GetRaw(key);
        if (!v || v->empty())
            return def;
        wchar_t* end = nullptr;
        const long long r = std::wcstoll(v->c_str(), &end, 10);
        return (end && *end == L'\0') ? r : def;
    }
    bool GetBool(std::string_view key, bool def = false)
    {
        auto v = GetRaw(key);
        if (!v)
            return def;
        return *v == L"1" || *v == L"true";
    }
    Json GetJson(std::string_view key, const Json& def = Json())
    {
        auto v = GetRaw(key);
        if (!v)
            return def;
        Json j = Json::parse(ToUtf8(*v), nullptr, /*allow_exceptions*/ false);
        return j.is_discarded() ? def : j;
    }

    void SetString(std::string_view key, std::wstring_view v) { SetRaw(key, v); }
    void SetInt(std::string_view key, int64_t v) { SetRaw(key, std::to_wstring(v)); }
    void SetBool(std::string_view key, bool v) { SetRaw(key, v ? L"1" : L"0"); }
    void SetJson(std::string_view key, const Json& v) { SetRaw(key, FromUtf8(v.dump())); }
};

} // namespace one
