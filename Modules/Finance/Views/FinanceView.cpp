#include "pch.h"
#include "Modules/Finance/Views/FinanceView.h"
#include "Modules/Finance/Views/FinanceDialogs.h"
#include "Modules/Finance/FinanceRes.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace finance {

using one::FormatMoney;
using one::FormatMoneyShort;

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kRed = RGB(217, 48, 37);
const COLORREF kGreen = RGB(24, 128, 56);
const COLORREF kBlue = RGB(26, 115, 232);
const COLORREF kTrack = RGB(232, 234, 237);
const COLORREF kCard = RGB(248, 249, 250);
const int kPad = 8;

CFont& MakeFont(CFont& f, int weight, int scalePct)
{
    if (!f.GetSafeHandle()) {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = weight;
        lf.lfHeight = lf.lfHeight * scalePct / 100;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}
CFont& Font() { static CFont f; return MakeFont(f, FW_NORMAL, 100); }
CFont& Bold() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 100); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }
CFont& Head() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 120); }

std::wstring MonthLabel(int y, int m)
{
    wchar_t b[32];
    swprintf_s(b, L"%02d/%04d", m, y);
    return b;
}

// Tài chính chỉ còn ghi thu / chi: các trang dưới đây bị ẩn (dữ liệu vẫn giữ nguyên trong DB, sẽ thuộc module Tiết kiệm sau này).
bool PageHiddenIndex(int i)
{
    return i == 2 || i == 3 || i == 4 || i == 5;   // PageBudget (khoản chi tiêu nay thuộc Chia tiêu dùng), PagePlanned, PageSavings, PageDeposits
}

const wchar_t* kPageNames[] = { L"Tổng quan", L"Giao dịch", L"Các khoản ngân sách", L"Chi lớn dự kiến", L"Tích lũy", L"Sổ tiết kiệm", L"Thống kê" };

} // namespace

// ===========================================================================
// COverviewPanel
// ===========================================================================

BEGIN_MESSAGE_MAP(COverviewPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

BOOL COverviewPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::Create(cls, L"", WS_CHILD | WS_VSCROLL, CRect(), parent, id);
}

void COverviewPanel::SetData(Data d)
{
    m_data = std::move(d);
    UpdateScroll();
    Invalidate();
}

int COverviewPanel::Render(CDC& dc, int width, bool measure)
{
    const int left = 12;
    int y = 8 - m_scroll;
    dc.SetBkMode(TRANSPARENT);
    auto text = [&](CFont& f, COLORREF c, const std::wstring& s, int x, int yy, int w = 4000, UINT fmt = DT_LEFT) {
        CFont* old = dc.SelectObject(&f);
        CRect r(x, yy, x + w, yy + 400);
        dc.DrawTextW(s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        if (fmt & DT_RIGHT)
            r = CRect(x, yy, x + w, yy + r.Height());
        if (!measure) {
            dc.SetTextColor(c);
            dc.DrawTextW(s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
        dc.SelectObject(old);
        return r.Height();
    };
    auto bar = [&](int x, int yy, int w, double ratio, COLORREF c) {
        if (measure)
            return;
        dc.FillSolidRect(x, yy, w, 6, kTrack);
        dc.FillSolidRect(x, yy, static_cast<int>(w * (std::max)(0.0, (std::min)(1.0, ratio))), 6, c);
    };
    const int lineH = text(Font(), kText, L"Ág", 0, -1000);

    // ---- Tiền đang có: "Chờ chia" + "Ví chính" (tổng các quỹ) + từng quỹ do Chia tiêu dùng chia
    y += text(Head(), kText, L"Tiền đang có  ·  tổng " + FormatMoney(m_data.netWorth), left, y) + 8;
    struct Card {
        std::wstring name, value, sub;
        COLORREF     accent, valueColor, barColor;
        double       ratio;
    };
    const COLORREF kOrange = RGB(240, 150, 0);
    std::vector<Card> cards;
    cards.push_back({ L"Chờ chia", FormatMoney(m_data.pending), L"mọi khoản thu vào đây trước", RGB(128, 134, 139), m_data.pending < 0 ? kRed : kText, kTrack, -1 });
    cards.push_back({ L"Ví chính", FormatMoney(m_data.mainWallet), L"tổng các quỹ chi tiêu bên dưới", RGB(26, 115, 232), m_data.mainWallet < 0 ? kRed : kText, kTrack, -1 });
    cards.push_back({ L"Tiết kiệm", FormatMoney(m_data.savingTotal), L"nằm trong module Tiết kiệm", RGB(15, 118, 110), kText, kTrack, -1 });
    for (const auto& q : m_data.quy) {
        const int64_t left_ = q.allocated - q.spent;
        const double ratio = q.allocated > 0 ? static_cast<double>(q.spent) / static_cast<double>(q.allocated) : 0;
        COLORREF bar_ = kGreen;
        if (ratio >= 1.0)
            bar_ = kRed;
        else if (ratio * 100.0 >= q.alertPct)
            bar_ = kOrange;
        cards.push_back({ q.name, FormatMoney(left_), L"chi " + FormatMoneyShort(q.spent) + L" / được chia " + FormatMoneyShort(q.allocated), bar_, left_ < 0 ? kRed : kText, bar_, ratio });
    }
    const int cardW = 210, cardH = lineH * 4 + 18, gap = 10;
    const int perRow = (std::max)(1, (width - 2 * left + gap) / (cardW + gap));
    int col = 0;
    for (const auto& c : cards) {
        const int x = left + col * (cardW + gap);
        if (!measure) {
            dc.FillSolidRect(x, y, cardW, cardH, kCard);
            dc.FillSolidRect(x, y, 4, cardH, c.accent);
        }
        text(Bold(), kMuted, c.name, x + 12, y + 6, cardW - 18);
        text(Big(), c.valueColor, c.value, x + 12, y + 6 + lineH + 2, cardW - 18);
        if (c.ratio >= 0)
            bar(x + 12, y + cardH - lineH - 14, cardW - 24, c.ratio, c.barColor);
        text(Font(), kMuted, c.sub, x + 12, y + cardH - lineH - 6, cardW - 24);
        if (++col == perRow) {
            col = 0;
            y += cardH + gap;
        }
    }
    if (col)
        y += cardH + gap;
    if (m_data.quy.empty())
        y += text(Font(), kMuted, L"Chưa chia tiền vào quỹ nào. Vào module Chia tiêu dùng, bấm \"Thêm khoản quỹ...\" rồi chia.", left, y) + 8;
    y += 10;

    // ---- Tháng này
    y += text(Head(), kText, L"Tháng " + MonthLabel(m_data.year, m_data.month), left, y) + 6;
    y += text(Font(), kText, L"Thu " + FormatMoney(m_data.summary.income) + L"   ·   Chi " + FormatMoney(m_data.summary.expense), left, y) + 10;
    return y + m_scroll + 16;
}

void COverviewPanel::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    m_height = Render(dc, rc.Width(), true);
    m_scroll = (std::max)(0, (std::min)(m_scroll, m_height - rc.Height()));
    SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, (std::max)(0, m_height), static_cast<UINT>(rc.Height()),
                   m_scroll };
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void COverviewPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    Render(dc, rc.Width(), false);
}

void COverviewPanel::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate();
}

void COverviewPanel::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    int pos = m_scroll;
    switch (nSBCode) {
    case SB_LINEUP: pos -= 30; break;
    case SB_LINEDOWN: pos += 30; break;
    case SB_PAGEUP: pos -= rc.Height(); break;
    case SB_PAGEDOWN: pos += rc.Height(); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = static_cast<int>(nPos); break;
    default: break;
    }
    pos = (std::max)(0, (std::min)(pos, m_height - rc.Height()));
    if (pos != m_scroll) {
        m_scroll = pos;
        SetScrollPos(SB_VERT, pos);
        Invalidate();
    }
}

BOOL COverviewPanel::OnMouseWheel(UINT, short zDelta, CPoint)
{
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    return TRUE;
}

// ===========================================================================
// CFinanceView
// ===========================================================================

BEGIN_MESSAGE_MAP(CFinanceView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_DRAWITEM()
    ON_CONTROL_RANGE(BN_CLICKED, IDC_FV_PAGE_FIRST, IDC_FV_PAGE_FIRST + 6, &CFinanceView::OnPage)
    ON_COMMAND_RANGE(ID_FIN_DEPOSIT_ADD, ID_FIN_DEPOSIT_CLOSE, &CFinanceView::OnDepositCmd)
    ON_CBN_SELCHANGE(IDC_FV_STATS_PERIOD, &CFinanceView::OnStatsPeriod)
    ON_CBN_SELCHANGE(IDC_FV_STATS_MODE, &CFinanceView::OnStatsPeriod)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_FV_STATS_LIST, &CFinanceView::OnStatsSelect)
    ON_COMMAND_RANGE(ID_FIN_INCOME, ID_FIN_HISTORY, &CFinanceView::OnCommandRange)
    ON_COMMAND(ID_FIN_CLEAR, &CFinanceView::OnClearAll)
    ON_CBN_SELCHANGE(IDC_FV_F_MONTH, &CFinanceView::OnFilterChange)
    ON_CBN_SELCHANGE(IDC_FV_F_FUND, &CFinanceView::OnFilterChange)
    ON_CBN_SELCHANGE(IDC_FV_SAVINGS_PLAN, &CFinanceView::OnFilterChange)
    ON_NOTIFY_RANGE(NM_DBLCLK, IDC_FV_TXN_LIST, IDC_FV_DEPOSIT_LIST, &CFinanceView::OnListDblClk)
    ON_NOTIFY_RANGE(LVN_ITEMCHANGED, IDC_FV_TXN_LIST, IDC_FV_DEPOSIT_LIST, &CFinanceView::OnListItemChanged)
    ON_NOTIFY_RANGE(NM_CUSTOMDRAW, IDC_FV_TXN_LIST, IDC_FV_DEPOSIT_LIST, &CFinanceView::OnListCustomDraw)
    ON_NOTIFY_RANGE(LVN_KEYDOWN, IDC_FV_TXN_LIST, IDC_FV_DEPOSIT_LIST, &CFinanceView::OnListKeyDown)
