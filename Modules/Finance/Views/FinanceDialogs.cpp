#include "pch.h"
#include "Modules/Finance/Views/FinanceDialogs.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Color.h"

namespace finance {

using one::FormatMoney;

// ===========================================================================
// Tiện ích
// ===========================================================================

void FillFundCombo(CComboBox& c, const std::vector<Fund>& funds, std::optional<int64_t> select, const wchar_t* noneText)
{
    c.ResetContent();
    int sel = -1;
    if (noneText) {
        const int i = c.AddString(noneText);
        c.SetItemData(i, 0);
        sel = 0;
    }
    for (const auto& f : funds) {
        if (f.archived && f.id != select.value_or(-1))
            continue;
        const int i = c.AddString((f.name + (f.kind == FundKind::Wallet ? L" (ví)" : L"")).c_str());
        c.SetItemData(i, static_cast<DWORD_PTR>(f.id));
        if (select && *select == f.id)
            sel = i;
    }
    if (sel < 0 && c.GetCount() > 0)
        sel = 0;
    c.SetCurSel(sel);
}

std::optional<int64_t> ComboId(const CComboBox& c)
{
    const int s = c.GetCurSel();
    if (s < 0)
        return std::nullopt;
    const auto v = static_cast<int64_t>(c.GetItemData(s));
    return v ? std::optional<int64_t>(v) : std::nullopt;
}

void SetDtp(CWnd* dtp, const Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    static_cast<CDateTimeCtrl*>(dtp)->SetFormat(L"dd/MM/yyyy");
    static_cast<CDateTimeCtrl*>(dtp)->SetTime(&st);
}

Date GetDtp(CWnd* dtp)
{
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(dtp)->GetTime(&st);
    return Date(st.wYear, st.wMonth, st.wDay);
}

bool ReadMoney(CWnd* dlg, UINT id, const wchar_t* label, bool required, std::optional<int64_t>& out)
{
    CString s;
    dlg->GetDlgItemTextW(id, s);
    s.Trim();
    out.reset();
    if (s.IsEmpty()) {
        if (!required)
            return true;
        AfxMessageBox((std::wstring(L"Vui lòng nhập ") + label + L".").c_str(), MB_ICONWARNING);
        dlg->GetDlgItem(id)->SetFocus();
        return false;
    }
    auto v = one::ParseMoney(s.GetString());
    if (!v || *v < 0) {
        AfxMessageBox((std::wstring(label) + L": số tiền không hợp lệ. Ví dụ: 6500000, 6.500.000, 6,5tr, 500k.").c_str(),
                      MB_ICONWARNING);
        dlg->GetDlgItem(id)->SetFocus();
        return false;
    }
    out = *v;
    return true;
}

bool TrySave(const wchar_t* action, const std::function<void()>& fn)
{
    try {
        fn();
        return true;
    } catch (const std::exception& e) {
        AfxMessageBox((std::wstring(L"Không thể ") + action + L".\n\n" + one::WhatW(e)).c_str(), MB_ICONWARNING);
    }
    return false;
}

namespace {
std::wstring Text(CWnd* dlg, UINT id)
{
    CString s;
    dlg->GetDlgItemTextW(id, s);
    s.Trim();
    return s.GetString();
}

void SetupList(CListCtrl& list, std::initializer_list<std::pair<const wchar_t*, int>> cols)
{
    list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
    CRect rc;
    list.GetClientRect(&rc);
    const int w = rc.Width() - ::GetSystemMetrics(SM_CXVSCROLL);
    int i = 0;
    for (const auto& c : cols)
        list.InsertColumn(i++, c.first, c.first[0] == L'S' && wcsstr(c.first, L"tiền") ? LVCFMT_RIGHT : LVCFMT_LEFT,
                          w * c.second / 100);
}

int Selected(const CListCtrl& list)
{
    return list.GetNextItem(-1, LVNI_SELECTED);
}
} // namespace

// ===========================================================================
// CTxnDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CTxnDlg, CDialogEx)
    ON_EN_CHANGE(IDC_FT_AMOUNT, &CTxnDlg::OnChange)
    ON_CBN_SELCHANGE(IDC_FT_FROM, &CTxnDlg::OnChange)
    ON_CBN_SELCHANGE(IDC_FT_TO, &CTxnDlg::OnChange)
END_MESSAGE_MAP()

CTxnDlg::CTxnDlg(FinanceService& svc, Transaction& txn, CWnd* parent, std::function<void(Transaction&)> save)
    : CDialogEx(IDD_FIN_TXN, parent), m_svc(svc), m_txn(txn), m_save(std::move(save))
{
}

BOOL CTxnDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_funds = m_svc.Funds(true);
    m_budgets = m_svc.Budgets();
    m_sources = m_svc.Sources();
    m_from.SubclassDlgItem(IDC_FT_FROM, this);
    m_to.SubclassDlgItem(IDC_FT_TO, this);
    m_budget.SubclassDlgItem(IDC_FT_BUDGET, this);
    m_source.SubclassDlgItem(IDC_FT_SOURCE, this);

    const std::wstring verb = m_txn.id ? L"Sửa " : L"Thêm ";
    SetWindowTextW((verb + (m_txn.kind == TxnKind::Income ? L"khoản thu"
                            : m_txn.kind == TxnKind::Expense ? L"khoản chi" : L"chuyển quỹ")).c_str());
    SetDtp(GetDlgItem(IDC_FT_DATE), m_txn.date.IsValid() ? m_txn.date : Date::Today());
    if (m_txn.amount > 0)
        SetDlgItemTextW(IDC_FT_AMOUNT, FormatMoney(m_txn.amount, false).c_str());
    SetDlgItemTextW(IDC_FT_DESC, m_txn.description.c_str());

    // Quỹ mặc định: ví chính cho thu/chi.
    std::optional<int64_t> wallet;
    for (const auto& f : m_funds)
        if (f.kind == FundKind::Wallet && !f.archived && !wallet)
            wallet = f.id;
    FillFundCombo(m_from, m_funds, m_txn.fromFund ? m_txn.fromFund : wallet);
    FillFundCombo(m_to, m_funds, m_txn.toFund ? m_txn.toFund : wallet);

    m_budget.AddString(L"(không)");
    m_budget.SetItemData(0, 0);
    m_budget.SetCurSel(0);
    for (const auto& b : m_budgets) {
        if (!b.active && m_txn.budgetItem != b.id)
            continue;
        const int i = m_budget.AddString(b.name.c_str());
        m_budget.SetItemData(i, static_cast<DWORD_PTR>(b.id));
        if (m_txn.budgetItem == b.id)
            m_budget.SetCurSel(i);
    }
    m_source.AddString(L"(không)");
    m_source.SetItemData(0, 0);
    m_source.SetCurSel(0);
    for (const auto& s : m_sources) {
        const int i = m_source.AddString(s.name.c_str());
        m_source.SetItemData(i, static_cast<DWORD_PTR>(s.id));
        if (m_txn.incomeSource == s.id)
            m_source.SetCurSel(i);
    }

