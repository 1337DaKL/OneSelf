#pragma once
// Màn hình Công nợ: tổng hợp trên cùng, bộ lọc, danh sách khoản nợ, lịch sử trả của khoản đang chọn, tổng hợp theo người.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Debts/DebtRepository.h"

namespace debts {

class CDebtView : public CWnd, public one::IModuleView {
public:
    explicit CDebtView(DebtRepository& repo);
    ~CDebtView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Công nợ"; }
    void         Reload() override { Refresh(); }
    void         OnActivated() override { Refresh(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"cong-no");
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
    afx_msg void OnPay();
    afx_msg void OnPayAll();
    afx_msg void OnDelPayment();
    afx_msg void OnFilterChanged();
    afx_msg void OnSearchChanged();
    afx_msg void OnListChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnDeferredRefresh(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void Refresh();
    void FillPayments();
    void UpdatePayButtons();
    void PayDialog(bool all);
    int64_t SelectedId();
    Filter CurrentFilter();

    DebtRepository&   m_repo;
    one::Subscription m_sub;
    std::vector<DebtRow> m_rows;
    std::vector<Payment> m_pays;

    CComboBox  m_fDir, m_fStatus;
    CEdit      m_search;
    CStatic    m_l1, m_l2, m_summary, m_summary2, m_payTitle, m_personTitle;
    CListCtrl  m_list, m_payments, m_persons;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont      m_font, m_bold, m_title;
    one::ListCtrlTable m_exportTable;
    int        m_headerH = 0;
};

} // namespace debts