END_MESSAGE_MAP()

CFinanceView::CFinanceView(FinanceService& svc) : m_svc(svc)
{
}

CFinanceView::~CFinanceView()
{
    m_sub.Reset();
    m_subLinked.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CFinanceView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

CListCtrl& CFinanceView::MakeList(CListCtrl& list, UINT id, std::initializer_list<std::pair<const wchar_t*, int>> cols)
{
    list.Create(WS_CHILD | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                CRect(), this, id);
    list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    list.SetFont(&Font());
    int i = 0;
    for (const auto& c : cols) {
        // Độ rộng âm = căn phải (cột tiền).
        list.InsertColumn(i++, c.first, c.second < 0 ? LVCFMT_RIGHT : LVCFMT_LEFT, std::abs(c.second));
    }
    return list;
}

BOOL CFinanceView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    for (int i = 0; i < PageCount; ++i)
        AddButton(IDC_FV_PAGE_FIRST + i, kPageNames[i], BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? WS_GROUP : 0));
    AddButton(ID_FIN_INCOME, L"+ Thu", BS_OWNERDRAW | WS_GROUP);   // vẽ tay: Thu màu xanh
    AddButton(ID_FIN_EXPENSE, L"+ Chi", BS_OWNERDRAW);          // Chi màu đỏ
    AddButton(ID_FIN_TXN_EDIT, L"Sửa...");
    AddButton(ID_FIN_TXN_DELETE, L"Xóa");
    AddButton(ID_FIN_BUDGET_ADD, L"+ Thêm khoản");
    AddButton(ID_FIN_BUDGET_EDIT, L"Sửa...");
    AddButton(ID_FIN_BUDGET_DELETE, L"Xóa");
    AddButton(ID_FIN_BUDGET_UP, L"Lên");
    AddButton(ID_FIN_BUDGET_DOWN, L"Xuống");
    AddButton(ID_FIN_PLANNED_ADD, L"+ Thêm khoản chi");
    AddButton(ID_FIN_PLANNED_EDIT, L"Sửa...");
    AddButton(ID_FIN_PLANNED_DELETE, L"Xóa");
    AddButton(ID_FIN_PLANNED_PAY, L"Ghi nhận đã chi...");
    AddButton(ID_FIN_PLANNED_OPENLINK, L"Mở liên kết");
    AddButton(ID_FIN_SAVINGS_ADD, L"+ Thêm đường");
    AddButton(ID_FIN_SAVINGS_EDIT, L"Sửa điểm mốc...");
    AddButton(ID_FIN_SAVINGS_DELETE, L"Xóa");
    AddButton(ID_FIN_DEPOSIT_ADD, L"+ Thêm sổ");
    AddButton(ID_FIN_DEPOSIT_EDIT, L"Sửa...");
    AddButton(ID_FIN_DEPOSIT_DELETE, L"Xóa");
    AddButton(ID_FIN_DEPOSIT_CLOSE, L"Tất toán...");
    AddButton(ID_FIN_HISTORY, L"Lịch sử");

    m_overview.Create(this, IDC_FV_OVERVIEW);
    MakeList(m_txn, IDC_FV_TXN_LIST, { { L"Ngày", 85 }, { L"Loại", 80 }, { L"Số tiền", -110 }, { L"Quỹ / nguồn thu", 170 },
                                       { L"Mô tả", 330 } });
    MakeList(m_budget, IDC_FV_BUDGET_LIST, { { L"Khoản", 150 }, { L"Mỗi tháng", -110 }, { L"Chuyển vào", 200 },
                                             { L"Đã chi tháng này", -120 }, { L"Còn lại", -110 }, { L"Trạng thái", 90 } });
    MakeList(m_planned, IDC_FV_PLANNED_LIST, { { L"Khoản chi", 170 }, { L"Dự kiến", -100 }, { L"Tối đa", -100 },
                                               { L"Hạn", 85 }, { L"Quỹ", 90 }, { L"Số dư quỹ", -110 },
                                               { L"Trạng thái", 80 }, { L"Liên kết", 260 } });
    m_savingsChart = m_svc.Core().Ui().CreateChart(this, IDC_FV_SAVINGS_CHART);
    m_savingsChart->SetEmptyText(L"Chưa có điểm mốc tích lũy.");
    MakeList(m_savings, IDC_FV_SAVINGS_LIST, { { L"Ngày", 150 }, { L"Kế hoạch", -130 }, { L"Thực tế", -130 },
                                               { L"Chênh lệch", -130 }, { L"Ghi chú", 200 } });
    auto combo = [&](CComboBox& c, UINT id) {
        c.Create(WS_CHILD | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this, id);
        c.SetFont(&Font());
    };
    // ---- Trang Sổ tiết kiệm
    MakeList(m_deposits, IDC_FV_DEPOSIT_LIST, { { L"Sổ", 150 }, { L"Để ở đâu", 130 }, { L"Tiền gốc", -110 },
                                                { L"Lãi suất", -60 }, { L"Kỳ hạn", 75 }, { L"Ngày gửi", 80 },
                                                { L"Đáo hạn", 80 }, { L"Lãi dự kiến", -100 }, { L"Lãi tới nay", -100 },
                                                { L"Trạng thái", 140 } });
    m_depositInfo.Create(L"", WS_CHILD | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_FV_DEPOSIT_INFO);
    m_depositInfo.SetFont(&Font());
    // ---- Trang Thống kê
    m_statsChart = m_svc.Core().Ui().CreateChart(this, IDC_FV_STATS_CHART);
    m_statsChart->SetEmptyText(L"Chưa có giao dịch thu/chi trong khoảng này.");
    MakeList(m_statsList, IDC_FV_STATS_LIST, { { L"Kỳ", 190 }, { L"Thu", -115 }, { L"Chi", -115 },
                                               { L"Chênh lệch", -115 }, { L"Tỉ lệ để dành", -95 } });
    MakeList(m_statsBudget, IDC_FV_STATS_BUDGET, { { L"Chi theo khoản", 160 }, { L"Đã chi", -110 }, { L"Tỉ trọng", -70 } });
    combo(m_statsPeriod, IDC_FV_STATS_PERIOD);
    for (auto k : { one::PeriodKind::Day, one::PeriodKind::Week, one::PeriodKind::Month, one::PeriodKind::Year })
        m_statsPeriod.AddString(one::PeriodKindName(k));
    m_statsPeriod.SetCurSel(static_cast<int>(m_statsKind));
    combo(m_statsMode, IDC_FV_STATS_MODE);
    m_statsMode.AddString(L"Chỉ chi tiêu (dễ nhìn)");
    m_statsMode.AddString(L"Thu + chi + chênh lệch");
    m_statsMode.SetCurSel(0);
    m_statsInfo.Create(L"", WS_CHILD | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_CENTERIMAGE, CRect(), this, IDC_FV_STATS_INFO);
    m_statsInfo.SetFont(&Font());
    combo(m_fMonth, IDC_FV_F_MONTH);
    combo(m_fFund, IDC_FV_F_FUND);
    combo(m_savingsPlan, IDC_FV_SAVINGS_PLAN);
    m_footer.Create(L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, CRect(), this, IDC_FV_FOOTER);
    m_footer.SetFont(&Font());

    m_sub = m_svc.Core().Events().Subscribe("finance.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    // Liên kết sang Kế hoạch hiển thị tên/trạng thái mục -> làm mới khi bên đó thay đổi.
    // Chỉ biết tên event, không phụ thuộc module Kế hoạch.
    m_subLinked = m_svc.Core().Events().Subscribe("planner.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            m_svc.Core().Ui().RunGuarded(L"làm mới chi lớn dự kiến", [&] { FillPlanned(); });
    });
    SetPage(PageOverview);
    Reload();
    Navigate(request);
    return TRUE;
}

