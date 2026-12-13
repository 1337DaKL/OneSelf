#pragma once
// Màn hình Ngân sách: chọn tháng, tổng quan, bảng hạn mức (thanh tiến độ, dự kiến cuối tháng), chi tiêu chưa có hạn mức.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Budget/BudgetRepository.h"

namespace budget {

// Trang thống kê vẽ tay, cuộn dọc được: từng quỹ (được chia / đã chi), 6 tháng gần đây, các chỉ số nhanh.
class CBudgetStatsPanel : public CWnd {
public:
    struct Row {
        std::wstring name;
        int64_t      allocated = 0, spent = 0;
        int          alertPct = 80;
        bool         saving = false;
    };
    struct Data {
        one::Date              month;
        std::vector<Row>       rows;
        std::vector<MonthStat> history;
        int                    daysLeft = 0;
        bool                   current = false;
        int64_t                spent = 0, allocated = 0;
    };
    BOOL Create(CWnd* parent, UINT id);
    void SetData(Data d);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    DECLARE_MESSAGE_MAP()

private:
    int  Draw(CDC& dc, int width, bool measure);
    void UpdateScroll();
    Data  m_data;
    CFont m_small, m_body, m_bold, m_big;
    int   m_scroll = 0, m_height = 0;
};

class CBudgetView : public CWnd, public one::IModuleView {
public:
    explicit CBudgetView(BudgetRepository& repo);
    ~CBudgetView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Chia tiêu dùng"; }
    void         Reload() override { Refresh(); }
    void         OnActivated() override { Refresh(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"ngan-sach");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnAdd();
    afx_msg void OnEdit();
    afx_msg void OnDelete();
    afx_msg void OnPrev();
    afx_msg void OnNext();
    afx_msg void OnThisMonth();
    afx_msg void OnSplit();
    afx_msg void OnReset();
    afx_msg void OnItems();
    afx_msg void OnPageTable();
    afx_msg void OnPageStats();
    afx_msg void OnListDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnDeferredRefresh(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void Refresh();
    void SetPage(int page);
    int64_t SelectedId();

    BudgetRepository& m_repo;
    one::Subscription m_sub, m_subFin;
    one::Date         m_month;
    Overview          m_ov;

    CStatic    m_monthLabel, m_summary, m_summary2, m_summary3, m_uncappedTitle;
    CListCtrl  m_list, m_uncapped;
    CBudgetStatsPanel m_stats;
    int        m_page = 0;   // 0 = bảng, 1 = thống kê
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont      m_font, m_bold, m_title;
    one::ListCtrlTable m_exportTable;
    int        m_headerH = 0;
};

} // namespace budget