    const bool income = m_txn.kind == TxnKind::Income;
    const bool expense = m_txn.kind == TxnKind::Expense;
    auto show = [&](UINT id, bool on) { GetDlgItem(id)->ShowWindow(on ? SW_SHOW : SW_HIDE); };
    show(IDC_FT_FROM, !income);
    show(IDC_FT_FROM_LABEL, !income);
    show(IDC_FT_TO, !expense);
    show(IDC_FT_TO_LABEL, !expense);
    show(IDC_FT_BUDGET, !income);
    show(IDC_FT_BUDGET_LABEL, !income);
    show(IDC_FT_SOURCE, income);
    show(IDC_FT_SOURCE_LABEL, income);
    OnChange();
    GetDlgItem(IDC_FT_AMOUNT)->SetFocus();
    return FALSE;
}

void CTxnDlg::OnChange()
{
    if (!m_from.GetSafeHwnd())
        return;
    const auto amount = one::ParseMoney(Text(this, IDC_FT_AMOUNT));
    SetDlgItemTextW(IDC_FT_AMOUNT_HINT, amount ? (L"= " + FormatMoney(*amount)).c_str() : L"");
    std::wstring info;
    auto line = [&](std::optional<int64_t> fundId, int64_t delta) {
        if (!fundId)
            return;
        for (const auto& f : m_funds) {
            if (f.id != *fundId)
                continue;
            // Khi sửa giao dịch cũ, số dư hiện tại đã gồm giao dịch đó -> hoàn lại trước.
            int64_t base = f.balance;
            if (m_txn.id) {
                if (m_txn.fromFund == f.id) base += m_txn.amount;
                if (m_txn.toFund == f.id) base -= m_txn.amount;
            }
            info += L"Số dư " + f.name + L": " + FormatMoney(base) + L" → " + FormatMoney(base + delta) +
                    (base + delta < 0 ? L"  (ÂM!)" : L"") + L"\r\n";
        }
    };
    const int64_t a = amount.value_or(0);
    if (m_txn.kind != TxnKind::Income)
        line(ComboId(m_from), -a);
    if (m_txn.kind != TxnKind::Expense)
        line(ComboId(m_to), a);
    SetDlgItemTextW(IDC_FT_BALANCE, info.c_str());
}

void CTxnDlg::OnOK()
{
    std::optional<int64_t> amount;
    if (!ReadMoney(this, IDC_FT_AMOUNT, L"số tiền", true, amount))
        return;
    if (*amount <= 0) {
        AfxMessageBox(L"Số tiền phải lớn hơn 0.", MB_ICONWARNING);
        return;
    }
    Transaction t = m_txn;
    t.amount = *amount;
    t.date = GetDtp(GetDlgItem(IDC_FT_DATE));
    t.description = Text(this, IDC_FT_DESC);
    t.fromFund = m_txn.kind != TxnKind::Income ? ComboId(m_from) : std::nullopt;
    t.toFund = m_txn.kind != TxnKind::Expense ? ComboId(m_to) : std::nullopt;
    t.budgetItem = m_txn.kind != TxnKind::Income ? ComboId(m_budget) : std::nullopt;
    t.incomeSource = m_txn.kind == TxnKind::Income ? ComboId(m_source) : std::nullopt;
    if (!TrySave(L"lưu giao dịch", [&] {
            if (m_save)
                m_save(t);
            else
                t.id = m_svc.SaveTransaction(t);
        }))
        return;
    m_txn = t;
    CDialogEx::OnOK();
}

// ===========================================================================
// CSplitDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CSplitDlg, CDialogEx)
    ON_CBN_SELCHANGE(IDC_FS_SOURCE, &CSplitDlg::OnChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_FS_DATE, &CSplitDlg::OnDateChange)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_FS_LIST, &CSplitDlg::OnLineSelect)
    ON_BN_CLICKED(IDC_FS_APPLY, &CSplitDlg::OnApplyLine)
    ON_BN_CLICKED(IDC_FS_ADDLINE, &CSplitDlg::OnAddLine)
    ON_BN_CLICKED(IDC_FS_DELLINE, &CSplitDlg::OnDelLine)
    ON_BN_CLICKED(IDC_FS_RESET, &CSplitDlg::OnReset)
    ON_BN_CLICKED(IDC_FS_LAST, &CSplitDlg::OnLast)
    ON_EN_KILLFOCUS(IDC_FS_INCOME, &CSplitDlg::OnIncomeChange)
END_MESSAGE_MAP()

CSplitDlg::CSplitDlg(FinanceService& svc, CWnd* parent) : CDialogEx(IDD_FIN_SPLIT, parent), m_svc(svc)
{
}

BOOL CSplitDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_source.SubclassDlgItem(IDC_FS_SOURCE, this);
    m_dest.SubclassDlgItem(IDC_FS_DEST, this);
    m_list.SubclassDlgItem(IDC_FS_LIST, this);
    SetupList(m_list, { { L"Khoản", 52 }, { L"Đi đâu", 22 }, { L"Số tiền", 26 } });
    for (const auto& s : m_svc.Sources())
        if (s.active)
            m_sources.push_back(s);
    for (size_t i = 0; i < m_sources.size(); ++i) {
        m_source.AddString(m_sources[i].name.c_str());
        m_source.SetItemData(static_cast<int>(i), static_cast<DWORD_PTR>(m_sources[i].id));
    }
    m_funds = m_svc.Funds();
    m_dest.AddString(L"Ở lại ví (chi tiêu)");
    m_dest.SetItemData(0, 0);
    for (size_t i = 0; i < m_funds.size(); ++i) {
        const int idx = m_dest.AddString((L"→ " + m_funds[i].name).c_str());
        m_dest.SetItemData(idx, static_cast<DWORD_PTR>(m_funds[i].id));
    }
    static_cast<CEdit*>(GetDlgItem(IDC_FS_LINENAME))->SetCueBanner(L"tên dòng");
    static_cast<CEdit*>(GetDlgItem(IDC_FS_AMOUNT))->SetCueBanner(L"số tiền");
    m_source.SetCurSel(m_sources.empty() ? -1 : 0);
    SetDtp(GetDlgItem(IDC_FS_DATE), Date::Today());
    Refresh();
    return TRUE;
}

std::optional<int64_t> CSplitDlg::DestFund() const
{
    const int sel = m_dest.GetCurSel();
    const int64_t id = sel >= 0 ? static_cast<int64_t>(m_dest.GetItemData(sel)) : 0;
    if (!id || (m_plan && id == m_plan->walletFundId))
        return std::nullopt;
    return id;
}

void CSplitDlg::SelectDest(std::optional<int64_t> fund)
{
    m_dest.SetCurSel(0);
    if (fund)
        for (int i = 0; i < m_dest.GetCount(); ++i)
            if (static_cast<int64_t>(m_dest.GetItemData(i)) == *fund)
                m_dest.SetCurSel(i);
}

void CSplitDlg::Refresh()
{
    m_list.DeleteAllItems();
    m_plan.reset();
    const int sel = m_source.GetCurSel();
    if (sel < 0) {
        SetDlgItemTextW(IDC_FS_SUMMARY, L"Chưa có nguồn thu nào. Thêm ở \"Nguồn thu & lương...\".");
        GetDlgItem(IDOK)->EnableWindow(FALSE);
        return;
    }
    try {
        m_plan = m_svc.PrepareSplit(static_cast<int64_t>(m_source.GetItemData(sel)), GetDtp(GetDlgItem(IDC_FS_DATE)));
    } catch (const std::exception& e) {
        SetDlgItemTextW(IDC_FS_SUMMARY, one::WhatW(e).c_str());
        GetDlgItem(IDOK)->EnableWindow(FALSE);
        return;
    }
    m_filling = true;
    SetDlgItemTextW(IDC_FS_INCOME, m_plan->income ? FormatMoney(m_plan->income, false).c_str() : L"");
    m_filling = false;
    FillLines(0);
}

