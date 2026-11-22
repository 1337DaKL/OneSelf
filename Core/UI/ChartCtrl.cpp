#include "pch.h"
#include "Core/UI/ChartCtrl.h"
#include "Core/Sdk/Money.h"
#include <cmath>

using namespace Gdiplus;

BEGIN_MESSAGE_MAP(CChartCtrl, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()

CChartCtrl::~CChartCtrl()
{
    if (GetSafeHwnd())
        DestroyWindow();
}

BOOL CChartCtrl::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::Create(cls, L"", WS_CHILD | WS_VISIBLE, CRect(), parent, id);
}

void CChartCtrl::SetModel(const one::ChartModel& model)
{
    m_model = model;
    m_hover.reset();
    if (GetSafeHwnd())
        Invalidate();
}

void CChartCtrl::SetEmptyText(const std::wstring& text)
{
    m_empty = text;
    if (GetSafeHwnd())
        Invalidate();
}

bool CChartCtrl::HasData() const
{
    for (const auto& s : m_model.series)
        if (!s.points.empty())
            return true;
    return false;
}

void CChartCtrl::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Invalidate();
}

void CChartCtrl::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));

    Graphics g(dc.GetSafeHdc());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    // Khung viền nhẹ
    Pen border(Color(255, 218, 220, 224), 1);
    g.DrawRectangle(&border, 0, 0, rc.Width() - 1, rc.Height() - 1);

    if (!HasData()) {
        Gdiplus::Font font(L"Segoe UI", 12.f, FontStyleRegular, UnitPixel);
        SolidBrush brush(Color(255, 95, 99, 104));
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        g.DrawString(m_empty.c_str(), -1, &font,
                     RectF(0, 0, static_cast<REAL>(rc.Width()), static_cast<REAL>(rc.Height())), &sf, &brush);
        return;
    }

    m_renderer.Draw(g, RectF(6, 4, static_cast<REAL>(rc.Width() - 10), static_cast<REAL>(rc.Height() - 8)), m_model);

    if (m_hover) {
        const auto& s = m_model.series[static_cast<size_t>(m_hover->series)];
        const auto& p = s.points[static_cast<size_t>(m_hover->point)];
        // Tooltip: tên chuỗi, nhãn trục X (+ ghi chú của điểm), giá trị đầy đủ.
        const std::wstring value = m_model.yFormat == one::ValueFmt::MoneyVnd
                                       ? one::FormatMoney(static_cast<int64_t>(std::llround(p.y)))
                                       : one::FormatChartValue(p.y, m_model.yFormat);
        std::wstring xl = m_renderer.XLabel(p.x);
        if (!p.label.empty() && m_model.xAxis != one::AxisKind::Category)
            xl += L" — " + p.label;
        const std::wstring text = (s.name.empty() ? L"" : s.name + L"\n") + xl + L": " + value;
        Gdiplus::Font font(L"Segoe UI", 12.f, FontStyleRegular, UnitPixel);
        RectF box;
        g.MeasureString(text.c_str(), -1, &font, PointF(0, 0), &box);
        float x = m_hover->pos.X + 10, y = m_hover->pos.Y - box.Height - 10;
        if (x + box.Width + 12 > rc.Width()) x = m_hover->pos.X - box.Width - 20;
        if (y < 2) y = m_hover->pos.Y + 10;
        SolidBrush bg(Color(235, 32, 33, 36));
        SolidBrush fg(Color(255, 255, 255, 255));
        g.FillRectangle(&bg, x, y, box.Width + 12, box.Height + 8);
        g.DrawString(text.c_str(), -1, &font, PointF(x + 6, y + 4), &fg);
        Pen ring(Color(255, 32, 33, 36), 2);
        g.DrawEllipse(&ring, m_hover->pos.X - 5, m_hover->pos.Y - 5, 10.f, 10.f);
    }
}

void CChartCtrl::OnMouseMove(UINT nFlags, CPoint point)
{
    if (!m_tracking) {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        ::TrackMouseEvent(&tme);
        m_tracking = true;
    }
    auto hit = m_renderer.HitTest(static_cast<float>(point.x), static_cast<float>(point.y), 14.f);
    const bool changed = hit.has_value() != m_hover.has_value() ||
                         (hit && (hit->series != m_hover->series || hit->point != m_hover->point));
    if (changed) {
        m_hover = hit;
        Invalidate(FALSE);
    }
    CWnd::OnMouseMove(nFlags, point);
}

void CChartCtrl::OnMouseLeave()
{
    m_tracking = false;
    if (m_hover) {
        m_hover.reset();
        Invalidate(FALSE);
    }
}
