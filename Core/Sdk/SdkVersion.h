#pragma once

// Phiên bản hợp đồng giữa lõi và module (interface trong Core/Sdk).
// Tăng số này mỗi khi thay đổi interface làm mất tương thích nhị phân
// (thêm/bớt/đổi thứ tự hàm ảo, đổi layout struct dùng chung).
#define ONE_SDK_API_VERSION 1

namespace one {
// Định danh dành riêng cho lõi: dùng trong _schema_versions, core_settings, nhật ký...
inline constexpr wchar_t kCoreModuleId[] = L"core";
}
