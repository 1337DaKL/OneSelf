#pragma once
// Hộp thoại của module Tài chính. Mỗi hộp thoại tự lưu qua FinanceService khi bấm "Lưu";
// lỗi thì báo và giữ hộp thoại mở để sửa.

#include <optional>
#include <vector>
#include "Modules/Finance/FinanceRes.h"
#include "Modules/Finance/Model/FinanceTypes.h"
#include "Modules/Finance/Service/FinanceService.h"

namespace finance {

// ---- Tiện ích dùng chung cho view và hộp thoại
void FillFundCombo(CComboBox& c, const std::vector<Fund>& funds, std::optional<int64_t> select,
                   const wchar_t* noneText = nullptr);
std::optional<int64_t> ComboId(const CComboBox& c);   // item data; 0 -> nullopt
void SetDtp(CWnd* dtp, const Date& d);
Date GetDtp(CWnd* dtp);
// Đọc ô số tiền; false nếu sai định dạng (đã báo lỗi và đặt focus).
bool ReadMoney(CWnd* dlg, UINT id, const wchar_t* label, bool required, std::optional<int64_t>& out);
// Chạy fn; lỗi -> hộp thông báo, trả false.
bool TrySave(const wchar_t* action, const std::function<void()>& fn);

class CTxnDlg : public CDialogEx {
public:
    CTxnDlg(FinanceService& svc, Transaction& txn, CWnd* parent, std::function<void(Transaction&)> save = {});
    enum { IDD = IDD_FIN_TXN };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnChange();
    DECLARE_MESSAGE_MAP()
private:
    FinanceService&                   m_svc;
    Transaction&                      m_txn;
    std::function<void(Transaction&)> m_save;
    std::vector<Fund>                 m_funds;
    std::vector<BudgetItem>           m_budgets;
    std::vector<IncomeSource>         m_sources;
    CComboBox                         m_from, m_to, m_budget, m_source;
};

class CSplitDlg : public CDialogEx {
public:
    CSplitDlg(FinanceService& svc, CWnd* parent);
    enum { IDD = IDD_FIN_SPLIT };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnChange();
    afx_msg void OnDateChange(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLineSelect(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnApplyLine();
    afx_msg void OnAddLine();
    afx_msg void OnDelLine();
    afx_msg void OnReset();
    afx_msg void OnLast();
    afx_msg void OnIncomeChange();
    DECLARE_MESSAGE_MAP()
private:
    void Refresh();          // lập lại kế hoạch theo ngân sách
    void Recalc();           // tính lại tổng sau khi sửa
    void FillLines(int select);
    std::optional<int64_t> DestFund() const;   // nullopt = ở lại ví
    void SelectDest(std::optional<int64_t> fund);
    FinanceService&           m_svc;
    std::vector<IncomeSource> m_sources;
    std::vector<Fund>         m_funds;
    CComboBox                 m_source, m_dest;
    CListCtrl                 m_list;
    std::optional<SplitPlan>  m_plan;
    bool                      m_filling = false;
};

class CDepositDlg : public CDialogEx {
public:
    CDepositDlg(FinanceService& svc, Deposit& d, CWnd* parent);
    enum { IDD = IDD_FIN_DEPOSIT };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnAnyChange();
    afx_msg void OnDateChange(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()
private:
    bool Collect(Deposit& out, bool quiet);
    FinanceService&   m_svc;
    Deposit&          m_d;
    std::vector<Fund> m_funds;
    bool              m_ready = false;
};

class CDepositCloseDlg : public CDialogEx {
public:
    CDepositCloseDlg(FinanceService& svc, const Deposit& d, CWnd* parent);
    enum { IDD = IDD_FIN_DEPOSIT_CLOSE };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
private:
    FinanceService& m_svc;
    const Deposit&  m_d;
};

class CBudgetDlg : public CDialogEx {
public:
    CBudgetDlg(FinanceService& svc, BudgetItem& item, CWnd* parent);
    enum { IDD = IDD_FIN_BUDGET };
protected:
    BOOL OnInitDialog() override;
    void DoDataExchange(CDataExchange* pDX) override;
    void OnOK() override;
    afx_msg void OnAmountAdd();
    afx_msg void OnAmountDel();
    afx_msg void OnAllocAdd();
    afx_msg void OnAllocDel();
    afx_msg void OnModeChange();
    DECLARE_MESSAGE_MAP()
private:
    void FillAmounts();
    void FillAllocs();
    FinanceService&   m_svc;
    BudgetItem&       m_item;
    BudgetItem        m_work;
    std::vector<Fund> m_funds;
    CMFCColorButton   m_color;
    CListCtrl         m_amounts, m_allocs;
    CComboBox         m_alFund, m_alMode;
};

class CPlannedDlg : public CDialogEx {
public:
    CPlannedDlg(FinanceService& svc, PlannedExpense& item, CWnd* parent);
    enum { IDD = IDD_FIN_PLANNED };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnPick();
    afx_msg void OnLinkChange();
    afx_msg void OnDueToggle();
    DECLARE_MESSAGE_MAP()
private:
    FinanceService&   m_svc;
    PlannedExpense&   m_item;
    std::vector<Fund> m_funds;
    CComboBox         m_fund, m_status;
};

class CSourceDlg : public CDialogEx {
public:
    CSourceDlg(FinanceService& svc, IncomeSource& src, CWnd* parent);
    enum { IDD = IDD_FIN_SOURCE };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnRateAdd();
    afx_msg void OnRateDel();
    DECLARE_MESSAGE_MAP()
private:
    void FillRates();
    FinanceService&   m_svc;
    IncomeSource&     m_src;
    IncomeSource      m_work;
    std::vector<Fund> m_funds;
    CComboBox         m_kind, m_fund;
    CListCtrl         m_rates;
};

class CSourcesDlg : public CDialogEx {
public:
    CSourcesDlg(FinanceService& svc, CWnd* parent);
    enum { IDD = IDD_FIN_SOURCES };
protected:
    BOOL OnInitDialog() override;
    afx_msg void OnAdd();
    afx_msg void OnEdit();
    afx_msg void OnDel();
    afx_msg void OnDblClk(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()
private:
    void Fill();
    FinanceService&           m_svc;
    std::vector<IncomeSource> m_sources;
    CListCtrl                 m_list;
};

class CSavingsDlg : public CDialogEx {
public:
    CSavingsDlg(FinanceService& svc, SavingsPlan& plan, CWnd* parent);
    enum { IDD = IDD_FIN_SAVINGS };
protected:
    BOOL OnInitDialog() override;
    void DoDataExchange(CDataExchange* pDX) override;
    void OnOK() override;
    afx_msg void OnScopeChange();
    afx_msg void OnPointAdd();
    afx_msg void OnPointDel();
    afx_msg void OnPointSelect(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()
private:
    void FillPoints();
    FinanceService&   m_svc;
    SavingsPlan&      m_plan;
    SavingsPlan       m_work;
    std::vector<Fund> m_funds;
    CMFCColorButton   m_color;
    CComboBox         m_scope, m_fund;
    CListCtrl         m_points;
};

} // namespace finance