std::vector<UINT> CFinanceView::PageButtons(Page p) const
{
    switch (p) {
    case PageOverview: return { ID_FIN_INCOME, ID_FIN_EXPENSE, ID_FIN_HISTORY };
    case PageTxn: return { ID_FIN_INCOME, ID_FIN_EXPENSE, ID_FIN_TXN_EDIT, ID_FIN_TXN_DELETE, ID_FIN_HISTORY };
    case PageBudget: return { ID_FIN_BUDGET_ADD, ID_FIN_BUDGET_EDIT, ID_FIN_BUDGET_DELETE, ID_FIN_BUDGET_UP, ID_FIN_BUDGET_DOWN };
    case PagePlanned: return { ID_FIN_PLANNED_ADD, ID_FIN_PLANNED_EDIT, ID_FIN_PLANNED_DELETE, ID_FIN_PLANNED_PAY, ID_FIN_PLANNED_OPENLINK };
    case PageSavings: return { ID_FIN_SAVINGS_ADD, ID_FIN_SAVINGS_EDIT, ID_FIN_SAVINGS_DELETE };
    case PageDeposits: return { ID_FIN_DEPOSIT_ADD, ID_FIN_DEPOSIT_EDIT, ID_FIN_DEPOSIT_DELETE, ID_FIN_DEPOSIT_CLOSE, ID_FIN_FUNDS };
    default: return {};
    }
}

void CFinanceView::SetPage(Page p)
{
    if (PageHiddenIndex(static_cast<int>(p)))
        p = PageOverview;
    m_page = p;
    for (int i = 0; i < PageCount; ++i)
        static_cast<CButton*>(GetDlgItem(IDC_FV_PAGE_FIRST + i))->SetCheck(i == p ? BST_CHECKED : BST_UNCHECKED);
    const auto visible = PageButtons(p);
    for (auto& b : m_buttons) {
        const UINT id = static_cast<UINT>(b->GetDlgCtrlID());
        if (id >= IDC_FV_PAGE_FIRST && id < IDC_FV_PAGE_FIRST + PageCount) {
            b->ShowWindow(PageHiddenIndex(static_cast<int>(id - IDC_FV_PAGE_FIRST)) ? SW_HIDE : SW_SHOW);
            continue;
        }
        b->ShowWindow(std::find(visible.begin(), visible.end(), id) != visible.end() ? SW_SHOW : SW_HIDE);
    }
    m_overview.ShowWindow(p == PageOverview ? SW_SHOW : SW_HIDE);
    m_txn.ShowWindow(p == PageTxn ? SW_SHOW : SW_HIDE);
    m_budget.ShowWindow(p == PageBudget ? SW_SHOW : SW_HIDE);
    m_planned.ShowWindow(p == PagePlanned ? SW_SHOW : SW_HIDE);
    m_savings.ShowWindow(p == PageSavings ? SW_SHOW : SW_HIDE);
    if (m_savingsChart)
        m_savingsChart->GetWnd()->ShowWindow(p == PageSavings ? SW_SHOW : SW_HIDE);
    m_fMonth.ShowWindow(p == PageTxn ? SW_SHOW : SW_HIDE);
    m_fFund.ShowWindow(SW_HIDE);   // chỉ một ví chính: bỏ bộ lọc theo quỹ
    m_savingsPlan.ShowWindow(p == PageSavings ? SW_SHOW : SW_HIDE);
    m_footer.ShowWindow(p == PageTxn || p == PageSavings || p == PageBudget ? SW_SHOW : SW_HIDE);
    m_deposits.ShowWindow(p == PageDeposits ? SW_SHOW : SW_HIDE);
    m_depositInfo.ShowWindow(p == PageDeposits ? SW_SHOW : SW_HIDE);
    const int statsShow = p == PageStats ? SW_SHOW : SW_HIDE;
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_statsPeriod, &m_statsMode, &m_statsList, &m_statsBudget, &m_statsInfo })
        w->ShowWindow(statsShow);
    if (m_statsChart)
        m_statsChart->GetWnd()->ShowWindow(statsShow);
    Layout();
    UpdateButtons();
    if (CListCtrl* l = CurrentList())
        l->SetFocus();
}

void CFinanceView::Layout()
{
    if (!m_txn.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    dc.SelectObject(&Big());
    m_headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
    dc.SelectObject(&Font());

    // Hàng 1: nút trang + các nút phụ (nguồn thu, lịch sử, sửa, xóa...). Hàng 2: chỉ hai nút "+ Thu" (xanh) và "+ Chi" (đỏ) (+ bộ lọc).
    int x = kPad, y = m_headerH;
    const auto visible = PageButtons(m_page);
    auto width = [&](CButton* b) {
        CString t;
        b->GetWindowTextW(t);
        t.Replace(L"&&", L"&");
        return dc.GetTextExtent(t).cx + 24;
    };
    for (int i = 0; i < PageCount; ++i) {
        if (PageHiddenIndex(i))
            continue;
        auto* b = static_cast<CButton*>(GetDlgItem(IDC_FV_PAGE_FIRST + i));
        const int w = width(b);
        b->MoveWindow(x, y, w, btnH);
        x += w + 2;
    }
    x += 24;
    for (UINT id : visible) {
        if (id == ID_FIN_INCOME || id == ID_FIN_EXPENSE)
            continue;
        auto* b = static_cast<CButton*>(GetDlgItem(id));
        const int w = width(b);
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }
    y += btnH + 6;
    x = kPad;
    for (UINT id : visible) {
        if (id != ID_FIN_INCOME && id != ID_FIN_EXPENSE)
            continue;
        auto* b = static_cast<CButton*>(GetDlgItem(id));
        const int w = (std::max)(static_cast<int>(width(b)), 110);
        b->MoveWindow(x, y, w, btnH + 4);
        x += w + 8;
    }
    if (m_page == PageTxn) {
        x += 16;
        m_fMonth.MoveWindow(x, y, 130, 300);
        m_fFund.MoveWindow(x + 136, y, 150, 300);
    } else if (m_page == PageSavings) {
        x += 16;
        m_savingsPlan.MoveWindow(x, y, 260, 300);
    } else if (m_page == PageStats) {
        m_statsPeriod.MoveWindow(x, y, 140, 300);
        m_statsMode.MoveWindow(x + 150, y, 190, 300);
        m_statsInfo.MoveWindow(x + 350, y, (std::max)(10, static_cast<int>(rc.right) - kPad - x - 350), btnH);
    }
    y += btnH + 6;
    const int footerH = m_footer.IsWindowVisible() ? lineH + 8 : 0;
    const CRect body(kPad, y, rc.right - kPad, rc.bottom - kPad - footerH);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_overview, &m_txn, &m_budget, &m_planned })
        w->MoveWindow(body);
    // Trang Tích lũy: biểu đồ phía trên, bảng điểm mốc phía dưới.
    const int chartH = body.Height() * 58 / 100;
    if (m_savingsChart)
        m_savingsChart->GetWnd()->MoveWindow(body.left, body.top, body.Width(), chartH);
    m_savings.MoveWindow(body.left, body.top + chartH + kPad, body.Width(), body.Height() - chartH - kPad);
    // Trang Thống kê: biểu đồ trên; bảng theo kỳ (trái) + chi theo khoản của kỳ đang chọn (phải).
    if (m_statsChart)
        m_statsChart->GetWnd()->MoveWindow(body.left, body.top, body.Width(), chartH);
    const int listTop = body.top + chartH + kPad;
    const int listH = (std::max)(10, body.Height() - chartH - kPad);
    const int leftW = body.Width() * 62 / 100;
    m_statsList.MoveWindow(body.left, listTop, leftW, listH);
    const int infoH = 3 * lineH + 8;
    m_depositInfo.MoveWindow(body.left, body.top, body.Width(), infoH);
    m_deposits.MoveWindow(body.left, body.top + infoH + 4, body.Width(), (std::max)(10, body.Height() - infoH - 4));
    m_statsBudget.MoveWindow(body.left + leftW + kPad, listTop, body.Width() - leftW - kPad, listH);
    if (footerH)
        m_footer.MoveWindow(kPad, body.bottom + 4, body.Width(), lineH + 4);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CFinanceView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CFinanceView::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    CFont* old = dc.SelectObject(&Big());
    dc.SetTextColor(kText);
    dc.TextOutW(kPad + 4, 6, L"Thu-Chi");
    dc.SelectObject(old);
}

