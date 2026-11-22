#pragma once
// Kiểu dữ liệu điều hướng dùng chung giữa lõi và module.

#include <string>
#include <vector>
#include "Json.h"

namespace one {

// Nút con trên cây điều hướng (ví dụ mỗi kế hoạch, mỗi quỹ).
struct NavNode {
    std::wstring key;                 // khóa ổn định, ví dụ L"plan:plan-2026-2029"
    std::wstring text;
    std::vector<NavNode> children;
};

// Yêu cầu mở một view của module. Lõi coi (moduleId, navKey) là định danh tab:
// mở lại cùng khóa thì kích hoạt tab cũ thay vì tạo tab mới.
struct ViewRequest {
    std::wstring navKey;              // rỗng = view mặc định của module
    Json         args;                // tham số tùy ý (ví dụ chọn sẵn một mục)
};

// Đích mở khi người dùng bấm vào thông báo / nhắc nhở / liên kết.
struct OpenTarget {
    std::wstring moduleId;
    ViewRequest  request;
};

} // namespace one
