#pragma once
// Màn hình Tiết kiệm: hai trang "Sổ gửi" (danh sách, thêm / sửa / tất toán) và "Thống kê" (biểu đồ tự vẽ).

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Savings/SavingsRepository.h"

namespace savings {

// Trang thống kê vẽ tay, cuộn dọc được.
class CSavStatsPanel : public CWnd {
public:
    struct Data {
        std::vector<DepositRow> open;      // các sổ đang gửi
        Totals                  totals;
        double                  avgRate = 0;   // lãi suất bình quân gia quyền theo tiền gốc (%/năm)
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
    Data   m_data;
    CFont  m_small, m_body, m_bold, m_big;
    int    m_scroll = 0, m_height = 0;
};

class CSavingsView : public CWnd, public one::IModuleView {
public:
    explicit CSavingsView(SavingsRepository& repo);
    ~CSavingsView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Tiết kiệm"; }
    void         Reload() override { Refresh(); }
    void         OnActivated() override { Refresh(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_deps, L"so-gui");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnPageDeposits();
    afx_msg void OnPageStats();
    afx_msg void OnDepAdd();
    afx_msg void OnDepEdit();
    afx_msg void OnDepDelete();
    afx_msg void OnDepClose();
    afx_msg void OnImportOld();
    afx_msg void OnDepDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnDeferredRefresh(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void Refresh();
    void SetPage(int page);
    int64_t SelectedDeposit();

    SavingsRepository& m_repo;
    one::Subscription  m_sub;
    int                m_page = 0;   // 0 = sổ gửi, 1 = thống kê
    std::vector<DepositRow> m_depRows;

    CStatic        m_summary, m_summary2;
    CListCtrl      m_deps;
    CSavStatsPanel m_stats;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont      m_font, m_bold, m_title;
    one::ListCtrlTable m_exportTable;
    int        m_headerH = 0;
};

} // namespace savings