HBRUSH CFinanceView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(pWnd == &m_footer ? kMuted : kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

// "+ Thu" nền xanh, "+ Chi" nền đỏ, chữ trắng đậm.
void CFinanceView::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpdis)
{
    if (nIDCtl != ID_FIN_INCOME && nIDCtl != ID_FIN_EXPENSE) {
        CWnd::OnDrawItem(nIDCtl, lpdis);
        return;
    }
    CDC* dc = CDC::FromHandle(lpdis->hDC);
    CRect rc(lpdis->rcItem);
    COLORREF base = nIDCtl == ID_FIN_INCOME ? RGB(30, 142, 62) : RGB(217, 48, 37);
    if (lpdis->itemState & ODS_DISABLED)
        base = RGB(170, 174, 178);
    else if (lpdis->itemState & ODS_SELECTED)
        base = nIDCtl == ID_FIN_INCOME ? RGB(20, 105, 45) : RGB(170, 32, 25);
    dc->FillSolidRect(rc, base);
    CString text;
    if (CWnd* w = GetDlgItem(nIDCtl))
        w->GetWindowTextW(text);
    CFont* old = dc->SelectObject(&Bold());
    dc->SetBkMode(TRANSPARENT);
    dc->SetTextColor(RGB(255, 255, 255));
    dc->DrawTextW(text, rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc->SelectObject(old);
    if (lpdis->itemState & ODS_FOCUS) {
        CRect fr = rc;
        fr.DeflateRect(3, 3);
        dc->DrawFocusRect(fr);
    }
}

void CFinanceView::OnPage(UINT id)
{
    SetPage(static_cast<Page>(id - IDC_FV_PAGE_FIRST));
}

// ===========================================================================
// Dữ liệu
// ===========================================================================

void CFinanceView::Reload()
{
    if (m_filling)
        return;
    m_svc.Core().Ui().RunGuarded(L"tải dữ liệu tài chính", [&] {
        FillFilters();
        FillOverview();
        FillTxn();
        FillBudget();
        FillPlanned();
        FillSavings();
        FillDeposits();
        FillStats();
    });
    UpdateButtons();
}

void CFinanceView::FillFilters()
{
    m_filling = true;
    const Date today = Date::Today();
    if (m_filterMonth == -1)
        m_filterMonth = today.y * 100 + today.m;
    std::vector<int> months = m_svc.Repo().MonthsWithTransactions();
    const int current = today.y * 100 + today.m;
    if (std::find(months.begin(), months.end(), current) == months.end())
        months.insert(months.begin(), current);
    std::sort(months.rbegin(), months.rend());
    m_monthValues.assign(1, 0);
    m_fMonth.ResetContent();
    m_fMonth.AddString(L"Mọi tháng");
    for (int m : months) {
        m_fMonth.AddString((L"Tháng " + MonthLabel(m / 100, m % 100)).c_str());
        m_monthValues.push_back(m);
    }
    int sel = 0;
    for (size_t i = 0; i < m_monthValues.size(); ++i)
        if (m_monthValues[i] == m_filterMonth)
            sel = static_cast<int>(i);
    m_fMonth.SetCurSel(sel);

    const auto keepFund = ComboId(m_fFund);
    FillFundCombo(m_fFund, m_svc.Funds(true), keepFund, L"Mọi quỹ");

    const int keepPlan = m_savingsPlan.GetCurSel();
    m_savingsPlans = m_svc.Repo().ListSavingsPlans();
    m_savingsPlan.ResetContent();
    for (const auto& p : m_savingsPlans)
        m_savingsPlan.AddString(p.name.c_str());
    if (!m_savingsPlans.empty())
        m_savingsPlan.SetCurSel(keepPlan >= 0 && keepPlan < static_cast<int>(m_savingsPlans.size()) ? keepPlan : 0);
    m_filling = false;
}

void CFinanceView::FillOverview()
{
    COverviewPanel::Data d;
    const Date today = Date::Today();
    d.funds = m_svc.Funds(false);
    for (const auto& f : d.funds)
        d.netWorth += f.balance;
    d.year = today.y;
    d.month = today.m;
    d.summary = m_svc.SummaryFor(today.y, today.m);

    // Các quỹ do Chia tiêu dùng chia cho tháng này: được chia bao nhiêu, đã chi bao nhiêu. Ví chính = tổng còn lại; Chờ chia = còn lại của tiền đang có.
    d.netWorth = 0;
    try {
        auto& db = m_svc.Core().Db();
        if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'fin_v_fund_balances'") > 0)
            d.netWorth = one::QueryInt(db, "SELECT COALESCE(SUM(balance), 0) FROM fin_v_fund_balances");
        if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('bud_limits', 'bud_items')") >= 2) {
            wchar_t mk[16];
            swprintf_s(mk, L"%04d-%02d", today.y, today.m);
            Date from(today.y, today.m, 1);
            {
                auto pf = db.Prepare("SELECT from_date FROM bud_periods WHERE month = ?1");
                pf->Bind(1, std::wstring(mk));
                if (pf->Step())
                    if (auto fd = pf->GetDate(0); fd && *fd > from)
                        from = *fd;
            }
            auto st = db.Prepare("SELECT i.uid, i.name, l.amount, l.alert_pct, i.kind FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid "
                                 "WHERE l.month = ?1 ORDER BY i.sort_order, i.name");
            st->Bind(1, std::wstring(mk));
            std::vector<std::pair<std::wstring, COverviewPanel::QuyRow>> rows;
            while (st->Step()) {
                COverviewPanel::QuyRow q;
                q.name = st->GetText(1);
                q.allocated = st->GetInt64(2);
                q.alertPct = st->GetInt(3);
                q.saving = st->GetText(4) == L"saving";
                rows.push_back({ st->GetText(0), q });
            }
            for (auto& r : rows) {
                auto sp = db.Prepare("SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                     "WHERE t.kind = 'expense' AND fi.uid = ?1 AND substr(t.txn_date, 1, 10) >= ?2 AND substr(t.txn_date, 1, 10) <= ?3");
                sp->Bind(1, r.first).BindDate(2, from).BindDate(3, Date(today.y, today.m, 1).LastOfMonth());
                if (sp->Step())
                    r.second.spent = sp->GetInt64(0);
                if (r.second.saving)
                    continue;   // quỹ tiết kiệm không hiện ở đây: tổng của chúng nằm ở thẻ "Tiết kiệm" / module Tiết kiệm
                d.mainWallet += r.second.allocated - r.second.spent;
                d.quy.push_back(r.second);
            }
        }
        if (one::QueryInt(db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('bud_limits', 'bud_items')") >= 2) {
            d.savingTotal = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'") -
                            one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                              "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
        }
    } catch (const std::exception& ex) {
        m_svc.Core().Log().Error(L"Không đọc được các quỹ từ Chia tiêu dùng: " + one::WhatW(ex));
    }
    try {
        auto& db = m_svc.Core().Db();
        if (one::QueryInt(db, "SELECT COUNT(*) FROM pragma_table_info('sav_deposits') WHERE name = 'funded'") > 0)
            d.savingTotal -= one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 1 AND funded = 1");   // gốc sổ đã tất toán đã về Chờ chia
    } catch (...) {
    }
    d.pending = d.netWorth - d.mainWallet - d.savingTotal;
    m_overview.SetData(std::move(d));
}

void CFinanceView::FillTxn()
{
    const int64_t keep = m_page == PageTxn ? SelectedId() : 0;
    const auto funds = m_svc.Funds(true);
    const auto budgets = m_svc.Budgets();
    const auto sources = m_svc.Sources();
    (void)funds;
    const auto txns = m_svc.Transactions(m_filterMonth < 0 ? 0 : m_filterMonth, ComboId(m_fFund));
    m_txn.SetRedraw(FALSE);
    m_txn.DeleteAllItems();
    int64_t in = 0, out = 0;
    for (int i = 0; i < static_cast<int>(txns.size()); ++i) {
        const auto& t = txns[static_cast<size_t>(i)];
        m_txn.InsertItem(i, t.date.ToDisplay().c_str());
        m_txn.SetItemData(i, static_cast<DWORD_PTR>(t.id));
        m_txn.SetItemText(i, 1, TxnKindLabel(t.kind).c_str());
        m_txn.SetItemText(i, 2, FormatMoney(t.amount).c_str());
        std::wstring cat;
        for (const auto& b : budgets)
            if (t.budgetItem == b.id)
                cat = b.name;
        for (const auto& s : sources)
            if (t.incomeSource == s.id)
                cat = s.name;
        m_txn.SetItemText(i, 3, cat.c_str());
        m_txn.SetItemText(i, 4, t.description.c_str());
        if (t.kind == TxnKind::Income) in += t.amount;
        if (t.kind == TxnKind::Expense) out += t.amount;
    }
    m_txn.SetRedraw(TRUE);
    SelectById(m_txn, keep);
    if (m_page == PageTxn)
        m_footer.SetWindowTextW((std::to_wstring(txns.size()) + L" giao dịch  ·  tổng thu " + FormatMoney(in) +
                                 L"  ·  tổng chi " + FormatMoney(out)).c_str());
}

void CFinanceView::FillBudget()
{
    const int64_t keep = m_page == PageBudget ? SelectedId() : 0;
    const Date today = Date::Today();
    const MonthSummary ms = m_svc.SummaryFor(today.y, today.m);
    const auto budgets = m_svc.Budgets();
    m_budget.SetRedraw(FALSE);
    m_budget.DeleteAllItems();
    int64_t total = 0;
    for (int i = 0; i < static_cast<int>(budgets.size()); ++i) {
        const auto& b = budgets[static_cast<size_t>(i)];
        const int64_t amount = b.AmountAt(today);
        if (b.active)
            total += amount;
        m_budget.InsertItem(i, b.name.c_str());
        m_budget.SetItemData(i, static_cast<DWORD_PTR>(b.id));
        m_budget.SetItemText(i, 1, FormatMoney(amount).c_str());
        std::wstring to;
        for (const auto& a : b.allocations) {
            if (!to.empty()) to += L", ";
            to += m_svc.FundName(a.fundId);
            if (a.mode == AllocMode::Fixed) to += L" " + FormatMoneyShort(a.value);
            if (a.mode == AllocMode::Percent) to += L" " + std::to_wstring(a.value) + L"%";
        }
        m_budget.SetItemText(i, 2, to.empty() ? L"(chi tiêu, ở lại ví)" : to.c_str());
        if (!b.IsSaving()) {
            const int64_t spent = ms.SpentFor(b.id);
            m_budget.SetItemText(i, 3, FormatMoney(spent).c_str());
            m_budget.SetItemText(i, 4, FormatMoney(amount - spent).c_str());
        }
        m_budget.SetItemText(i, 5, b.active ? L"Đang dùng" : L"Ngừng dùng");
    }
    m_budget.SetRedraw(TRUE);
    SelectById(m_budget, keep);
    if (m_page == PageBudget) {
        std::wstring info = L"Tổng ngân sách mỗi tháng: " + FormatMoney(total);
        for (const auto& s : m_svc.Sources())
            if (s.active && s.RateAt(today))
                info += L"  ·  " + s.name + L": " + FormatMoney(*s.RateAt(today)) + L" (chênh " +
                        FormatMoney(*s.RateAt(today) - total) + L")";
        m_footer.SetWindowTextW(info.c_str());
    }
}

void CFinanceView::FillPlanned()
{
    const int64_t keep = m_page == PagePlanned ? SelectedId() : 0;
    const auto items = m_svc.Repo().ListPlanned();
    m_planned.SetRedraw(FALSE);
    m_planned.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const auto& p = items[static_cast<size_t>(i)];
        m_planned.InsertItem(i, p.title.c_str());
        m_planned.SetItemData(i, static_cast<DWORD_PTR>(p.id));
        m_planned.SetItemText(i, 1, p.estimated ? FormatMoney(*p.estimated).c_str() : L"");
        m_planned.SetItemText(i, 2, p.maxAmount ? FormatMoney(*p.maxAmount).c_str() : L"");
        m_planned.SetItemText(i, 3, p.due ? (p.dueMonth ? MonthLabel(p.due->y, p.due->m) : p.due->ToDisplay()).c_str() : L"");
        if (p.fundId) {
            if (auto f = m_svc.Repo().GetFund(*p.fundId)) {
                m_planned.SetItemText(i, 4, f->name.c_str());
                m_planned.SetItemText(i, 5, FormatMoney(f->balance).c_str());
            }
        }
        m_planned.SetItemText(i, 6, PlannedStatusLabel(p.status).c_str());
        std::wstring link = p.link;
        if (!p.link.empty()) {
            try {
                auto info = m_svc.Core().Entities().Describe(p.link);
                link = info ? info->title + (info->statusText.empty() ? L"" : L" [" + info->statusText + L"]")
                            : p.link + L" (không khả dụng)";
            } catch (...) {
            }
        }
        m_planned.SetItemText(i, 7, link.c_str());
    }
    m_planned.SetRedraw(TRUE);
    SelectById(m_planned, keep);
}

void CFinanceView::FillSavings()
{
    m_savings.SetRedraw(FALSE);
    m_savings.DeleteAllItems();
    const int sel = m_savingsPlan.GetCurSel();
    if (sel >= 0 && sel < static_cast<int>(m_savingsPlans.size())) {
        const auto rows = m_svc.CompareSavings(m_savingsPlans[static_cast<size_t>(sel)]);
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const auto& r = rows[static_cast<size_t>(i)];
            m_savings.InsertItem(i, (r.date.ToDisplay() + (r.isToday ? L" (hôm nay)" : L"")).c_str());
            m_savings.SetItemData(i, static_cast<DWORD_PTR>(r.actual && *r.actual < r.planned ? 1 : 0));
            m_savings.SetItemText(i, 1, FormatMoney(r.planned).c_str());
            if (r.actual) {
                m_savings.SetItemText(i, 2, FormatMoney(*r.actual).c_str());
                const int64_t diff = *r.actual - r.planned;
                m_savings.SetItemText(i, 3, ((diff >= 0 ? L"+" : L"") + FormatMoney(diff)).c_str());
            }
            m_savings.SetItemText(i, 4, r.isToday ? L"kế hoạch nội suy theo ngày" : L"");
        }
        if (m_page == PageSavings)
            m_footer.SetWindowTextW(L"Nét đứt: kế hoạch · nét liền: số dư thực tế cuối mỗi tháng. Chênh lệch âm tô đỏ.");
    } else if (m_page == PageSavings) {
        m_footer.SetWindowTextW(L"Chưa có đường kế hoạch tích lũy. Bấm \"+ Thêm đường\".");
    }
    m_savings.SetRedraw(TRUE);
    FillSavingsChart();
}