void CSplitDlg::FillLines(int select)
{
    if (!m_plan)
        return;
    m_filling = true;
    m_list.DeleteAllItems();
    const std::wstring wallet = m_svc.FundName(m_plan->walletFundId);
    for (int i = 0; i < static_cast<int>(m_plan->lines.size()); ++i) {
        const SplitLine& l = m_plan->lines[static_cast<size_t>(i)];
        m_list.InsertItem(i, l.text.c_str());
        m_list.SetItemText(i, 1, l.toFund ? m_svc.FundName(*l.toFund).c_str() : (L"ở lại " + wallet).c_str());
        m_list.SetItemText(i, 2, FormatMoney(l.amount).c_str());
    }
    if (select >= 0 && select < m_list.GetItemCount())
        m_list.SetItemState(select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    m_filling = false;
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (sel >= 0) {
        const SplitLine& l = m_plan->lines[static_cast<size_t>(sel)];
        SetDlgItemTextW(IDC_FS_LINENAME, l.text.c_str());
        SetDlgItemTextW(IDC_FS_AMOUNT, FormatMoney(l.amount, false).c_str());
        SelectDest(l.toFund);
    }
    Recalc();
}

void CSplitDlg::Recalc()
{
    if (!m_plan)
        return;
    SplitPlan& p = *m_plan;
    p.transferred = p.spending = 0;
    for (const auto& l : p.lines)
        (l.toFund ? p.transferred : p.spending) += l.amount;
    p.unallocated = p.income - p.transferred - p.spending;
    std::wstring s = L"Kỳ " + p.period.substr(5, 2) + L"/" + p.period.substr(0, 4) + L": thu " + FormatMoney(p.income) +
                     L"\r\n• Chuyển vào quỹ: " + FormatMoney(p.transferred) + L"\r\n• Ở lại ví để chi tiêu: " +
                     FormatMoney(p.spending) + L"\r\n• Chưa phân bổ (cũng ở lại ví): " + FormatMoney(p.unallocated);
    if (p.unallocated < 0)
        s += L"\r\n⚠ Tổng các dòng vượt thu nhập " + FormatMoney(-p.unallocated) + L".";
    for (const auto& w : p.warnings)
        if (w.find(L"vượt thu nhập") == std::wstring::npos)
            s += L"\r\n⚠ " + w;
    SetDlgItemTextW(IDC_FS_SUMMARY, s.c_str());
    GetDlgItem(IDOK)->EnableWindow(!p.alreadyDone && p.income > 0);
}

void CSplitDlg::OnChange() { Refresh(); }

void CSplitDlg::OnDateChange(NMHDR*, LRESULT* pResult)
{
    Refresh();
    *pResult = 0;
}

void CSplitDlg::OnIncomeChange()
{
    if (m_filling || !m_plan)
        return;
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FS_INCOME, L"thu nhập kỳ này", true, v))
        return;
    m_plan->income = *v;
    Recalc();
}

void CSplitDlg::OnLineSelect(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_filling || !m_plan || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED))
        return;
    const SplitLine& l = m_plan->lines[static_cast<size_t>(nm->iItem)];
    SetDlgItemTextW(IDC_FS_LINENAME, l.text.c_str());
    SetDlgItemTextW(IDC_FS_AMOUNT, FormatMoney(l.amount, false).c_str());
    SelectDest(l.toFund);
}

void CSplitDlg::OnApplyLine()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (!m_plan || sel < 0)
        return;
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FS_AMOUNT, L"số tiền của dòng", true, v))
        return;
    SplitLine& l = m_plan->lines[static_cast<size_t>(sel)];
    l.amount = *v;
    l.toFund = DestFund();
    const std::wstring name = Text(this, IDC_FS_LINENAME);
    if (!name.empty())
        l.text = name;
    FillLines(sel);
}

void CSplitDlg::OnAddLine()
{
    if (!m_plan)
        return;
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FS_AMOUNT, L"số tiền của dòng mới", true, v))
        return;
    SplitLine l;
    l.text = Text(this, IDC_FS_LINENAME);
    if (l.text.empty())
        l.text = L"Khoản thêm tháng này";
    l.amount = *v;
    l.toFund = DestFund();
    m_plan->lines.push_back(l);
    FillLines(static_cast<int>(m_plan->lines.size()) - 1);
}

void CSplitDlg::OnDelLine()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (!m_plan || sel < 0)
        return;
    m_plan->lines.erase(m_plan->lines.begin() + sel);
    FillLines((std::min)(sel, static_cast<int>(m_plan->lines.size()) - 1));
}

void CSplitDlg::OnReset()
{
    Refresh();
}

void CSplitDlg::OnLast()
{
    if (!m_plan)
        return;
    const one::Json j = m_svc.Core().Settings().GetJson("split.last." + std::to_string(m_plan->sourceId));
    if (!j.is_object() || !j.contains("lines") || !j["lines"].is_array()) {
        AfxMessageBox(L"Chưa có lần chia lương nào trước đây cho nguồn thu này.", MB_ICONINFORMATION);
        return;
    }
    m_plan->lines.clear();
    for (const auto& x : j["lines"]) {
        SplitLine l;
        l.text = one::FromUtf8(x.value("text", std::string()));
        l.amount = x.value("amount", int64_t{ 0 });
        l.budgetItemId = x.value("budget", int64_t{ 0 });
        if (x.contains("fund") && x["fund"].is_number_integer() && m_svc.Repo().GetFund(x["fund"].get<int64_t>()))
            l.toFund = x["fund"].get<int64_t>();
        m_plan->lines.push_back(l);
    }
    if (j.contains("income") && j["income"].is_number_integer() && m_plan->income <= 0)
        m_plan->income = j["income"].get<int64_t>();
    m_filling = true;
    SetDlgItemTextW(IDC_FS_INCOME, FormatMoney(m_plan->income, false).c_str());
    m_filling = false;
    FillLines(0);
}

void CSplitDlg::OnOK()
{
    if (!m_plan)
        return;
    OnIncomeChange();
    if (m_plan->income <= 0)
        return;
    if (m_plan->unallocated < 0 &&
        AfxMessageBox(L"Tổng các dòng đang vượt thu nhập. Ví sẽ bị âm nếu chi hết. Vẫn chia?", MB_YESNO | MB_ICONWARNING) != IDYES)
        return;
    if (!TrySave(L"chia lương", [&] { m_svc.ExecuteSplit(*m_plan); }))
        return;
    // Nhớ cách chia lần này cho nút "Như tháng trước".
    one::Json lines = one::Json::array();
    for (const auto& l : m_plan->lines) {
        one::Json x{ { "text", one::ToUtf8(l.text) }, { "amount", l.amount }, { "budget", l.budgetItemId } };
        if (l.toFund)
            x["fund"] = *l.toFund;
        lines.push_back(std::move(x));
    }
    try {
        m_svc.Core().Settings().SetJson("split.last." + std::to_string(m_plan->sourceId),
                                        one::Json{ { "period", one::ToUtf8(m_plan->period) }, { "income", m_plan->income },
                                                   { "lines", std::move(lines) } });
    } catch (...) {
    }
    CDialogEx::OnOK();
}

// ===========================================================================
// CDepositDlg — sổ tiết kiệm
// ===========================================================================

