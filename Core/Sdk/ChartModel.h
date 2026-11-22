#pragma once
// Mô hình dữ liệu biểu đồ dùng chung (CChartCtrl và widget MiniChart). Không chứa code vẽ.

#include <optional>
#include <string>
#include <vector>
#include <windows.h>

namespace one {

enum class SeriesKind { Line, Bar, Step, Area };
enum class AxisKind { Date, Category, Number };
enum class ValueFmt { Number, MoneyVnd, Score, Minutes, Percent, Seconds };

struct ChartPoint {
    double       x = 0;     // trục ngày: Date::ToSerial(); trục Category: chỉ số 0..n-1
    double       y = 0;
    std::wstring label;     // trục Category: nhãn trục X; ngoài ra hiện trong tooltip
    bool         hollow = false;   // marker rỗng (ví dụ điểm thi thử)
};

struct ChartSeries {
    std::wstring            name;
    COLORREF                color = RGB(26, 115, 232);
    SeriesKind              kind = SeriesKind::Line;
    std::vector<ChartPoint> points;
    bool                    dashed = false;
    bool                    markers = true;
};

struct TargetLine {          // đường mục tiêu ngang
    double       y = 0;
    std::wstring label;
    COLORREF     color = RGB(217, 48, 37);
};

struct XMarker {             // mốc thời gian dọc
    double       x = 0;
    std::wstring label;
    COLORREF     color = RGB(95, 99, 104);
};

struct ChartModel {
    std::wstring             title;
    AxisKind                 xAxis = AxisKind::Date;
    ValueFmt                 yFormat = ValueFmt::Number;
    std::optional<double>    yMin, yMax;
    std::optional<double>    xMin, xMax;   // cố định khoảng trục X (trục ngày: serial), ví dụ luôn hiện 30 ngày
    std::vector<ChartSeries> series;
    std::vector<TargetLine>  targets;
    std::vector<XMarker>     markers;
};

} // namespace one
