#pragma once
// Module Tổng kết: gom số liệu của các module khác (CHỈ ĐỌC) thành báo cáo theo ngày / tuần / tháng:
// việc đã làm, thống kê, nhận xét. Module nào chưa bật hoặc chưa có dữ liệu thì phần đó tự bỏ qua.

#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace summary {

inline constexpr wchar_t kModuleId[] = L"summary";

enum class Period { Day, Week, Month };

struct Range {
    one::Date from, to;
    std::wstring Title(Period p) const;   // "Thứ hai, 22/11/2026", "Tuần 47 (16/11 – 22/11/2026)", "Tháng 11/2026"
};

Range RangeOf(Period p, const one::Date& anchor);
Range PreviousRange(Period p, const Range& r);
one::Date Shift(Period p, const one::Date& anchor, int steps);

struct Line {
    std::wstring text;
    std::wstring value;       // cột phải (tùy chọn)
    double       ratio = -1;  // >= 0: vẽ thanh tỉ lệ (0..1)
    COLORREF     color = RGB(95, 99, 104);
    bool         bullet = false;
};

struct Section {
    std::wstring      title;
    COLORREF          accent = RGB(26, 115, 232);
    std::vector<Line> lines;
    bool              insight = false;   // thẻ "Nhận xét": vẽ rộng cả hàng, chữ lớn hơn
};

// Ô số liệu lớn ở đầu báo cáo.
struct Kpi {
    std::wstring title;       // "Học tập"
    std::wstring value;       // "5 giờ 20 phút"
    std::wstring sub;         // "+25% so với kỳ trước"
    COLORREF     accent = RGB(26, 115, 232);
    COLORREF     subColor = RGB(95, 99, 104);
    double       ratio = -1;  // 0..1: thanh tiến độ dưới ô
};

// Số liệu từng ngày (tuần/tháng) cho biểu đồ cột.
struct DayPoint {
    one::Date date;
    int       studySec = 0;
    int       socialSec = 0;
};

struct Report {
    std::wstring         title;
    std::vector<Kpi>      kpis;
    std::vector<DayPoint> daily;        // rỗng với báo cáo theo ngày
    int                   socialLimitSec = 0;   // hạn mức mạng xã hội mỗi ngày (vẽ đường nét đứt)
    std::vector<Section> sections;
    std::wstring         PlainText() const;
};

class SummaryService {
public:
    explicit SummaryService(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }
    Report Build(Period p, const one::Date& anchor);

private:
    one::ICoreServices& core_;
};

} // namespace summary