BEGIN_MESSAGE_MAP(CDepositDlg, CDialogEx)
    ON_EN_CHANGE(IDC_FD_PRINCIPAL, &CDepositDlg::OnAnyChange)
    ON_EN_CHANGE(IDC_FD_RATE, &CDepositDlg::OnAnyChange)
    ON_CBN_EDITCHANGE(IDC_FD_MONTHS, &CDepositDlg::OnAnyChange)
    ON_CBN_SELCHANGE(IDC_FD_MONTHS, &CDepositDlg::OnAnyChange)
    ON_CBN_SELCHANGE(IDC_FD_MODE, &CDepositDlg::OnAnyChange)
    ON_BN_CLICKED(IDC_FD_TERM, &CDepositDlg::OnAnyChange)
    ON_BN_CLICKED(IDC_FD_FLEX, &CDepositDlg::OnAnyChange)
    ON_BN_CLICKED(IDC_FD_ROLLOVER, &CDepositDlg::OnAnyChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_FD_START, &CDepositDlg::OnDateChange)
END_MESSAGE_MAP()

CDepositDlg::CDepositDlg(FinanceService& svc, Deposit& d, CWnd* parent)
    : CDialogEx(IDD_FIN_DEPOSIT, parent), m_svc(svc), m_d(d)
{
}

BOOL CDepositDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_d.id ? L"Sửa sổ tiết kiệm" : L"Thêm sổ tiết kiệm");
    SetDlgItemTextW(IDC_FD_NAME, m_d.name.c_str());
    SetDlgItemTextW(IDC_FD_PLACE, m_d.place.c_str());
    static_cast<CEdit*>(GetDlgItem(IDC_FD_PLACE))->SetCueBanner(L"VD: Vietcombank, app MoMo, tiền mặt ở nhà...");
    CheckRadioButton(IDC_FD_TERM, IDC_FD_FLEX, m_d.kind == DepositKind::Flexible ? IDC_FD_FLEX : IDC_FD_TERM);
    if (m_d.principal)
        SetDlgItemTextW(IDC_FD_PRINCIPAL, FormatMoney(m_d.principal, false).c_str());
    wchar_t rate[32];
    swprintf_s(rate, L"%g", m_d.rate);
    SetDlgItemTextW(IDC_FD_RATE, m_d.id || m_d.rate ? rate : L"");
    auto* months = static_cast<CComboBox*>(GetDlgItem(IDC_FD_MONTHS));
    for (const wchar_t* m : { L"1", L"3", L"6", L"9", L"12", L"18", L"24", L"36" })
        months->AddString(m);
    SetDlgItemTextW(IDC_FD_MONTHS, std::to_wstring(m_d.termMonths > 0 ? m_d.termMonths : 6).c_str());
    SetDtp(GetDlgItem(IDC_FD_START), m_d.startDate.IsValid() ? m_d.startDate : Date::Today());
    auto* mode = static_cast<CComboBox*>(GetDlgItem(IDC_FD_MODE));
    mode->AddString(InterestModeText(InterestMode::AtMaturity).c_str());
    mode->AddString(InterestModeText(InterestMode::Monthly).c_str());
    mode->SetCurSel(m_d.mode == InterestMode::Monthly ? 1 : 0);
    CheckDlgButton(IDC_FD_ROLLOVER, m_d.rollover ? BST_CHECKED : BST_UNCHECKED);
    auto* fund = static_cast<CComboBox*>(GetDlgItem(IDC_FD_FUND));
    fund->AddString(L"(không gắn quỹ)");
    fund->SetCurSel(0);
    m_funds = m_svc.Funds();
    for (size_t i = 0; i < m_funds.size(); ++i) {
        fund->AddString(m_funds[i].name.c_str());
        if (m_d.fundId && *m_d.fundId == m_funds[i].id)
            fund->SetCurSel(static_cast<int>(i) + 1);
    }
    SetDlgItemTextW(IDC_FD_NOTE, m_d.note.c_str());
    m_ready = true;
    OnAnyChange();
    return TRUE;
}

bool CDepositDlg::Collect(Deposit& d, bool quiet)
{
    d = m_d;
    d.name = Text(this, IDC_FD_NAME);
    d.place = Text(this, IDC_FD_PLACE);
    d.note = Text(this, IDC_FD_NOTE);
    d.kind = IsDlgButtonChecked(IDC_FD_FLEX) == BST_CHECKED ? DepositKind::Flexible : DepositKind::Term;
    const auto money = one::ParseMoney(Text(this, IDC_FD_PRINCIPAL));
    d.principal = money ? *money : 0;
    std::wstring r = Text(this, IDC_FD_RATE);
    std::replace(r.begin(), r.end(), L',', L'.');
    d.rate = r.empty() ? 0 : _wtof(r.c_str());
    d.termMonths = d.kind == DepositKind::Term ? _wtoi(Text(this, IDC_FD_MONTHS).c_str()) : 0;
    d.startDate = GetDtp(GetDlgItem(IDC_FD_START));
    d.mode = static_cast<CComboBox*>(GetDlgItem(IDC_FD_MODE))->GetCurSel() == 1 ? InterestMode::Monthly : InterestMode::AtMaturity;
    d.rollover = IsDlgButtonChecked(IDC_FD_ROLLOVER) == BST_CHECKED;
    const int f = static_cast<CComboBox*>(GetDlgItem(IDC_FD_FUND))->GetCurSel();
    d.fundId = f > 0 ? std::optional<int64_t>(m_funds[static_cast<size_t>(f - 1)].id) : std::nullopt;
    if (!quiet && !money) {
        AfxMessageBox(L"Tiền gốc không hợp lệ. Ví dụ: 50000000, 50tr.", MB_ICONWARNING);
        return false;
    }
    return true;
}

void CDepositDlg::OnAnyChange()
{
    if (!m_ready)
        return;
    const bool term = IsDlgButtonChecked(IDC_FD_TERM) == BST_CHECKED;
    for (UINT id : { IDC_FD_MONTHS, IDC_FD_MODE, IDC_FD_ROLLOVER })
        GetDlgItem(id)->EnableWindow(term);
    Deposit d;
    Collect(d, true);
    std::wstring t;
    if (d.principal <= 0) {
        t = L"Nhập tiền gốc và lãi suất để xem lãi dự kiến.";
    } else if (d.kind == DepositKind::Flexible) {
        t = L"Lãi ước tính mỗi năm: " + FormatMoney(InterestFor(d.principal, d.rate, 365)) + L" (≈ " +
            FormatMoney(InterestFor(d.principal, d.rate, 30)) + L"/tháng).";
    } else if (d.termMonths > 0) {
        const Date mat = d.startDate.AddMonths(d.termMonths);
        const int64_t days = mat.ToSerial() - d.startDate.ToSerial();
        const int64_t interest = InterestFor(d.principal, d.rate, days);
        t = L"Đáo hạn: " + mat.ToDisplay() + L" (" + std::to_wstring(days) + L" ngày)\r\nLãi dự kiến cả kỳ: " +
            FormatMoney(interest) + L" → nhận về " + FormatMoney(d.principal + interest);
        if (d.mode == InterestMode::Monthly)
            t += L"\r\nLĩnh hằng tháng ≈ " + FormatMoney(interest / (std::max)(1, d.termMonths)) + L"/tháng";
        t += L"\r\n(Ước tính theo số ngày thực tế/365; lãi thực tế theo ngân hàng.)";
    }
    SetDlgItemTextW(IDC_FD_PREVIEW, t.c_str());
}