void CFinanceView::FillSavingsChart()
{
    if (!m_savingsChart)
        return;
    one::ChartModel m;
    m.xAxis = one::AxisKind::Date;
    m.yFormat = one::ValueFmt::MoneyVnd;
    const int sel = m_savingsPlan.GetCurSel();
    if (sel < 0 || sel >= static_cast<int>(m_savingsPlans.size()) || m_savingsPlans[static_cast<size_t>(sel)].points.empty()) {
        m_savingsChart->SetModel(m);
        return;
    }
    const SavingsPlan& plan = m_savingsPlans[static_cast<size_t>(sel)];
    m.title = plan.name;
    one::ChartSeries planned;
    planned.name = L"Kế hoạch";
    planned.color = one::RgbIntToColorRef(plan.color);
    planned.dashed = true;
    for (const auto& p : plan.points)
        planned.points.push_back({ static_cast<double>(p.date.ToSerial()), static_cast<double>(p.amount), L"", false });

    // Thực tế: số dư cuối mỗi tháng từ điểm mốc đầu tiên đến hôm nay (+ hôm nay).
    one::ChartSeries actual;
    actual.name = L"Thực tế";
    actual.color = RGB(32, 33, 36);
    const Date today = Date::Today();
    for (Date d = plan.points.front().date; d < today; d = d.AddMonths(1).LastOfMonth()) {
        const Date at = d.LastOfMonth() < today ? d.LastOfMonth() : today;
        actual.points.push_back({ static_cast<double>(at.ToSerial()), static_cast<double>(m_svc.ScopeBalanceAt(plan, at)), L"", false });
        if (!(d.LastOfMonth() < today))
            break;
    }
    if (actual.points.empty() || actual.points.back().x < static_cast<double>(today.ToSerial()))
        actual.points.push_back({ static_cast<double>(today.ToSerial()), static_cast<double>(m_svc.ScopeBalanceAt(plan, today)),
                                  L"hôm nay", false });
    m.series.push_back(std::move(planned));
    m.series.push_back(std::move(actual));
    if (plan.scope == L"fund" && plan.fundId)
        if (auto f = m_svc.Repo().GetFund(*plan.fundId); f && f->target)
            m.targets.push_back({ static_cast<double>(*f->target), L"Mục tiêu quỹ", RGB(217, 48, 37) });
    m.markers.push_back({ static_cast<double>(today.ToSerial()), L"Hôm nay", RGB(95, 99, 104) });
    m_savingsChart->SetModel(m);
}

one::ITableSource* CFinanceView::GetExportTable()
{
    static const wchar_t* const names[] = { L"tong-quan", L"giao-dich", L"ngan-sach", L"chi-lon-du-kien", L"tich-luy", L"so-tiet-kiem", L"thong-ke-thu-chi" };
    CListCtrl* list = CurrentList();
    if (!list)
        return nullptr;
    m_exportTable.Set(list, names[m_page]);
    return &m_exportTable;
}

CListCtrl* CFinanceView::CurrentList()
{
    switch (m_page) {
    case PageTxn: return &m_txn;
    case PageBudget: return &m_budget;
    case PagePlanned: return &m_planned;
    case PageSavings: return &m_savings;
    case PageDeposits: return &m_deposits;
    case PageStats: return &m_statsList;
    default: return nullptr;
    }
}

int64_t CFinanceView::SelectedId()
{
    CListCtrl* l = CurrentList();
    if (!l || !l->GetSafeHwnd())
        return 0;
    const int s = l->GetNextItem(-1, LVNI_SELECTED);
    return s >= 0 ? static_cast<int64_t>(l->GetItemData(s)) : 0;
}

void CFinanceView::SelectById(CListCtrl& list, int64_t id)
{
    for (int i = 0; i < list.GetItemCount(); ++i) {
        if (id && static_cast<int64_t>(list.GetItemData(i)) == id) {
            list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            list.EnsureVisible(i, FALSE);
            return;
        }
    }
}

void CFinanceView::UpdateButtons()
{
    const bool sel = SelectedId() != 0;
    auto enable = [&](UINT id, bool on) {
        if (CWnd* w = GetDlgItem(id))
            w->EnableWindow(on);
    };
    enable(ID_FIN_TXN_EDIT, sel);
    enable(ID_FIN_TXN_DELETE, sel);
    enable(ID_FIN_BUDGET_EDIT, sel);
    enable(ID_FIN_BUDGET_DELETE, sel);
    enable(ID_FIN_BUDGET_UP, sel);
    enable(ID_FIN_BUDGET_DOWN, sel);
    enable(ID_FIN_PLANNED_EDIT, sel);
    enable(ID_FIN_PLANNED_DELETE, sel);
    enable(ID_FIN_PLANNED_OPENLINK, sel);
    bool canPay = false;
    if (m_page == PagePlanned && sel)
        if (auto p = m_svc.Repo().GetPlanned(SelectedId()))
            canPay = p->status == PlannedStatus::Planned;
    enable(ID_FIN_PLANNED_PAY, canPay);
    enable(ID_FIN_SAVINGS_EDIT, !m_savingsPlans.empty());
    enable(ID_FIN_DEPOSIT_EDIT, m_page == PageDeposits && sel);
    enable(ID_FIN_DEPOSIT_DELETE, m_page == PageDeposits && sel);
    bool canClose = false;
    if (m_page == PageDeposits && sel)
        if (auto d = m_svc.Deposits().Get(SelectedId()))
            canClose = !d->closed;
    enable(ID_FIN_DEPOSIT_CLOSE, canClose);
    enable(ID_FIN_SAVINGS_DELETE, !m_savingsPlans.empty());
}

