#pragma once
// Tab Checklist: danh sách việc của một ngày (tích để đánh dấu xong), chuyển ngày, biểu đồ % hoàn thành 30 ngày.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/IChartView.h"
#include "Core/Sdk/ITableSource.h"
#include "Core/Sdk/Period.h"
#include "Modules/Checklist/Service/ChecklistService.h"

namespace checklist {

class CChecklistView : public CWnd, public one::IModuleView {
public:
    explicit CChecklistView(ChecklistService& svc);
    ~CChecklistView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Checklist"; }
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"checklist-" + m_date.ToIsoW());
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnDateChange(NMHDR*, LRESULT* pResult);
    afx_msg void OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListDblClk(NMHDR*, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnPeriodChange();
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text);
    void     Layout();
    void     FillList();
    void     FillChart();
    void     FillItemStats();
    void     UpdateButtons();
    void     SetDate(const Date& d);
    const DayEntry* Selected() const;
    void     Edit(bool create);
    void     Delete();
    void     Toggle(int row);

    ChecklistService&                     m_svc;
    Date                                  m_date;
    bool                                  m_followToday = true;   // đang xem "hôm nay" -> sang ngày mới tự chuyển
    std::vector<DayEntry>                 m_entries;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CDateTimeCtrl                         m_dateCtrl;
    CListCtrl                             m_list;
    std::unique_ptr<one::IChartView>      m_chart;
    CComboBox                             m_period;
    CListCtrl                             m_itemStats;
    one::PeriodKind                       m_kind = one::PeriodKind::Day;
    std::vector<std::wstring>             m_summary;   // Hôm nay / Tuần này / Tháng này / Năm nay
    CRect                                 m_summaryRect;
    one::ListCtrlTable                    m_exportTable;
    int                                   m_headerH = 0, m_toolbarH = 0, m_summaryH = 0;
    int                                   m_done = 0, m_total = 0, m_streak = 0;
    bool                                  m_filling = false;
    one::Subscription                     m_sub, m_subDay;
};

} // namespace checklist