void CDepositDlg::OnDateChange(NMHDR*, LRESULT* pResult)
{
    OnAnyChange();
    *pResult = 0;
}

void CDepositDlg::OnOK()
{
    Deposit d;
    if (!Collect(d, false))
        return;
    if (!TrySave(L"lưu sổ tiết kiệm", [&] { d.id = m_svc.Deposits().Save(d); }))
        return;
    m_d = d;
    CDialogEx::OnOK();
}

CDepositCloseDlg::CDepositCloseDlg(FinanceService& svc, const Deposit& d, CWnd* parent)
    : CDialogEx(IDD_FIN_DEPOSIT_CLOSE, parent), m_svc(svc), m_d(d)
{
}

BOOL CDepositCloseDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    const Date today = Date::Today();
    const DepositCycle c = CurrentCycle(m_d, today);
    Date when = today;
    if (m_d.kind == DepositKind::Term && c.maturity.IsValid() && c.maturity.ToSerial() < today.ToSerial())
        when = c.maturity;
    SetDtp(GetDlgItem(IDC_FD_CLOSE_DATE), when);
    SetDlgItemTextW(IDC_FD_CLOSE_INTEREST, FormatMoney(AccruedInterest(m_d, when), false).c_str());
    const std::wstring info = m_d.name + L" — gốc " + FormatMoney(c.principal) +
                              (m_d.kind == DepositKind::Term ? L", đáo hạn " + c.maturity.ToDisplay() : std::wstring()) +
                              L".\r\nNhập số lãi thực nhận (đã điền sẵn số ước tính).";
    SetDlgItemTextW(IDC_FD_CLOSE_INFO, info.c_str());
    CheckDlgButton(IDC_FD_CLOSE_RECORD, m_d.fundId ? BST_CHECKED : BST_UNCHECKED);
    GetDlgItem(IDC_FD_CLOSE_RECORD)->EnableWindow(m_d.fundId.has_value());
    return TRUE;
}

void CDepositCloseDlg::OnOK()
{
    std::optional<int64_t> interest;
    if (!ReadMoney(this, IDC_FD_CLOSE_INTEREST, L"lãi thực nhận", true, interest))
        return;
    const Date date = GetDtp(GetDlgItem(IDC_FD_CLOSE_DATE));
    const bool record = IsDlgButtonChecked(IDC_FD_CLOSE_RECORD) == BST_CHECKED && m_d.fundId && *interest > 0;
    if (!TrySave(L"tất toán sổ", [&] {
            one::Transaction tx(m_svc.Core().Db());
            m_svc.Deposits().Close(m_d.id, date, *interest);
            if (record) {
                Transaction t;
                t.date = date;
                t.kind = TxnKind::Income;
                t.amount = *interest;
                t.toFund = m_d.fundId;
                t.description = L"Lãi tiết kiệm: " + m_d.name;
                m_svc.SaveTransaction(t);
            }
            tx.Commit();
        }))
        return;
    CDialogEx::OnOK();
}

// ===========================================================================
// CBudgetDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CBudgetDlg, CDialogEx)
    ON_BN_CLICKED(IDC_FB_AMT_ADD, &CBudgetDlg::OnAmountAdd)
    ON_BN_CLICKED(IDC_FB_AMT_DEL, &CBudgetDlg::OnAmountDel)
    ON_BN_CLICKED(IDC_FB_AL_ADD, &CBudgetDlg::OnAllocAdd)
    ON_BN_CLICKED(IDC_FB_AL_DEL, &CBudgetDlg::OnAllocDel)
    ON_CBN_SELCHANGE(IDC_FB_AL_MODE, &CBudgetDlg::OnModeChange)
END_MESSAGE_MAP()

CBudgetDlg::CBudgetDlg(FinanceService& svc, BudgetItem& item, CWnd* parent)
    : CDialogEx(IDD_FIN_BUDGET, parent), m_svc(svc), m_item(item), m_work(item)
{
}

void CBudgetDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_FB_COLOR, m_color);
}

BOOL CBudgetDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_work.id ? L"Sửa khoản ngân sách" : L"Thêm khoản ngân sách");
    m_funds = m_svc.Funds(false);
    SetDlgItemTextW(IDC_FB_NAME, m_work.name.c_str());
    m_color.EnableOtherButton(L"Màu khác...");
    m_color.SetColor(one::RgbIntToColorRef(m_work.color));
    CheckDlgButton(IDC_FB_ACTIVE, m_work.active ? BST_CHECKED : BST_UNCHECKED);
    SetDtp(GetDlgItem(IDC_FB_FROM), Date::Today().FirstOfMonth());
    if (int64_t now = m_work.AmountAt(Date::Today()))
        SetDlgItemTextW(IDC_FB_AMOUNT, FormatMoney(now, false).c_str());

    m_amounts.SubclassDlgItem(IDC_FB_AMOUNTS, this);
    SetupList(m_amounts, { { L"Áp dụng từ", 45 }, { L"Số tiền/tháng", 55 } });
    m_allocs.SubclassDlgItem(IDC_FB_ALLOCS, this);
    SetupList(m_allocs, { { L"Quỹ", 40 }, { L"Cách chia", 32 }, { L"Giá trị", 28 } });
    m_alFund.SubclassDlgItem(IDC_FB_AL_FUND, this);
    m_alMode.SubclassDlgItem(IDC_FB_AL_MODE, this);
    FillFundCombo(m_alFund, m_funds, std::nullopt);
    m_alMode.AddString(L"Phần còn lại");
    m_alMode.AddString(L"Cố định (đồng)");
    m_alMode.AddString(L"Phần trăm (%)");
    m_alMode.SetCurSel(0);
    OnModeChange();
    FillAmounts();
    FillAllocs();
    GetDlgItem(IDC_FB_NAME)->SetFocus();
    return FALSE;
}

void CBudgetDlg::FillAmounts()
{
    std::sort(m_work.amounts.begin(), m_work.amounts.end(), [](const auto& a, const auto& b) { return a.from < b.from; });
    m_amounts.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_work.amounts.size()); ++i) {
        m_amounts.InsertItem(i, m_work.amounts[static_cast<size_t>(i)].from.ToDisplay().c_str());
        m_amounts.SetItemText(i, 1, FormatMoney(m_work.amounts[static_cast<size_t>(i)].amount).c_str());
    }
}

void CBudgetDlg::FillAllocs()
{
    static const wchar_t* modes[] = { L"Cố định", L"Phần trăm", L"Phần còn lại" };
    m_allocs.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_work.allocations.size()); ++i) {
        const auto& a = m_work.allocations[static_cast<size_t>(i)];
        m_allocs.InsertItem(i, m_svc.FundName(a.fundId).c_str());
        m_allocs.SetItemText(i, 1, modes[static_cast<int>(a.mode)]);
        m_allocs.SetItemText(i, 2, a.mode == AllocMode::Fixed ? FormatMoney(a.value).c_str()
                                   : a.mode == AllocMode::Percent ? (std::to_wstring(a.value) + L"%").c_str() : L"");
    }
}

void CBudgetDlg::OnModeChange()
{
    GetDlgItem(IDC_FB_AL_VALUE)->EnableWindow(m_alMode.GetCurSel() != 0);
}