void CFinanceView::Navigate(const one::ViewRequest& request)
{
    if (!request.args.is_object())
        return;
    const std::wstring page = one::JsonGetWString(request.args, "page");
    const std::wstring select = one::JsonGetWString(request.args, "select");
    if (page == L"planned") {
        SetPage(PagePlanned);
        if (!select.empty())
            if (auto p = m_svc.Repo().FindPlannedByUid(select))
                SelectById(m_planned, p->id);
        UpdateButtons();
    } else if (page == L"transactions") {
        SetPage(PageTxn);
    } else if (page == L"budget") {
        SetPage(PageBudget);
    } else if (page == L"deposits") {
        SetPage(PageDeposits);
    } else if (page == L"stats") {
        SetPage(PageStats);
    }
}

// ===========================================================================
// Thông báo từ danh sách / bộ lọc
// ===========================================================================

void CFinanceView::OnFilterChange()
{
    if (m_filling)
        return;
    const int s = m_fMonth.GetCurSel();
    m_filterMonth = s >= 0 && s < static_cast<int>(m_monthValues.size()) ? m_monthValues[static_cast<size_t>(s)] : 0;
    m_svc.Core().Ui().RunGuarded(L"lọc dữ liệu", [&] {
        FillTxn();
        FillSavings();
    });
    UpdateButtons();
}

void CFinanceView::OnListDblClk(UINT, NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    switch (m_page) {
    case PageTxn: EditTxn(); break;
    case PageBudget: EditBudget(false); break;
    case PagePlanned: EditPlanned(false); break;
    case PageSavings: EditSavings(false); break;
    case PageDeposits: EditDeposit(false); break;
    default: break;
    }
}

void CFinanceView::OnListItemChanged(UINT, NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    UpdateButtons();
}

void CFinanceView::OnListKeyDown(UINT, NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* kd = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);
    if (kd->wVKey == VK_DELETE) {
        if (m_page == PageTxn) DeleteTxn();
        else if (m_page == PageBudget) DeleteBudget();
        else if (m_page == PagePlanned) DeletePlanned();
        else if (m_page == PageDeposits) DeleteDeposit();
    } else if (kd->wVKey == VK_RETURN || kd->wVKey == VK_F2) {
        LRESULT r;
        OnListDblClk(0, nullptr, &r);
    }
}

void CFinanceView::OnListCustomDraw(UINT, NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
        return;
    }
    if (cd->nmcd.dwDrawStage != CDDS_ITEMPREPAINT)
        return;
    const auto row = static_cast<int>(cd->nmcd.dwItemSpec);
    const UINT id = static_cast<UINT>(pNMHDR->idFrom);
    if (id == IDC_FV_TXN_LIST) {
        CString kind = m_txn.GetItemText(row, 1);
        if (kind == L"Thu") cd->clrText = kGreen;
        else if (kind == L"Chuyển quỹ") cd->clrText = kBlue;
    } else if (id == IDC_FV_SAVINGS_LIST) {
        if (cd->nmcd.lItemlParam == 1)
            cd->clrText = kRed;
    } else if (id == IDC_FV_PLANNED_LIST) {
        CString st = m_planned.GetItemText(row, 6);
        if (st != L"Dự kiến")
            cd->clrText = RGB(128, 134, 139);
    } else if (id == IDC_FV_DEPOSIT_LIST) {
        const CString st = m_deposits.GetItemText(row, 9);
        if (st.Left(8) == L"Đã tất t")
            cd->clrText = RGB(128, 134, 139);
        else if (st.Find(L"chưa tất toán") >= 0 || st.Find(L"còn 0") >= 0 || st.Find(L"còn 1 ") >= 0)
            cd->clrText = kRed;
    } else if (id == IDC_FV_BUDGET_LIST) {
        if (m_budget.GetItemText(row, 5) == L"Ngừng dùng")
            cd->clrText = RGB(128, 134, 139);
        else if (m_budget.GetItemText(row, 4).Left(1) == L"-")
            cd->clrText = kRed;
    }
}

// ===========================================================================
// Lệnh
// ===========================================================================

void CFinanceView::OnCommandRange(UINT id)
{
    switch (id) {
    case ID_FIN_INCOME: NewTxn(TxnKind::Income); break;
    case ID_FIN_EXPENSE: NewTxn(TxnKind::Expense); break;
    case ID_FIN_TRANSFER: NewTxn(TxnKind::Transfer); break;
    case ID_FIN_TXN_EDIT: EditTxn(); break;
    case ID_FIN_TXN_DELETE: DeleteTxn(); break;
    case ID_FIN_FUNDS: m_svc.Core().Ui().EditLookup(m_svc.FundLookup()); break;
    case ID_FIN_SOURCES: {
        CSourcesDlg dlg(m_svc, this);
        dlg.DoModal();
        Reload();
        break;
    }
    case ID_FIN_BUDGET_ADD: EditBudget(true); break;
    case ID_FIN_BUDGET_EDIT: EditBudget(false); break;
    case ID_FIN_BUDGET_DELETE: DeleteBudget(); break;
    case ID_FIN_BUDGET_UP:
    case ID_FIN_BUDGET_DOWN: {
        const int64_t sel = SelectedId();
        if (sel)
            m_svc.Core().Ui().RunGuarded(L"đổi thứ tự", [&] { m_svc.MoveBudget(sel, id == ID_FIN_BUDGET_UP ? -1 : 1); });
        SelectById(m_budget, sel);
        break;
    }
    case ID_FIN_PLANNED_ADD: EditPlanned(true); break;
    case ID_FIN_PLANNED_EDIT: EditPlanned(false); break;
    case ID_FIN_PLANNED_DELETE: DeletePlanned(); break;
    case ID_FIN_PLANNED_PAY: PayPlanned(); break;
    case ID_FIN_PLANNED_OPENLINK: OpenPlannedLink(); break;
    case ID_FIN_SAVINGS_ADD: EditSavings(true); break;
    case ID_FIN_SAVINGS_EDIT: EditSavings(false); break;
    case ID_FIN_SAVINGS_DELETE: DeleteSavings(); break;
    case ID_FIN_HISTORY: ShowHistory(); break;
    default: break;
    }
    UpdateButtons();
}

void CFinanceView::NewTxn(TxnKind kind)
{
    if (m_svc.Funds(false).empty()) {
        AfxMessageBox(L"Chưa có quỹ nào. Bấm \"Quỹ...\" để thêm trước.", MB_ICONINFORMATION);
        return;
    }
    Transaction t;
    t.kind = kind;
    t.date = Date::Today();
    CTxnDlg dlg(m_svc, t, this);
    if (dlg.DoModal() == IDOK && m_page == PageTxn)
        SelectById(m_txn, t.id);
}

void CFinanceView::EditTxn()
{
    const int64_t id = m_page == PageTxn ? SelectedId() : 0;
    auto t = id ? m_svc.Repo().GetTransaction(id) : std::nullopt;
    if (!t)
        return;
    CTxnDlg dlg(m_svc, *t, this);
    dlg.DoModal();
}

void CFinanceView::DeleteTxn()
{
    const int64_t id = m_page == PageTxn ? SelectedId() : 0;
    auto t = id ? m_svc.Repo().GetTransaction(id) : std::nullopt;
    if (!t)
        return;
    std::wstring msg = L"Xóa giao dịch " + TxnKindLabel(t->kind) + L" " + FormatMoney(t->amount) + L" ngày " +
                       t->date.ToDisplay() + L"?";
    if (!t->batch.empty())
        msg += L"\n\nGiao dịch này thuộc một lần chia lương. Chỉ dòng này bị xóa; kỳ lương vẫn được tính là đã chia.";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa giao dịch", [&] { m_svc.DeleteTransaction(id); });
}

