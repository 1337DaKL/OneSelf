#pragma once
// Widget trên trang Tổng quan. Module chỉ trả DỮ LIỆU, lõi vẽ thống nhất.

#include <string>
#include <variant>
#include <vector>
#include "ChartModel.h"

namespace one {

struct StatCard {
    std::wstring value;          // "12 ngày"
    std::wstring caption;        // "Chuỗi ngày học"
    std::wstring delta;          // "+3 so với tuần trước" (tùy chọn)
    COLORREF     accent = RGB(26, 115, 232);
    double       progress = -1;  // 0..1 để vẽ thanh tiến độ; <0 = không vẽ
};

struct ListRow {
    std::wstring text, detail;
    COLORREF     marker = RGB(154, 160, 166);
    std::wstring key;            // truyền lại cho OnClick
    bool         warn = false;   // tô đỏ (quá hạn...)
};

struct ShortList {
    std::vector<ListRow> rows;
    std::wstring         emptyText;
};

struct MiniChart {
    ChartModel model;
};

using WidgetContent = std::variant<StatCard, ShortList, MiniChart>;

enum class WidgetSize { Small /*1x1*/, Wide /*2x1*/, Large /*2x2*/ };

class IDashboardWidget {
public:
    virtual ~IDashboardWidget() = default;
    virtual std::wstring Id() const = 0;                          // duy nhất trong module
    virtual std::wstring Title() const = 0;
    virtual WidgetSize   Size() const { return WidgetSize::Small; }
    virtual std::vector<std::string> RefreshTopics() const = 0;   // event làm widget cần tải lại
    virtual WidgetContent Build() = 0;                            // truy vấn DB, trả dữ liệu
    virtual void OnClick(const std::wstring& rowKey) { (void)rowKey; }
};

} // namespace one