void CBudgetDlg::OnAmountAdd()
{
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FB_AMOUNT, L"số tiền mỗi tháng", true, v))
        return;
    const Date from = GetDtp(GetDlgItem(IDC_FB_FROM));
    bool replaced = false;
    for (auto& a : m_work.amounts)
        if (a.from == from) {
            a.amount = *v;
            replaced = true;
        }
    if (!replaced)
        m_work.amounts.push_back({ from, *v });
    FillAmounts();
}

void CBudgetDlg::OnAmountDel()
{
    const int s = Selected(m_amounts);
    if (s >= 0) {
        m_work.amounts.erase(m_work.amounts.begin() + s);
        FillAmounts();
    }
}

void CBudgetDlg::OnAllocAdd()
{
    auto fund = ComboId(m_alFund);
    if (!fund)
        return;
    Allocation a;
    a.fundId = *fund;
    const int mode = m_alMode.GetCurSel();
    a.mode = mode == 1 ? AllocMode::Fixed : mode == 2 ? AllocMode::Percent : AllocMode::Remainder;
    if (a.mode == AllocMode::Fixed) {
        std::optional<int64_t> v;
        if (!ReadMoney(this, IDC_FB_AL_VALUE, L"số tiền cố định", true, v))
            return;
        a.value = *v;
    } else if (a.mode == AllocMode::Percent) {
        BOOL ok = FALSE;
        const UINT p = GetDlgItemInt(IDC_FB_AL_VALUE, &ok, FALSE);
        if (!ok || p > 100) {
            AfxMessageBox(L"Phần trăm phải từ 0 đến 100.", MB_ICONWARNING);
            return;
        }
        a.value = p;
    } else {
        for (const auto& x : m_work.allocations)
            if (x.mode == AllocMode::Remainder) {
                AfxMessageBox(L"Đã có một dòng \"Phần còn lại\".", MB_ICONINFORMATION);
                return;
            }
    }
    m_work.allocations.push_back(a);
    FillAllocs();
}

void CBudgetDlg::OnAllocDel()
{
    const int s = Selected(m_allocs);
    if (s >= 0) {
        m_work.allocations.erase(m_work.allocations.begin() + s);
        FillAllocs();
    }
}

void CBudgetDlg::OnOK()
{
    BudgetItem b = m_work;
    b.name = Text(this, IDC_FB_NAME);
    if (b.name.empty()) {
        AfxMessageBox(L"Vui lòng nhập tên khoản.", MB_ICONWARNING);
        return;
    }
    b.color = one::ColorRefToRgbInt(m_color.GetColor());
    b.active = IsDlgButtonChecked(IDC_FB_ACTIVE) == BST_CHECKED;
    // Nhập số tiền nhưng quên bấm "Thêm" -> tự thêm khi chưa có mức nào.
    if (b.amounts.empty() && !Text(this, IDC_FB_AMOUNT).empty()) {
        std::optional<int64_t> v;
        if (!ReadMoney(this, IDC_FB_AMOUNT, L"số tiền mỗi tháng", true, v))
            return;
        b.amounts.push_back({ GetDtp(GetDlgItem(IDC_FB_FROM)), *v });
    }
    if (!TrySave(L"lưu khoản ngân sách", [&] { b.id = m_svc.SaveBudget(b); }))
        return;
    m_item = b;
    CDialogEx::OnOK();
}

// ===========================================================================
// CPlannedDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CPlannedDlg, CDialogEx)
    ON_BN_CLICKED(IDC_FP_PICK, &CPlannedDlg::OnPick)
    ON_EN_KILLFOCUS(IDC_FP_LINK, &CPlannedDlg::OnLinkChange)
    ON_BN_CLICKED(IDC_FP_HAS_DUE, &CPlannedDlg::OnDueToggle)
    ON_BN_CLICKED(IDC_FP_DUE_MONTH, &CPlannedDlg::OnDueToggle)
END_MESSAGE_MAP()

CPlannedDlg::CPlannedDlg(FinanceService& svc, PlannedExpense& item, CWnd* parent)
    : CDialogEx(IDD_FIN_PLANNED, parent), m_svc(svc), m_item(item)
{
}

BOOL CPlannedDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_item.id ? L"Sửa khoản chi lớn dự kiến" : L"Thêm khoản chi lớn dự kiến");
    m_funds = m_svc.Funds(false);
    m_fund.SubclassDlgItem(IDC_FP_FUND, this);
    m_status.SubclassDlgItem(IDC_FP_STATUS, this);
    SetDlgItemTextW(IDC_FP_TITLE, m_item.title.c_str());
    if (m_item.estimated)
        SetDlgItemTextW(IDC_FP_EST, FormatMoney(*m_item.estimated, false).c_str());
    if (m_item.maxAmount)
        SetDlgItemTextW(IDC_FP_MAX, FormatMoney(*m_item.maxAmount, false).c_str());
    CheckDlgButton(IDC_FP_HAS_DUE, m_item.due ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_FP_DUE_MONTH, m_item.dueMonth ? BST_CHECKED : BST_UNCHECKED);
    SetDtp(GetDlgItem(IDC_FP_DUE), m_item.due.value_or(Date::Today()));
    FillFundCombo(m_fund, m_funds, m_item.fundId, L"(chưa chọn)");
    for (auto s : { PlannedStatus::Planned, PlannedStatus::Done, PlannedStatus::Cancelled })
        m_status.AddString(PlannedStatusLabel(s).c_str());
    m_status.SetCurSel(static_cast<int>(m_item.status));
    SetDlgItemTextW(IDC_FP_LINK, m_item.link.c_str());
    CString note(m_item.note.c_str());
    note.Replace(L"\n", L"\r\n");
    SetDlgItemTextW(IDC_FP_NOTE, note);
    OnDueToggle();
    OnLinkChange();
    GetDlgItem(IDC_FP_TITLE)->SetFocus();
    return FALSE;
}

void CPlannedDlg::OnDueToggle()
{
    const bool on = IsDlgButtonChecked(IDC_FP_HAS_DUE) == BST_CHECKED;
    GetDlgItem(IDC_FP_DUE)->EnableWindow(on);
    GetDlgItem(IDC_FP_DUE_MONTH)->EnableWindow(on);
    static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_FP_DUE))
        ->SetFormat(IsDlgButtonChecked(IDC_FP_DUE_MONTH) == BST_CHECKED ? L"MM/yyyy" : L"dd/MM/yyyy");
}

void CPlannedDlg::OnLinkChange()
{
    const std::wstring ref = Text(this, IDC_FP_LINK);
    std::wstring info;
    if (!ref.empty()) {
        try {
            auto d = m_svc.Core().Entities().Describe(ref);
            info = d ? L"→ " + d->title + (d->statusText.empty() ? L"" : L" [" + d->statusText + L"]") +
                           (d->subtitle.empty() ? L"" : L" · " + d->subtitle)
                     : L"(không tìm thấy hoặc module chưa bật)";
        } catch (...) {
            info = L"(lỗi khi tra liên kết)";
        }
    }
    SetDlgItemTextW(IDC_FP_LINK_INFO, info.c_str());
}

void CPlannedDlg::OnPick()
{
    try {
        if (auto ref = m_svc.Core().Entities().Pick(this, L"planner", L"item")) {
            SetDlgItemTextW(IDC_FP_LINK, ref->c_str());
            OnLinkChange();
        }
    } catch (const std::exception& e) {
        AfxMessageBox(one::WhatW(e).c_str(), MB_ICONWARNING);
    }
}

