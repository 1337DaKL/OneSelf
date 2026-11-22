#pragma once
// nlohmann::json dùng chung + helper đọc/ghi chuỗi tiếng Việt.
// windows.h định nghĩa macro min/max làm hỏng json.hpp, nên tạm bỏ chúng khi include.

#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include <nlohmann/json.hpp>
#pragma pop_macro("max")
#pragma pop_macro("min")

#include <string>
#include <string_view>
#include "Text.h"

namespace one {

// ordered_json: giữ nguyên thứ tự trường khi đọc và ghi, để file JSON xuất ra dễ đọc/sửa bằng tay
// ("id", "title" đứng trước "children") và thứ tự module trong file được tôn trọng khi nhập.
using Json = nlohmann::ordered_json;

// Lấy chuỗi (UTF-8 trong JSON) thành std::wstring; trả def nếu thiếu hoặc không phải chuỗi.
inline std::wstring JsonGetWString(const Json& obj, const char* key, std::wstring_view def = {})
{
    if (obj.is_object()) {
        auto it = obj.find(key);
        if (it != obj.end() && it->is_string())
            return FromUtf8(it->get_ref<const std::string&>());
    }
    return std::wstring(def);
}

inline Json JsonFromW(std::wstring_view w) { return Json(ToUtf8(w)); }

} // namespace one
