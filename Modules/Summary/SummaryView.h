#pragma once
// Màn hình Tổng kết: chọn Ngày / Tuần / Tháng, lùi / tiến kỳ, xem báo cáo cuộn được, sao chép dạng văn bản.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Modules/Summary/SummaryService.h"

namespace summary {

// Khung vẽ tay có thanh cuộn dọc.
class CReportPanel : public CWnd {
public:
    BOOL Create(CWnd* parent, UINT id);
    void SetReport(Report r);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    DECLARE_MESSAGE_MAP()

private:
    int  Draw(CDC* dc, int width);   // dc == nullptr: chỉ đo; trả về tổng chiều cao
    int  SectionHeight(CDC& d, const Section& sec, int w);
    void DrawSection(CDC& d, Gdiplus::Graphics* g, const Section& sec, const CRect& card);
    void DrawKpi(CDC& d, Gdiplus::Graphics* g, const Kpi& k, const CRect& rc);
    void DrawDaily(CDC& d, Gdiplus::Graphics* g, const CRect& card);
    void UpdateScroll();

    Report m_report;
    CFont  m_small, m_body, m_bold, m_heading, m_big;
    int    m_total = 0;
    int    m_pos = 0;
};

class CSummaryView : public CWnd, public one::IModuleView {
public:
    explicit CSummaryView(SummaryService& svc);
    ~CSummaryView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Tổng kết"; }
    void         OnActivated() override { Refresh(); }
    void         Reload() override { Refresh(); }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnPeriod(UINT id);
    afx_msg void OnPrev();
    afx_msg void OnNext();
    afx_msg void OnToday();
    afx_msg void OnCopy();
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void Refresh();

    SummaryService& m_svc;
    Period          m_period = Period::Week;
    one::Date       m_anchor;
    Report          m_report;
    CReportPanel    m_panel;
    CStatic         m_label;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont           m_font, m_title, m_big;
    int             m_headerH = 0;
};

} // namespace summary