void CPlannedDlg::OnOK()
{
    PlannedExpense p = m_item;
    p.title = Text(this, IDC_FP_TITLE);
    if (p.title.empty()) {
        AfxMessageBox(L"Vui lòng nhập tên khoản chi.", MB_ICONWARNING);
        return;
    }
    if (!ReadMoney(this, IDC_FP_EST, L"số tiền dự kiến", false, p.estimated) ||
        !ReadMoney(this, IDC_FP_MAX, L"mức tối đa", false, p.maxAmount))
        return;
    if (IsDlgButtonChecked(IDC_FP_HAS_DUE) == BST_CHECKED) {
        p.dueMonth = IsDlgButtonChecked(IDC_FP_DUE_MONTH) == BST_CHECKED;
        p.due = GetDtp(GetDlgItem(IDC_FP_DUE));
    } else {
        p.due.reset();
        p.dueMonth = false;
    }
    p.fundId = ComboId(m_fund);
    p.status = static_cast<PlannedStatus>((std::max)(0, m_status.GetCurSel()));
    p.link = Text(this, IDC_FP_LINK);
    CString note;
    GetDlgItemTextW(IDC_FP_NOTE, note);
    note.Replace(L"\r\n", L"\n");
    note.Trim();
    p.note = note.GetString();
    if (!TrySave(L"lưu khoản chi dự kiến", [&] { p.id = m_svc.SavePlanned(p); }))
        return;
    m_item = p;
    CDialogEx::OnOK();
}

// ===========================================================================
// CSourceDlg / CSourcesDlg
// ===========================================================================

namespace {
const std::pair<const wchar_t*, const wchar_t*> kSourceKinds[] = {
    { L"salary", L"Lương" }, { L"bonus", L"Thưởng" }, { L"freelance", L"Làm thêm" }, { L"other", L"Khác" } };

std::wstring SourceKindLabel(const std::wstring& code)
{
    for (const auto& k : kSourceKinds)
        if (code == k.first)
            return k.second;
    return code;
}
} // namespace

BEGIN_MESSAGE_MAP(CSourceDlg, CDialogEx)
    ON_BN_CLICKED(IDC_FI_R_ADD, &CSourceDlg::OnRateAdd)
    ON_BN_CLICKED(IDC_FI_R_DEL, &CSourceDlg::OnRateDel)
END_MESSAGE_MAP()

CSourceDlg::CSourceDlg(FinanceService& svc, IncomeSource& src, CWnd* parent)
    : CDialogEx(IDD_FIN_SOURCE, parent), m_svc(svc), m_src(src), m_work(src)
{
}

BOOL CSourceDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_work.id ? L"Sửa nguồn thu" : L"Thêm nguồn thu");
    m_funds = m_svc.Funds(false);
    m_kind.SubclassDlgItem(IDC_FI_KIND, this);
    m_fund.SubclassDlgItem(IDC_FI_FUND, this);
    m_rates.SubclassDlgItem(IDC_FI_RATES, this);
    SetupList(m_rates, { { L"Áp dụng từ", 32 }, { L"Số tiền", 33 }, { L"Ghi chú", 35 } });
    SetDlgItemTextW(IDC_FI_NAME, m_work.name.c_str());
    for (size_t i = 0; i < std::size(kSourceKinds); ++i) {
        m_kind.AddString(kSourceKinds[i].second);
        if (m_work.kind == kSourceKinds[i].first)
            m_kind.SetCurSel(static_cast<int>(i));
    }
    if (m_kind.GetCurSel() < 0)
        m_kind.SetCurSel(0);
    std::optional<int64_t> wallet = m_work.fundId ? std::optional<int64_t>(m_work.fundId) : std::nullopt;
    if (!wallet)
        for (const auto& f : m_funds)
            if (f.kind == FundKind::Wallet && !wallet)
                wallet = f.id;
    FillFundCombo(m_fund, m_funds, wallet);
    CheckDlgButton(IDC_FI_ACTIVE, m_work.active ? BST_CHECKED : BST_UNCHECKED);
    SetDtp(GetDlgItem(IDC_FI_R_FROM), Date::Today().FirstOfMonth());
    FillRates();
    GetDlgItem(IDC_FI_NAME)->SetFocus();
    return FALSE;
}

void CSourceDlg::FillRates()
{
    std::sort(m_work.rates.begin(), m_work.rates.end(), [](const auto& a, const auto& b) { return a.from < b.from; });
    m_rates.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_work.rates.size()); ++i) {
        const auto& r = m_work.rates[static_cast<size_t>(i)];
        m_rates.InsertItem(i, r.from.ToDisplay().c_str());
        m_rates.SetItemText(i, 1, FormatMoney(r.amount).c_str());
        m_rates.SetItemText(i, 2, r.note.c_str());
    }
}

void CSourceDlg::OnRateAdd()
{
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FI_R_AMOUNT, L"số tiền", true, v))
        return;
    const Date from = GetDtp(GetDlgItem(IDC_FI_R_FROM));
    const std::wstring note = Text(this, IDC_FI_R_NOTE);
    bool replaced = false;
    for (auto& r : m_work.rates)
        if (r.from == from) {
            r.amount = *v;
            r.note = note;
            replaced = true;
        }
    if (!replaced)
        m_work.rates.push_back({ from, *v, note });
    FillRates();
    SetDlgItemTextW(IDC_FI_R_AMOUNT, L"");
    SetDlgItemTextW(IDC_FI_R_NOTE, L"");
}

void CSourceDlg::OnRateDel()
{
    const int s = Selected(m_rates);
    if (s >= 0) {
        m_work.rates.erase(m_work.rates.begin() + s);
        FillRates();
    }
}

void CSourceDlg::OnOK()
{
    IncomeSource s = m_work;
    s.name = Text(this, IDC_FI_NAME);
    if (s.name.empty()) {
        AfxMessageBox(L"Vui lòng nhập tên nguồn thu.", MB_ICONWARNING);
        return;
    }
    s.kind = kSourceKinds[(std::max)(0, m_kind.GetCurSel())].first;
    s.fundId = ComboId(m_fund).value_or(0);
    s.active = IsDlgButtonChecked(IDC_FI_ACTIVE) == BST_CHECKED;
    if (s.rates.empty() && !Text(this, IDC_FI_R_AMOUNT).empty()) {
        std::optional<int64_t> v;
        if (!ReadMoney(this, IDC_FI_R_AMOUNT, L"số tiền", true, v))
            return;
        s.rates.push_back({ GetDtp(GetDlgItem(IDC_FI_R_FROM)), *v, Text(this, IDC_FI_R_NOTE) });
    }
    if (!TrySave(L"lưu nguồn thu", [&] { s.id = m_svc.SaveSource(s); }))
        return;
    m_src = s;
    CDialogEx::OnOK();
}

BEGIN_MESSAGE_MAP(CSourcesDlg, CDialogEx)
    ON_BN_CLICKED(IDC_FI_ADD, &CSourcesDlg::OnAdd)
    ON_BN_CLICKED(IDC_FI_EDIT, &CSourcesDlg::OnEdit)
    ON_BN_CLICKED(IDC_FI_DEL, &CSourcesDlg::OnDel)
    ON_NOTIFY(NM_DBLCLK, IDC_FI_LIST, &CSourcesDlg::OnDblClk)
END_MESSAGE_MAP()

