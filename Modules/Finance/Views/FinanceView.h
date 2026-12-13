#pragma once
// Tab Tài chính: 5 trang — Tổng quan, Giao dịch, Ngân sách, Chi lớn dự kiến, Tích lũy.

#include <memory>
#include <map>
#include <optional>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/IChartView.h"
#include "Core/Sdk/ITableSource.h"
#include "Core/Sdk/Period.h"
#include "Modules/Finance/Service/FinanceService.h"

namespace finance {

// Trang Tổng quan: vẽ tay, cuộn dọc được.
class COverviewPanel : public CWnd {
public:
    struct BudgetRow {
        std::wstring name;
        int64_t      budget = 0, spent = 0, color = 0x1A73E8;
    };
    struct PlannedRow {
        std::wstring title, due, fund;
        int64_t      amount = 0, fundBalance = 0;
        bool         hasFund = false, overdue = false;
    };
    struct QuyRow {                 // một quỹ (khoản) do module Chia tiêu dùng chia
        std::wstring name;
        int64_t      allocated = 0, spent = 0;
        int          alertPct = 80;
        bool         saving = false;
    };
    struct Data {
        std::vector<QuyRow>     quy;
        int64_t                 pending = 0;     // "Chờ chia"
        int64_t                 mainWallet = 0;  // "Ví chính" = tổng còn lại của các quỹ Chi tiêu
        int64_t                 savingTotal = 0; // đã chuyển vào các quỹ Tiết kiệm (thuộc module Tiết kiệm)
        std::vector<Fund>       funds;
        int64_t                 netWorth = 0;
        int                     year = 0, month = 0;
        MonthSummary            summary;
        std::wstring            splitInfo;
        std::vector<BudgetRow>  budgets;
        std::vector<PlannedRow> planned;
        std::wstring            savingsName;
        int64_t                 savingsPlanned = 0, savingsActual = 0;
        bool                    hasSavings = false;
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
    int  Render(CDC& dc, int width, bool measure);
    void UpdateScroll();
    Data m_data;
    int  m_scroll = 0, m_height = 0;
};

class CFinanceView : public CWnd, public one::IModuleView {
public:
    explicit CFinanceView(FinanceService& svc);
    ~CFinanceView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Thu-Chi"; }
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    one::ITableSource* GetExportTable() override;

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnPage(UINT id);
    afx_msg void OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct);
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnFilterChange();
    afx_msg void OnListDblClk(UINT, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListItemChanged(UINT, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(UINT, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListKeyDown(UINT, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnStatsPeriod();
    afx_msg void OnDepositCmd(UINT id);
    afx_msg void OnStatsSelect(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    enum Page { PageOverview, PageTxn, PageBudget, PagePlanned, PageSavings, PageDeposits, PageStats, PageCount };

    CButton*  AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    CListCtrl& MakeList(CListCtrl& list, UINT id, std::initializer_list<std::pair<const wchar_t*, int>> cols);
    void SetPage(Page p);
    void Layout();
    void UpdateButtons();
    std::vector<UINT> PageButtons(Page p) const;

    void FillOverview();
    void FillTxn();
    void FillBudget();
    void FillPlanned();
    void FillSavings();
    void FillSavingsChart();
    void FillStats();
    void FillDeposits();
    void EditDeposit(bool create);
    void DeleteDeposit();
    void CloseDeposit();
    void FillStatsBudget(int row);

    struct StatRow {
        one::PeriodRange range;
        int64_t          income = 0, expense = 0;
        std::map<std::optional<int64_t>, int64_t> byBudget;   // khoản ngân sách -> đã chi
    };
    void FillFilters();

    CListCtrl* CurrentList();
    int64_t    SelectedId();
    void       SelectById(CListCtrl& list, int64_t id);

    // Hành động
    void NewTxn(TxnKind kind);
    void EditTxn();
    void DeleteTxn();
    void EditBudget(bool create);
    void DeleteBudget();
    void EditPlanned(bool create);
    void DeletePlanned();
    void PayPlanned();
    void OpenPlannedLink();
    void EditSavings(bool create);
    void DeleteSavings();
    void ShowHistory();
    afx_msg void OnClearAll();

    FinanceService&  m_svc;
    Page             m_page = PageOverview;
    COverviewPanel   m_overview;
    CListCtrl        m_txn, m_budget, m_planned, m_savings;
    CComboBox        m_fMonth, m_fFund, m_savingsPlan;
    CStatic          m_footer;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<int> m_monthValues;
    int              m_filterMonth = -1;   // -1: chưa đặt (mặc định tháng này)
    std::vector<SavingsPlan> m_savingsPlans;
    int              m_headerH = 0;
    bool             m_filling = false;
    std::unique_ptr<one::IChartView> m_savingsChart;
    std::unique_ptr<one::IChartView> m_statsChart;
    CComboBox        m_statsPeriod, m_statsMode;   // m_statsMode: 0 = chỉ chi tiêu (dễ nhìn), 1 = thu + chi + chênh lệch
    CListCtrl        m_statsList, m_statsBudget;
    CListCtrl        m_deposits;
    CStatic          m_depositInfo;
    CStatic          m_statsInfo;
    std::vector<StatRow> m_statRows;
    one::PeriodKind  m_statsKind = one::PeriodKind::Month;
    one::ListCtrlTable m_exportTable;
    one::Subscription m_sub;
    one::Subscription m_subLinked;
};

} // namespace finance