void CFinanceView::OnClearAll()
{
    if (AfxMessageBox(L"XÓA SẠCH toàn bộ dữ liệu Thu-Chi?\n\nGồm: mọi khoản thu, chi, các khoản chi tiêu, nguồn thu, quỹ, sổ tiết kiệm và kế hoạch.\n"
                      L"Module Chia tiêu dùng cũng bị xóa theo vì phụ thuộc các khoản chi tiêu.\nViệc này không thể hoàn tác.",
                      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    if (AfxMessageBox(L"Chắc chắn xóa hết? Bấm Có để xóa vĩnh viễn.", MB_YESNO | MB_ICONSTOP | MB_DEFBUTTON2) != IDYES)
        return;
    if (m_svc.Core().Ui().RunGuarded(L"xóa dữ liệu Thu-Chi", [&] { m_svc.ClearAllData(); }))
        m_svc.Core().Ui().SetStatusText(L"Đã xóa toàn bộ dữ liệu Thu-Chi. Giờ bạn thêm khoản chi tiêu, nguồn thu rồi ghi thu / chi từ đầu.");
}

void CFinanceView::EditBudget(bool create)
{
    BudgetItem b;
    if (!create) {
        const int64_t id = SelectedId();
        bool found = false;
        for (const auto& x : m_svc.Budgets())
            if (x.id == id) {
                b = x;
                found = true;
            }
        if (!found)
            return;
    }
    CBudgetDlg dlg(m_svc, b, this);
    if (dlg.DoModal() == IDOK)
        SelectById(m_budget, b.id);
}

void CFinanceView::DeleteBudget()
{
    const int64_t id = SelectedId();
    if (!id)
        return;
    if (AfxMessageBox(L"Xóa khoản ngân sách này? Nếu đã có giao dịch gắn với nó, khoản sẽ chỉ được chuyển sang \"Ngừng dùng\".",
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    bool deleted = true;
    m_svc.Core().Ui().RunGuarded(L"xóa khoản ngân sách", [&] { deleted = m_svc.DeleteBudget(id); });
    if (!deleted)
        m_svc.Core().Ui().SetStatusText(L"Khoản ngân sách đã có giao dịch nên được chuyển sang \"Ngừng dùng\".");
}

void CFinanceView::EditPlanned(bool create)
{
    PlannedExpense p;
    if (!create) {
        auto x = m_svc.Repo().GetPlanned(SelectedId());
        if (!x)
            return;
        p = *x;
    } else {
        p.due = Date::Today().AddMonths(1);
    }
    CPlannedDlg dlg(m_svc, p, this);
    if (dlg.DoModal() == IDOK)
        SelectById(m_planned, p.id);
}

void CFinanceView::DeletePlanned()
{
    auto p = m_svc.Repo().GetPlanned(SelectedId());
    if (!p)
        return;
    if (AfxMessageBox((L"Xóa khoản chi dự kiến \"" + p->title + L"\"? (Giao dịch đã ghi, nếu có, được giữ nguyên.)").c_str(),
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa khoản chi", [&] { m_svc.DeletePlanned(p->id); });
}

void CFinanceView::PayPlanned()
{
    auto p = m_svc.Repo().GetPlanned(SelectedId());
    if (!p || p->status != PlannedStatus::Planned)
        return;
    Transaction t;
    t.kind = TxnKind::Expense;
    t.date = Date::Today();
    t.amount = p->estimated.value_or(p->maxAmount.value_or(0));
    t.fromFund = p->fundId;
    t.description = p->title;
    const int64_t plannedId = p->id;
    CTxnDlg dlg(m_svc, t, this, [&](Transaction& x) { x.id = m_svc.RecordPlannedPaid(plannedId, x); });
    if (dlg.DoModal() == IDOK) {
        SelectById(m_planned, plannedId);
        if (p->maxAmount && t.amount > *p->maxAmount)
            AfxMessageBox((L"Lưu ý: số tiền đã chi " + FormatMoney(t.amount) + L" vượt mức tối đa " +
                           FormatMoney(*p->maxAmount) + L" đã đặt.").c_str(), MB_ICONINFORMATION);
    }
}

void CFinanceView::OpenPlannedLink()
{
    auto p = m_svc.Repo().GetPlanned(SelectedId());
    if (!p || p->link.empty())
        return;
    bool ok = false;
    m_svc.Core().Ui().RunGuarded(L"mở liên kết", [&] { ok = m_svc.Core().Entities().Open(p->link); });
    if (!ok)
        m_svc.Core().Ui().SetStatusText(L"Liên kết \"" + p->link + L"\" không khả dụng (module đích chưa bật hoặc mục đã xóa).");
}

void CFinanceView::EditSavings(bool create)
{
    SavingsPlan p;
    const int sel = m_savingsPlan.GetCurSel();
    if (!create) {
        if (sel < 0 || sel >= static_cast<int>(m_savingsPlans.size()))
            return;
        p = m_savingsPlans[static_cast<size_t>(sel)];
    }
    CSavingsDlg dlg(m_svc, p, this);
    dlg.DoModal();
}

void CFinanceView::DeleteSavings()
{
    const int sel = m_savingsPlan.GetCurSel();
    if (sel < 0 || sel >= static_cast<int>(m_savingsPlans.size()))
        return;
    const auto p = m_savingsPlans[static_cast<size_t>(sel)];
    if (AfxMessageBox((L"Xóa đường tích lũy \"" + p.name + L"\" cùng " + std::to_wstring(p.points.size()) +
                       L" điểm mốc?").c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa đường tích lũy", [&] { m_svc.DeleteSavingsPlan(p.id); });
}

void CFinanceView::ShowHistory()
{
    one::ChangeQuery q;
    q.moduleId = kModuleId;
    m_svc.Core().Ui().ShowHistory(L"Lịch sử — Tài chính", q, m_svc.HistoryDescriber());
}

// ===========================================================================
// Sổ tiết kiệm (ghi chép + thống kê)
// ===========================================================================

void CFinanceView::FillDeposits()
{
    const Date today = Date::Today();
    const int64_t keep = m_page == PageDeposits ? SelectedId() : 0;
    const auto all = m_svc.Deposits().List(true);
    m_deposits.SetRedraw(FALSE);
    m_deposits.DeleteAllItems();
    int64_t principal = 0, expected = 0, accrued = 0, closedInterest = 0;
    double rateWeighted = 0;
    std::map<std::wstring, int64_t> byPlace;
    std::wstring soon;
    int64_t soonDays = INT64_MAX;
    int row = 0;
    for (const auto& d : all) {
        const DepositCycle c = CurrentCycle(d, today);
        const int64_t exp = ExpectedInterest(d, today);
        const int64_t acc = AccruedInterest(d, today);
        m_deposits.InsertItem(row, d.name.c_str());
        m_deposits.SetItemData(row, static_cast<DWORD_PTR>(d.id));
        m_deposits.SetItemText(row, 1, d.place.c_str());
        m_deposits.SetItemText(row, 2, FormatMoney(c.principal).c_str());
        wchar_t rate[24];
        swprintf_s(rate, L"%g%%", d.rate);
        m_deposits.SetItemText(row, 3, rate);
        m_deposits.SetItemText(row, 4, d.kind == DepositKind::Term ? (std::to_wstring(d.termMonths) + L" tháng").c_str()
                                                                   : L"không kỳ hạn");
        m_deposits.SetItemText(row, 5, d.startDate.ToDisplay().c_str());
        m_deposits.SetItemText(row, 6, c.maturity.IsValid() ? c.maturity.ToDisplay().c_str() : L"");
        m_deposits.SetItemText(row, 7, (FormatMoney(exp) + (d.kind == DepositKind::Flexible ? L"/năm" : L"")).c_str());
        m_deposits.SetItemText(row, 8, FormatMoney(acc).c_str());
        std::wstring st;
        if (d.closed) {
            st = L"Đã tất toán " + d.closedDate.ToDisplay();
            closedInterest += d.actualInterest;
        } else {
            principal += c.principal;
            expected += exp;
            accrued += acc;
            rateWeighted += d.rate * static_cast<double>(c.principal);
            byPlace[d.place.empty() ? std::wstring(L"(chưa ghi nơi gửi)") : d.place] += c.principal;
            if (d.kind == DepositKind::Term) {
                const int64_t left = c.maturity.ToSerial() - today.ToSerial();
                if (c.matured)
                    st = L"Đã đáo hạn — chưa tất toán";
                else
                    st = L"còn " + std::to_wstring(left) + L" ngày" + (c.rolled ? L" · tái tục " + std::to_wstring(c.rolled) + L" lần" : L"");
                if (left >= 0 && left < soonDays) {
                    soonDays = left;
                    soon = d.name + L" (" + c.maturity.ToDisplay() + L")";
                }
            } else {
                st = L"đang gửi";
            }
        }
        m_deposits.SetItemText(row, 9, st.c_str());
        ++row;
    }
    SelectById(m_deposits, keep);
    m_deposits.SetRedraw(TRUE);

    std::wstring info;
    if (all.empty()) {
        info = L"Chưa có sổ tiết kiệm nào. Bấm \"+ Thêm sổ\" để ghi lại tiền đang gửi ở đâu, kỳ hạn, lãi suất — "
               L"OneSelf tính lãi dự kiến, ngày đáo hạn và nhắc trước khi đáo hạn (chỉ ghi chép, không kết nối ngân hàng).";
    } else {
        wchar_t avg[32];
        swprintf_s(avg, L"%.2f%%", principal ? rateWeighted / static_cast<double>(principal) : 0.0);
        info = L"Đang gửi: " + FormatMoney(principal) + L"  ·  lãi dự kiến (kỳ hiện tại): " + FormatMoney(expected) +
               L"  ·  lãi đã chạy tới hôm nay: " + FormatMoney(accrued) + L"  ·  lãi suất bình quân: " + avg +
               L"\r\nĐã nhận từ sổ đã tất toán: " + FormatMoney(closedInterest);
        if (!soon.empty())
            info += L"  ·  sắp đáo hạn: " + soon + L", còn " + std::to_wstring(soonDays) + L" ngày";
        info += L"\r\nTheo nơi gửi: ";
        bool first = true;
        for (const auto& kv : byPlace) {
            info += (first ? L"" : L"  ·  ") + kv.first + L" " + FormatMoney(kv.second);
            first = false;
        }
    }
    m_depositInfo.SetWindowTextW(info.c_str());
}

void CFinanceView::OnDepositCmd(UINT id)
{
    switch (id) {
    case ID_FIN_DEPOSIT_ADD: EditDeposit(true); break;
    case ID_FIN_DEPOSIT_EDIT: EditDeposit(false); break;
    case ID_FIN_DEPOSIT_DELETE: DeleteDeposit(); break;
    case ID_FIN_DEPOSIT_CLOSE: CloseDeposit(); break;
    default: break;
    }
    UpdateButtons();
}

void CFinanceView::EditDeposit(bool create)
{
    Deposit d;
    if (!create) {
        auto e = m_svc.Deposits().Get(SelectedId());
        if (!e)
            return;
        d = *e;
    } else {
        d.startDate = Date::Today();
        d.rate = 0;
    }
    CDepositDlg dlg(m_svc, d, this);
    if (dlg.DoModal() == IDOK) {
        Reload();
        SelectById(m_deposits, d.id);
    }
}

void CFinanceView::DeleteDeposit()
{
    auto d = m_svc.Deposits().Get(SelectedId());
    if (!d)
        return;
    if (AfxMessageBox((L"Xóa sổ \"" + d->name + L"\"? (Chỉ xóa ghi chép trong OneSelf.)").c_str(),
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa sổ tiết kiệm", [&] { m_svc.Deposits().Delete(d->id); });
    Reload();
}

void CFinanceView::CloseDeposit()
{
    auto d = m_svc.Deposits().Get(SelectedId());
    if (!d || d->closed)
        return;
    CDepositCloseDlg dlg(m_svc, *d, this);
    if (dlg.DoModal() == IDOK)
        Reload();
}

// ===========================================================================
// Thống kê thu/chi theo ngày / tuần / tháng / năm
// ===========================================================================

void CFinanceView::OnStatsPeriod()
{
    const int sel = m_statsPeriod.GetCurSel();
    if (sel < 0)
        return;
    m_statsKind = static_cast<one::PeriodKind>(sel);
    m_svc.Core().Ui().RunGuarded(L"tính thống kê", [&] { FillStats(); });
}

void CFinanceView::FillStats()
{
    if (!m_statsChart)
        return;
    const Date today = Date::Today();
    const auto txns = m_svc.Transactions(0, std::nullopt);
    int count = one::DefaultPeriodCount(m_statsKind);
    if (m_statsKind == one::PeriodKind::Year) {
        int firstYear = today.y;
        for (const auto& t : txns)
            if (t.date.IsValid())
                firstYear = (std::min)(firstYear, t.date.y);
        count = (std::max)(count, today.y - firstYear + 1);
    }
    m_statRows.clear();
    for (auto& r : one::RecentPeriods(m_statsKind, today, count))
        m_statRows.push_back({ r, 0, 0, {} });
    const int64_t first = m_statRows.front().range.from.ToSerial();
    for (const auto& t : txns) {
        if (t.kind == TxnKind::Transfer || !t.date.IsValid())
            continue;
        const int64_t s = t.date.ToSerial();
        if (s < first || s > m_statRows.back().range.to.ToSerial())
            continue;
        for (auto& row : m_statRows) {
            if (s < row.range.from.ToSerial() || s > row.range.to.ToSerial())
                continue;
            if (t.kind == TxnKind::Income) {
                row.income += t.amount;
            } else {
                row.expense += t.amount;
                row.byBudget[t.budgetItem] += t.amount;
            }
            break;
        }
    }

    // ---- biểu đồ: cột thu / chi + đường chênh lệch
    one::ChartModel model;
    model.title = std::wstring(L"Thu – chi (") + one::PeriodKindName(m_statsKind) + L")";
    model.xAxis = one::AxisKind::Category;
    model.yFormat = one::ValueFmt::MoneyVnd;
    one::ChartSeries inc{ L"Thu", kGreen, one::SeriesKind::Bar, {}, false, false };
    one::ChartSeries exp{ L"Chi", kRed, one::SeriesKind::Bar, {}, false, false };
    one::ChartSeries net{ L"Chênh lệch", kBlue, one::SeriesKind::Line, {}, false, true };
    bool any = false;
    int64_t sumIn = 0, sumOut = 0;
    for (size_t i = 0; i < m_statRows.size(); ++i) {
        const auto& r = m_statRows[i];
        const double x = static_cast<double>(i);
        inc.points.push_back({ x, static_cast<double>(r.income), r.range.label, false });
        exp.points.push_back({ x, static_cast<double>(r.expense), r.range.label, false });
        net.points.push_back({ x, static_cast<double>(r.income - r.expense), r.range.label, false });
        any = any || r.income || r.expense;
        sumIn += r.income;
        sumOut += r.expense;
    }
    if (any) {
        if (m_statsMode.GetCurSel() == 1) {
            model.series.push_back(std::move(inc));
            model.series.push_back(std::move(exp));
            model.series.push_back(std::move(net));
        } else {
            // Chỉ chi tiêu: trục tự co theo số chi lớn nhất nên những ngày tiêu ít vẫn nhìn rõ
            // (khoản thu lớn như lương không còn làm các cột chi bé tí). Đường nét đứt = mức chi trung bình mỗi kỳ.
            model.title = std::wstring(L"Chi tiêu (") + one::PeriodKindName(m_statsKind) + L")";
            model.yMin = 0;
            model.series.push_back(std::move(exp));
            const int64_t avg = m_statRows.empty() ? 0 : sumOut / static_cast<int64_t>(m_statRows.size());
            if (avg > 0)
                model.targets.push_back({ static_cast<double>(avg), L"Trung bình " + FormatMoney(avg), RGB(120, 124, 130) });
        }
    }
    m_statsChart->SetModel(model);

    // ---- bảng theo kỳ (mới nhất trước)
    const int keepSel = m_statsList.GetNextItem(-1, LVNI_SELECTED);
    m_statsList.SetRedraw(FALSE);
    m_statsList.DeleteAllItems();
    int row = 0;
    for (auto it = m_statRows.rbegin(); it != m_statRows.rend(); ++it, ++row) {
        m_statsList.InsertItem(row, it->range.title.c_str());
        m_statsList.SetItemData(row, static_cast<DWORD_PTR>(m_statRows.size() - 1 - row));
        m_statsList.SetItemText(row, 1, FormatMoney(it->income).c_str());
        m_statsList.SetItemText(row, 2, FormatMoney(it->expense).c_str());
        m_statsList.SetItemText(row, 3, FormatMoney(it->income - it->expense).c_str());
        std::wstring rate = L"—";
        if (it->income > 0) {
            wchar_t b[16];
            swprintf_s(b, L"%.0f%%", 100.0 * static_cast<double>(it->income - it->expense) / static_cast<double>(it->income));
            rate = b;
        }
        m_statsList.SetItemText(row, 4, rate.c_str());
    }
    const int sel = keepSel >= 0 && keepSel < m_statsList.GetItemCount() ? keepSel : 0;
    m_statsList.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    m_statsList.SetRedraw(TRUE);
    FillStatsBudget(sel);

    const size_t n = m_statRows.size();
    std::wstring info = L"Tổng " + std::to_wstring(n) + L" kỳ: thu " + FormatMoney(sumIn) + L" · chi " +
                        FormatMoney(sumOut) + L" · trung bình chi/kỳ " +
                        FormatMoney(n ? sumOut / static_cast<int64_t>(n) : 0);
    m_statsInfo.SetWindowTextW(info.c_str());
}

void CFinanceView::FillStatsBudget(int row)
{
    m_statsBudget.DeleteAllItems();
    if (row < 0 || row >= m_statsList.GetItemCount())
        return;
    const size_t idx = static_cast<size_t>(m_statsList.GetItemData(row));
    if (idx >= m_statRows.size())
        return;
    const StatRow& r = m_statRows[idx];
    std::vector<std::pair<int64_t, std::wstring>> rows;
    const auto budgets = m_svc.Budgets();
    for (const auto& kv : r.byBudget) {
        std::wstring name = L"(Không gắn khoản)";
        if (kv.first)
            for (const auto& b : budgets)
                if (b.id == *kv.first)
                    name = b.name;
        rows.push_back({ kv.second, name });
    }
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    int i = 0;
    for (const auto& x : rows) {
        m_statsBudget.InsertItem(i, x.second.c_str());
        m_statsBudget.SetItemText(i, 1, FormatMoney(x.first).c_str());
        wchar_t b[16];
        swprintf_s(b, L"%.0f%%", r.expense ? 100.0 * static_cast<double>(x.first) / static_cast<double>(r.expense) : 0.0);
        m_statsBudget.SetItemText(i, 2, b);
        ++i;
    }
    if (rows.empty())
        m_statsBudget.InsertItem(0, (L"Không có khoản chi trong " + r.range.title).c_str());
}

void CFinanceView::OnStatsSelect(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if ((nm->uChanged & LVIF_STATE) && (nm->uNewState & LVIS_SELECTED) && !(nm->uOldState & LVIS_SELECTED))
        FillStatsBudget(nm->iItem);
}

} // namespace finance