CSourcesDlg::CSourcesDlg(FinanceService& svc, CWnd* parent) : CDialogEx(IDD_FIN_SOURCES, parent), m_svc(svc)
{
}

BOOL CSourcesDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_list.SubclassDlgItem(IDC_FI_LIST, this);
    SetupList(m_list, { { L"Nguồn thu", 32 }, { L"Loại", 18 }, { L"Nhận vào", 22 }, { L"Mức hiện hành", 28 } });
    Fill();
    return TRUE;
}

void CSourcesDlg::Fill()
{
    const int keep = Selected(m_list);
    m_sources = m_svc.Sources();
    m_list.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_sources.size()); ++i) {
        const auto& s = m_sources[static_cast<size_t>(i)];
        m_list.InsertItem(i, (s.name + (s.active ? L"" : L" (ngừng)")).c_str());
        m_list.SetItemText(i, 1, SourceKindLabel(s.kind).c_str());
        m_list.SetItemText(i, 2, m_svc.FundName(s.fundId).c_str());
        auto r = s.RateAt(Date::Today());
        m_list.SetItemText(i, 3, r ? FormatMoney(*r).c_str() : L"—");
    }
    if (keep >= 0 && keep < m_list.GetItemCount())
        m_list.SetItemState(keep, LVIS_SELECTED, LVIS_SELECTED);
}

void CSourcesDlg::OnAdd()
{
    IncomeSource s;
    CSourceDlg dlg(m_svc, s, this);
    if (dlg.DoModal() == IDOK)
        Fill();
}

void CSourcesDlg::OnEdit()
{
    const int i = Selected(m_list);
    if (i < 0)
        return;
    IncomeSource s = m_sources[static_cast<size_t>(i)];
    CSourceDlg dlg(m_svc, s, this);
    if (dlg.DoModal() == IDOK)
        Fill();
}

void CSourcesDlg::OnDel()
{
    const int i = Selected(m_list);
    if (i < 0)
        return;
    const auto& s = m_sources[static_cast<size_t>(i)];
    if (AfxMessageBox((L"Xóa nguồn thu \"" + s.name + L"\"?").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    bool deleted = true;
    TrySave(L"xóa nguồn thu", [&] { deleted = m_svc.DeleteSource(s.id); });
    if (!deleted)
        AfxMessageBox(L"Nguồn thu đã có giao dịch nên không xóa được. Hãy sửa và bỏ chọn \"Đang dùng\".", MB_ICONINFORMATION);
    Fill();
}

void CSourcesDlg::OnDblClk(NMHDR*, LRESULT* pResult)
{
    OnEdit();
    *pResult = 0;
}

// ===========================================================================
// CSavingsDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CSavingsDlg, CDialogEx)
    ON_CBN_SELCHANGE(IDC_FV_SCOPE, &CSavingsDlg::OnScopeChange)
    ON_BN_CLICKED(IDC_FV_P_ADD, &CSavingsDlg::OnPointAdd)
    ON_BN_CLICKED(IDC_FV_P_DEL, &CSavingsDlg::OnPointDel)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_FV_POINTS, &CSavingsDlg::OnPointSelect)
END_MESSAGE_MAP()

CSavingsDlg::CSavingsDlg(FinanceService& svc, SavingsPlan& plan, CWnd* parent)
    : CDialogEx(IDD_FIN_SAVINGS, parent), m_svc(svc), m_plan(plan), m_work(plan)
{
}

void CSavingsDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_FV_COLOR, m_color);
}

BOOL CSavingsDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_work.id ? L"Sửa đường kế hoạch tích lũy" : L"Thêm đường kế hoạch tích lũy");
    m_funds = m_svc.Funds(false);
    m_scope.SubclassDlgItem(IDC_FV_SCOPE, this);
    m_fund.SubclassDlgItem(IDC_FV_FUND, this);
    m_points.SubclassDlgItem(IDC_FV_POINTS, this);
    SetupList(m_points, { { L"Ngày", 45 }, { L"Số dư mong muốn", 55 } });
    SetDlgItemTextW(IDC_FV_NAME, m_work.name.c_str());
    m_color.EnableOtherButton(L"Màu khác...");
    m_color.SetColor(one::RgbIntToColorRef(m_work.color));
    m_scope.AddString(L"Mọi quỹ tiết kiệm");
    m_scope.AddString(L"Mọi quỹ (gồm ví)");
    m_scope.AddString(L"Một quỹ:");
    m_scope.SetCurSel(m_work.scope == L"all" ? 1 : m_work.scope == L"fund" ? 2 : 0);
    FillFundCombo(m_fund, m_funds, m_work.fundId);
    SetDtp(GetDlgItem(IDC_FV_P_DATE), Date::Today().LastOfMonth());
    OnScopeChange();
    FillPoints();
    GetDlgItem(IDC_FV_NAME)->SetFocus();
    return FALSE;
}

void CSavingsDlg::OnScopeChange()
{
    GetDlgItem(IDC_FV_FUND)->EnableWindow(m_scope.GetCurSel() == 2);
}

void CSavingsDlg::FillPoints()
{
    std::sort(m_work.points.begin(), m_work.points.end(), [](const auto& a, const auto& b) { return a.date < b.date; });
    m_points.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_work.points.size()); ++i) {
        m_points.InsertItem(i, m_work.points[static_cast<size_t>(i)].date.ToDisplay().c_str());
        m_points.SetItemText(i, 1, FormatMoney(m_work.points[static_cast<size_t>(i)].amount).c_str());
    }
}

void CSavingsDlg::OnPointSelect(NMHDR*, LRESULT* pResult)
{
    const int s = Selected(m_points);
    if (s >= 0) {
        SetDtp(GetDlgItem(IDC_FV_P_DATE), m_work.points[static_cast<size_t>(s)].date);
        SetDlgItemTextW(IDC_FV_P_AMOUNT, FormatMoney(m_work.points[static_cast<size_t>(s)].amount, false).c_str());
    }
    *pResult = 0;
}

void CSavingsDlg::OnPointAdd()
{
    std::optional<int64_t> v;
    if (!ReadMoney(this, IDC_FV_P_AMOUNT, L"số dư mong muốn", true, v))
        return;
    const Date d = GetDtp(GetDlgItem(IDC_FV_P_DATE));
    bool replaced = false;
    for (auto& p : m_work.points)
        if (p.date == d) {
            p.amount = *v;
            replaced = true;
        }
    if (!replaced)
        m_work.points.push_back({ d, *v });
    FillPoints();
}

void CSavingsDlg::OnPointDel()
{
    const int s = Selected(m_points);
    if (s >= 0) {
        m_work.points.erase(m_work.points.begin() + s);
        FillPoints();
    }
}

void CSavingsDlg::OnOK()
{
    SavingsPlan p = m_work;
    p.name = Text(this, IDC_FV_NAME);
    if (p.name.empty()) {
        AfxMessageBox(L"Vui lòng nhập tên.", MB_ICONWARNING);
        return;
    }
    p.color = one::ColorRefToRgbInt(m_color.GetColor());
    const int scope = m_scope.GetCurSel();
    p.scope = scope == 1 ? L"all" : scope == 2 ? L"fund" : L"all_saving";
    p.fundId = scope == 2 ? ComboId(m_fund) : std::nullopt;
    if (!TrySave(L"lưu đường tích lũy", [&] { p.id = m_svc.SaveSavingsPlan(p); }))
        return;
    m_plan = p;
    CDialogEx::OnOK();
}

} // namespace finance
