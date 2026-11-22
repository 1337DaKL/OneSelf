#pragma once
// Màn hình gốc của module: danh sách kế hoạch (đang dùng + đã lưu trữ) và các danh mục.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Planner/Service/PlannerService.h"

namespace planner {

class CPlanListView : public CWnd, public one::IModuleView {
public:
    explicit CPlanListView(PlannerService& service);
    ~CPlanListView() override;

    BOOL CreateView(CWnd* parent);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Kế hoạch"; }
    void         Reload() override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"danh-sach-ke-hoach");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnOpen();
    afx_msg void OnNew();
    afx_msg void OnEdit();
    afx_msg void OnArchive();
    afx_msg void OnDelete();
    afx_msg void OnStatuses();
    afx_msg void OnPriorities();
    afx_msg void OnTags();
    afx_msg void OnKinds();
    afx_msg void OnHistory();
    afx_msg void OnListDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    struct Row {
        Plan   plan;
        double progress = 0;
        int    overdue = 0;
        int    items = 0;
    };
    CButton* AddButton(UINT id, const wchar_t* text);
    void Layout();
    void Fill();
    void UpdateButtons();
    const Row* Selected() const;
    void OpenPlan(const Plan& plan);

    PlannerService&                       m_svc;
    CListCtrl                             m_list;
    one::ListCtrlTable                    m_exportTable;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<Row>                      m_rows;
    int                                   m_headerH = 0;
    one::Subscription                     m_sub;
};

} // namespace planner
