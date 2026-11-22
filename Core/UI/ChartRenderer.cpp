#include "pch.h"
#include "Core/UI/ChartRenderer.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Date.h"
#include <cmath>

using namespace Gdiplus;

namespace one {

namespace {

Color ToColor(COLORREF c, BYTE alpha = 255)
{
    return Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

double NiceStep(double range, int targetTicks)
{
    if (range <= 0)
        return 1;
    const double raw = range / targetTicks;
    const double mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double n = raw / mag;
    const double nice = n < 1.5 ? 1 : n < 3 ? 2 : n < 7 ? 5 : 10;
    return nice * mag;
}

const wchar_t* kFontName = L"Segoe UI";

} // namespace

std::wstring FormatChartValue(double v, ValueFmt fmt)
{
    wchar_t buf[64];
    switch (fmt) {
    case ValueFmt::MoneyVnd:
        return FormatMoneyShort(static_cast<int64_t>(std::llround(v)));
    case ValueFmt::Minutes: {
        const long long m = std::llround(v);
        if (m >= 60 && m % 60 == 0)
            swprintf_s(buf, L"%lldh", m / 60);
        else if (m >= 60)
            swprintf_s(buf, L"%lldh%02lld", m / 60, m % 60);
        else
            swprintf_s(buf, L"%lldp", m);
        return buf;
    }
    case ValueFmt::Seconds: {
        const long long t = (std::max)(0LL, std::llround(v));
        const long long h = t / 3600, m = (t / 60) % 60, s = t % 60;
        if (h > 0 && m == 0 && s == 0)
            swprintf_s(buf, L"%lldh", h);
        else if (h > 0 && s == 0)
            swprintf_s(buf, L"%lldh%02lldp", h, m);
        else if (h > 0)
            swprintf_s(buf, L"%lldh%02lldp%02llds", h, m, s);
        else if (m > 0 && s == 0)
            swprintf_s(buf, L"%lldp", m);
        else if (m > 0)
            swprintf_s(buf, L"%lldp%02llds", m, s);
        else
            swprintf_s(buf, L"%llds", s);
        return buf;
    }
    case ValueFmt::Percent:
        swprintf_s(buf, L"%.0f%%", v);
        return buf;
    default:
        swprintf_s(buf, L"%g", std::round(v * 100) / 100);
        return buf;
    }
}

void ChartRenderer::ComputeRanges()
{
    bool any = false;
    double xmin = 0, xmax = 0, ymin = 0, ymax = 0;
    for (const auto& s : model_.series)
        for (const auto& p : s.points) {
            if (!any) {
                xmin = xmax = p.x;
                ymin = ymax = p.y;
                any = true;
            }
            xmin = (std::min)(xmin, p.x);
            xmax = (std::max)(xmax, p.x);
            ymin = (std::min)(ymin, p.y);
            ymax = (std::max)(ymax, p.y);
        }
    for (const auto& t : model_.targets) {
        if (!any) {
            ymin = ymax = t.y;
            any = true;
        }
        ymin = (std::min)(ymin, t.y);
        ymax = (std::max)(ymax, t.y);
    }
    for (const auto& m : model_.markers) {
        xmin = any ? (std::min)(xmin, m.x) : m.x;
        xmax = any ? (std::max)(xmax, m.x) : m.x;
    }
    if (model_.yFormat == ValueFmt::MoneyVnd || model_.yFormat == ValueFmt::Minutes || model_.yFormat == ValueFmt::Percent ||
        model_.yFormat == ValueFmt::Seconds)
        ymin = (std::min)(ymin, 0.0);
    if (model_.yMin) ymin = *model_.yMin;
    if (model_.yMax) ymax = *model_.yMax;
    if (ymax <= ymin) {
        // Dữ liệu phẳng (ví dụ toàn 0): chọn khoảng mặc định hợp lý theo đơn vị để nhãn trục không lặp.
        switch (model_.yFormat) {
        case ValueFmt::Minutes:  ymax = ymin + 60; break;
        case ValueFmt::Seconds:  ymax = ymin + 3600; break;
        case ValueFmt::Percent:  ymax = ymin + 100; break;
        case ValueFmt::MoneyVnd: ymax = ymin + 1000000; break;
        default:                 ymax = ymin + 1; break;
        }
    }

    if (model_.xAxis == AxisKind::Category) {
        xmin = -0.5;
        size_t n = 0;
        for (const auto& s : model_.series)
            n = (std::max)(n, s.points.size());
        xmax = static_cast<double>(n) - 0.5;
        if (n == 0)
            xmax = 0.5;
    } else {
        if (model_.xMin) xmin = *model_.xMin;
        if (model_.xMax) xmax = *model_.xMax;
        // Trục ngày chỉ có 1–vài ngày: mở rộng tối thiểu 1 tuần để cột không phình to.
        if (model_.xAxis == AxisKind::Date && xmax - xmin < 6)
            xmin = xmax - 6;
        // Chừa lề để cột/marker đầu cuối không dính trục.
        double span = xmax - xmin;
        if (span <= 0)
            span = model_.xAxis == AxisKind::Date ? 30 : 1;
        bool hasBars = false;
        for (const auto& s : model_.series)
            hasBars = hasBars || s.kind == SeriesKind::Bar;
        const double pad = hasBars ? 0.6 : span * 0.03;
        xmin -= pad;
        xmax += pad;
        if (xmax <= xmin)
            xmax = xmin + 1;
    }
    yStep_ = NiceStep(ymax - ymin, 5);
    if (model_.yFormat == ValueFmt::Seconds) {
        // Bậc thang thời gian dễ đọc: 1s, 5s, 15s, 30s, 1p, 5p, 15p, 30p, 1h, 2h...
        static const double kLadder[] = { 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 14400, 21600, 43200, 86400 };
        const double want = (ymax - ymin) / 5.0;
        yStep_ = kLadder[sizeof(kLadder) / sizeof(kLadder[0]) - 1];
        for (double step : kLadder)
            if (step >= want) {
                yStep_ = step;
                break;
            }
    }
    if (model_.yFormat == ValueFmt::Minutes || model_.yFormat == ValueFmt::MoneyVnd)
        yStep_ = (std::max)(yStep_, 1.0);   // không có "nửa phút" / "nửa đồng"
    yMin_ = std::floor(ymin / yStep_) * yStep_;
    yMax_ = std::ceil(ymax / yStep_) * yStep_;
    if (yMax_ - yMin_ < yStep_)
        yMax_ = yMin_ + yStep_;
    xMin_ = xmin;
    xMax_ = xmax;
}

float ChartRenderer::MapX(double x) const
{
    return plot_.X + static_cast<float>((x - xMin_) / (xMax_ - xMin_)) * plot_.Width;
}

float ChartRenderer::MapY(double y) const
{
    return plot_.GetBottom() - static_cast<float>((y - yMin_) / (yMax_ - yMin_)) * plot_.Height;
}

std::wstring ChartRenderer::XLabel(double x) const
{
    if (model_.xAxis == AxisKind::Date) {
        const Date d = Date::FromSerial(static_cast<int64_t>(std::llround(x)));
        return d.ToDisplay();
    }
    if (model_.xAxis == AxisKind::Category) {
        const auto i = static_cast<size_t>(std::llround(x));
        for (const auto& s : model_.series)
            if (i < s.points.size() && !s.points[i].label.empty())
                return s.points[i].label;
    }
    return FormatChartValue(x, ValueFmt::Number);
}

void ChartRenderer::Draw(Graphics& g, const RectF& bounds, const ChartModel& model, bool compact)
{
    model_ = model;
    ComputeRanges();
    positions_.assign(model_.series.size(), {});

    const float fontPx = compact ? 10.f : 12.f;
    Gdiplus::Font font(kFontName, fontPx, FontStyleRegular, UnitPixel);
    Gdiplus::Font bold(kFontName, compact ? 11.f : 14.f, FontStyleBold, UnitPixel);
    SolidBrush textBrush(Color(255, 95, 99, 104));
    SolidBrush darkBrush(Color(255, 32, 33, 36));
    StringFormat right;
    right.SetAlignment(StringAlignmentFar);
    right.SetLineAlignment(StringAlignmentCenter);
    StringFormat center;
    center.SetAlignment(StringAlignmentCenter);

    float top = bounds.Y + 4;
    // ---- tiêu đề + chú thích
    if (!compact) {
        if (!model_.title.empty()) {
            g.DrawString(model_.title.c_str(), -1, &bold, PointF(bounds.X + 4, top), &darkBrush);
            top += 20;
        }
        float lx = bounds.X + 4;
        auto legend = [&](const std::wstring& name, COLORREF c, bool dashed) {
            if (name.empty())
                return;
            Pen pen(ToColor(c), 3);
            if (dashed)
                pen.SetDashStyle(DashStyleDash);
            g.DrawLine(&pen, lx, top + fontPx * 0.6f, lx + 18, top + fontPx * 0.6f);
            RectF box;
            g.MeasureString(name.c_str(), -1, &font, PointF(0, 0), &box);
            g.DrawString(name.c_str(), -1, &font, PointF(lx + 22, top), &textBrush);
            lx += 22 + box.Width + 14;
        };
        for (const auto& s : model_.series)
            legend(s.name, s.color, s.dashed);
        for (const auto& t : model_.targets)
            legend(t.label, t.color, true);
        top += fontPx + 10;
    }

    // ---- vùng vẽ: lề trái cho nhãn Y, lề dưới cho nhãn X
    float yLabelW = 0;
    for (double v = yMin_; v <= yMax_ + yStep_ / 2; v += yStep_) {
        RectF box;
        g.MeasureString(FormatChartValue(v, model_.yFormat).c_str(), -1, &font, PointF(0, 0), &box);
        yLabelW = (std::max)(yLabelW, box.Width);
    }
    plot_ = RectF(bounds.X + yLabelW + 8, top + 4, bounds.Width - yLabelW - 20, bounds.GetBottom() - top - fontPx - 16);
    if (plot_.Width < 20 || plot_.Height < 20)
        return;

    // ---- lưới ngang + nhãn Y
    Pen grid(Color(255, 232, 234, 237), 1);
    for (double v = yMin_; v <= yMax_ + yStep_ / 2; v += yStep_) {
        const float y = MapY(v);
        g.DrawLine(&grid, plot_.X, y, plot_.GetRight(), y);
        g.DrawString(FormatChartValue(v, model_.yFormat).c_str(), -1, &font,
                     RectF(bounds.X, y - fontPx, yLabelW + 4, fontPx * 2), &right, &textBrush);
    }
    Pen axis(Color(255, 189, 193, 198), 1);
    g.DrawLine(&axis, plot_.X, plot_.GetBottom(), plot_.GetRight(), plot_.GetBottom());

    // ---- nhãn X
    const float labelY = plot_.GetBottom() + 4;
    if (model_.xAxis == AxisKind::Date) {
        const Date a = Date::FromSerial(static_cast<int64_t>(std::ceil(xMin_)));
        const Date b = Date::FromSerial(static_cast<int64_t>(std::floor(xMax_)));
        const int months = (b.y - a.y) * 12 + (b.m - a.m) + 1;
        if (months <= 2) {
            // Khoảng ngắn: nhãn theo ngày.
            const int days = static_cast<int>(b.ToSerial() - a.ToSerial()) + 1;
            const int step = (std::max)(1, days / (compact ? 4 : 8));
            for (int64_t s = a.ToSerial(); s <= b.ToSerial(); s += step) {
                const Date d = Date::FromSerial(s);
                wchar_t lbl[16];
                swprintf_s(lbl, L"%02d/%02d", d.d, d.m);
                const float x = MapX(static_cast<double>(s));
                g.DrawString(lbl, -1, &font, RectF(x - 30, labelY, 60, fontPx + 4), &center, &textBrush);
            }
        } else {
            int step = 1;
            for (int cand : { 1, 2, 3, 6, 12, 24 }) {
                step = cand;
                if (months / cand <= (compact ? 4 : 9))
                    break;
            }
            Date d = a.FirstOfMonth();
            if (d < a)
                d = d.AddMonths(1);
            while ((d.m - 1) % step != 0)
                d = d.AddMonths(1);
            for (; !(b < d); d = d.AddMonths(step)) {
                wchar_t lbl[16];
                swprintf_s(lbl, L"%02d/%02d", d.m, d.y % 100);
                const float x = MapX(static_cast<double>(d.ToSerial()));
                g.DrawLine(&grid, x, plot_.Y, x, plot_.GetBottom());
                g.DrawString(lbl, -1, &font, RectF(x - 30, labelY, 60, fontPx + 4), &center, &textBrush);
            }
        }
    } else if (model_.xAxis == AxisKind::Category) {
        size_t n = 0;
        for (const auto& s : model_.series)
            n = (std::max)(n, s.points.size());
        const size_t step = (std::max<size_t>)(1, n / (compact ? 4 : 10));
        for (size_t i = 0; i < n; i += step) {
            const float x = MapX(static_cast<double>(i));
            g.DrawString(XLabel(static_cast<double>(i)).c_str(), -1, &font, RectF(x - 40, labelY, 80, fontPx + 4),
                         &center, &textBrush);
        }
    } else {
        const double step = NiceStep(xMax_ - xMin_, compact ? 4 : 8);
        for (double v = std::ceil(xMin_ / step) * step; v <= xMax_; v += step) {
            const float x = MapX(v);
            g.DrawString(FormatChartValue(v, ValueFmt::Number).c_str(), -1, &font, RectF(x - 30, labelY, 60, fontPx + 4),
                         &center, &textBrush);
        }
    }

    g.SetClip(RectF(plot_.X - 1, plot_.Y - 6, plot_.Width + 2, plot_.Height + 7));

    // ---- mốc dọc
    for (const auto& m : model_.markers) {
        Pen pen(ToColor(m.color), 1);
        pen.SetDashStyle(DashStyleDot);
        const float x = MapX(m.x);
        g.DrawLine(&pen, x, plot_.Y, x, plot_.GetBottom());
        if (!compact && !m.label.empty()) {
            SolidBrush b(ToColor(m.color));
            g.DrawString(m.label.c_str(), -1, &font, PointF(x + 3, plot_.Y), &b);
        }
    }

    // ---- chuỗi số liệu
    // Độ rộng cột: theo khoảng cách nhỏ nhất giữa các x của các chuỗi cột.
    int barSeries = 0;
    for (const auto& s : model_.series)
        if (s.kind == SeriesKind::Bar)
            ++barSeries;
    float slotW = plot_.Width;
    bool  hasPair = false;
    for (const auto& s : model_.series)
        for (size_t i = 1; i < s.points.size(); ++i) {
            const float gap = std::fabs(MapX(s.points[i].x) - MapX(s.points[i - 1].x));
            if (gap > 0.5f) {
                slotW = (std::min)(slotW, gap);
                hasPair = true;
            }
        }
    // Hạng mục, hoặc chỉ có 1 điểm: một ô = 1 đơn vị trục (1 ngày với trục ngày).
    if (model_.xAxis == AxisKind::Category || !hasPair)
        slotW = (std::min)(slotW, (std::max)(4.f, MapX(1) - MapX(0)));
    const float barW = barSeries ? (std::max)(2.f, slotW * 0.75f / barSeries) : 0;
    int barIndex = 0;

    for (size_t si = 0; si < model_.series.size(); ++si) {
        const auto& s = model_.series[si];
        auto& pos = positions_[si];
        for (const auto& p : s.points)
            pos.emplace_back(MapX(p.x), MapY(p.y));
        if (pos.empty())
            continue;
        const Color col = ToColor(s.color);
        switch (s.kind) {
        case SeriesKind::Bar: {
            SolidBrush b(col);
            const float base = MapY((std::max)(yMin_, 0.0));
            const float offset = (barIndex - (barSeries - 1) / 2.f) * barW;
            for (auto& pt : pos) {
                const float x = pt.X + offset - barW / 2;
                const float yTop = (std::min)(pt.Y, base);
                g.FillRectangle(&b, x, yTop, barW - 1, std::fabs(base - pt.Y));
                pt.X += offset;
            }
            ++barIndex;
            break;
        }
        case SeriesKind::Area:
        case SeriesKind::Line:
        case SeriesKind::Step: {
            std::vector<PointF> path;
            for (size_t i = 0; i < pos.size(); ++i) {
                if (s.kind == SeriesKind::Step && i > 0)
                    path.emplace_back(pos[i].X, pos[i - 1].Y);
                path.push_back(pos[i]);
            }
            if (s.kind == SeriesKind::Area && path.size() > 1) {
                std::vector<PointF> poly = path;
                const float base = MapY((std::max)(yMin_, 0.0));
                poly.emplace_back(path.back().X, base);
                poly.emplace_back(path.front().X, base);
                SolidBrush fill(ToColor(s.color, 50));
                g.FillPolygon(&fill, poly.data(), static_cast<INT>(poly.size()));
            }
            Pen pen(col, compact ? 1.5f : 2.f);
            if (s.dashed)
                pen.SetDashStyle(DashStyleDash);
            if (path.size() > 1)
                g.DrawLines(&pen, path.data(), static_cast<INT>(path.size()));
            if (s.markers) {
                const float r = compact ? 2.5f : 3.5f;
                SolidBrush fill(col);
                SolidBrush white(Color(255, 255, 255, 255));
                Pen ring(col, 1.5f);
                for (size_t i = 0; i < pos.size(); ++i) {
                    if (s.points[i].hollow) {
                        g.FillEllipse(&white, pos[i].X - r, pos[i].Y - r, 2 * r, 2 * r);
                        g.DrawEllipse(&ring, pos[i].X - r, pos[i].Y - r, 2 * r, 2 * r);
                    } else {
                        g.FillEllipse(&fill, pos[i].X - r, pos[i].Y - r, 2 * r, 2 * r);
                    }
                }
            }
            break;
        }
        }
    }

    // ---- đường mục tiêu
    for (const auto& t : model_.targets) {
        Pen pen(ToColor(t.color), 1.5f);
        pen.SetDashStyle(DashStyleDash);
        const float y = MapY(t.y);
        g.DrawLine(&pen, plot_.X, y, plot_.GetRight(), y);
        if (!t.label.empty()) {
            SolidBrush b(ToColor(t.color));
            StringFormat rf;
            rf.SetAlignment(StringAlignmentFar);
            g.DrawString(t.label.c_str(), -1, &font, RectF(plot_.X, y - fontPx - 3, plot_.Width - 4, fontPx + 3), &rf, &b);
        }
    }
    g.ResetClip();
}

std::optional<ChartHit> ChartRenderer::HitTest(float x, float y, float radius) const
{
    std::optional<ChartHit> best;
    float bestD = radius * radius;
    for (size_t si = 0; si < positions_.size(); ++si) {
        const bool bar = model_.series[si].kind == SeriesKind::Bar;
        for (size_t pi = 0; pi < positions_[si].size(); ++pi) {
            const auto& p = positions_[si][pi];
            // Cột: chỉ cần trùng theo chiều ngang.
            const float dx = p.X - x, dy = bar ? 0.f : p.Y - y;
            const float d = dx * dx + dy * dy;
            if (d <= bestD) {
                bestD = d;
                best = ChartHit{ static_cast<int>(si), static_cast<int>(pi), p };
            }
        }
    }
    return best;
}

} // namespace one
