#pragma once
// CChartCtrl: cửa sổ biểu đồ dùng chung (GDI+, double buffer, tooltip điểm gần chuột).

#include <optional>
#include <string>
#include "Core/Sdk/IChartView.h"
#include "Core/UI/ChartRenderer.h"

class CChartCtrl : public CWnd, public one::IChartView {
public:
    CChartCtrl() = default;
    ~CChartCtrl() override;

    BOOL Create(CWnd* parent, UINT id);

    // IChartView
    CWnd* GetWnd() override { return this; }
    void  SetModel(const one::ChartModel& model) override;
    void  SetEmptyText(const std::wstring& text) override;

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    DECLARE_MESSAGE_MAP()

private:
    bool HasData() const;

    one::ChartRenderer            m_renderer;
    one::ChartModel               m_model;
    std::wstring                  m_empty = L"Chưa có dữ liệu.";
    std::optional<one::ChartHit>  m_hover;
    bool                          m_tracking = false;
};
