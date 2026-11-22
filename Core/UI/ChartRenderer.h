#pragma once
// Vẽ ChartModel bằng GDI+ (không trạng thái giữa các lần vẽ ngoài bố cục cuối cùng để tra tooltip).

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ChartModel.h"

namespace one {

std::wstring FormatChartValue(double v, ValueFmt fmt);

struct ChartHit {
    int              series = -1;
    int              point = -1;
    Gdiplus::PointF  pos;
};

class ChartRenderer {
public:
    // compact: không tiêu đề/chú thích, ít nhãn (dùng cho widget nhỏ).
    void Draw(Gdiplus::Graphics& g, const Gdiplus::RectF& bounds, const ChartModel& model, bool compact = false);
    std::optional<ChartHit> HitTest(float x, float y, float radius = 10.f) const;
    std::wstring XLabel(double x) const;
    const ChartModel& Model() const { return model_; }

private:
    float MapX(double x) const;
    float MapY(double y) const;
    void  ComputeRanges();

    ChartModel                                model_;
    Gdiplus::RectF                            plot_;
    double                                    xMin_ = 0, xMax_ = 1, yMin_ = 0, yMax_ = 1, yStep_ = 1;
    std::vector<std::vector<Gdiplus::PointF>> positions_;
};

} // namespace one
