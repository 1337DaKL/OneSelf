#pragma once
// Mô tả một bảng "danh mục tự định nghĩa" (trạng thái, nhãn, môn học, quỹ...) để lõi
// mở hộp thoại sửa chung (IUiServices::EditLookup) — module không phải viết UI CRUD.
//
// Quy ước bảng: có cột id INTEGER PK, uid TEXT UNIQUE, và cột thứ tự (mặc định sort_order).
// Tên bảng/cột là hằng số trong code module (chỉ gồm a-z, 0-9, _), không bao giờ lấy từ người dùng.

#include <cstdint>
#include <string>
#include <vector>

namespace one {

// Date: lưu TEXT "YYYY-MM-DD"; Money: lưu INTEGER đồng, nhập được "6,5tr"/"500k".
enum class LookupColumnType { Text, Color, Integer, Bool, Choice, Date, Money };

struct LookupChoice {
    std::string  value;   // giá trị lưu DB
    std::wstring label;   // chữ hiển thị
};

struct LookupColumn {
    std::string               column;
    std::wstring              label;
    LookupColumnType          type = LookupColumnType::Text;
    bool                      required = false;
    std::vector<LookupChoice> choices;          // cho Choice
    std::wstring              defaultValue;     // dạng chuỗi: "1", "#1A73E8", "todo"...
    bool                      showInList = true;
    int64_t                   minValue = 0, maxValue = 1000000;   // cho Integer / Money (đặt maxValue lớn cho tiền)
};

struct LookupDescriptor {
    std::wstring              moduleId;         // ghi lịch sử thay đổi
    std::wstring              entityType;       // ví dụ L"status"
    std::wstring              title;            // L"Trạng thái"
    std::string               table;            // "plan_statuses"
    std::string               sortColumn = "sort_order";
    std::vector<LookupColumn> columns;          // cột đầu tiên là tên hiển thị
    // SQL đếm số chỗ đang dùng một dòng (tham số ?1 = id). Rỗng = luôn cho xóa.
    std::string               inUseSql;
    std::string               changedTopic;     // event phát sau khi thay đổi, ví dụ "planner.catalog.changed"
};

} // namespace one
