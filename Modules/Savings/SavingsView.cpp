#include "pch.h"
#include "Modules/Savings/SavingsView.h"
#include "Modules/Savings/SavRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/FormDlg.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/MoneyEdit.h"
#include "Core/Sdk/Text.h"
#include <algorithm>
#include <map>

namespace savings {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(15, 118, 110);
const COLORREF kOrange = RGB(240, 150, 0);
const COLORREF kBlue = RGB(26, 115, 232);
const COLORREF kRed = RGB(217, 48, 37);
const COLORREF kGreen = RGB(30, 142, 62);
const int kPad = 8;
constexpr UINT WM_DEFERRED_REFRESH = WM_APP + 63;

using one::GetText;
using one::GetDtp;
using one::SetDtp;

// ---------------------------------------------------------------------------
// Thêm / sửa sổ gửi
// ---------------------------------------------------------------------------
class CDepositDlg : public one::CFormDlg {
public:
    // limit >= 0: số tiền gốc tối đa gửi được (số còn lại được chia cho Tiết kiệm); -1: không giới hạn (sổ cũ)
    CDepositDlg(CWnd* owner, Deposit d, int64_t limit = -1) : CFormDlg(owner), m_dep(std::move(d)), m_limit(limit) {}
    const Deposit& Result() const { return m_dep; }
    INT_PTR Run() { return one::RunTemplate(*this, m_dep.id ? L"Sửa sổ gửi" : L"Thêm sổ gửi tiết kiệm", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        {
            const std::wstring info = m_limit >= 0 ? L"Số tiền có thể gửi (đã chia cho Tiết kiệm): " + one::FormatMoney(m_limit) : std::wstring(L"Sổ cũ: không giới hạn số tiền gốc.");
            auto s = std::make_unique<CStatic>();
            s->Create(info.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH + m_gap;
        }
        Label(L"Tên sổ:");
        Edit(m_name, IDC_SV_NAME);
        Next();
        Label(L"Nơi gửi:");
        Edit(m_place, IDC_SV_PLACE);
        Next();
        Label(L"Loại:");
        Combo(m_kind, IDC_SV_KIND);
        Next();
        Label(L"Tiền gốc:");
        Edit(m_principal, IDC_SV_PRINCIPAL);
        one::AttachMoneyFormat(m_principal.GetSafeHwnd());
        Next();
        Label(L"Lãi suất (%/năm):");
        Edit(m_rate, IDC_SV_RATE);
        Next();
        Label(L"Kỳ hạn (tháng):");
        Edit(m_term, IDC_SV_TERM);
        Next();
        Label(L"Ngày gửi:");
        DateField(m_start, IDC_SV_START, S(140));
        Next();
        Label(L"Ghi chú:");
        Edit(m_note, IDC_SV_NOTE);
        Next();
        EndForm();

        m_kind.AddString(KindLabel(DepositKind::Term));
        m_kind.AddString(KindLabel(DepositKind::Flexible));
        m_kind.SetCurSel(m_dep.kind == DepositKind::Term ? 0 : 1);
        m_name.SetWindowTextW(m_dep.name.c_str());
        m_name.SetCueBanner(L"vd: Sổ 12 tháng Vietcombank");
        m_place.SetWindowTextW(m_dep.place.c_str());
        m_place.SetCueBanner(L"ngân hàng / app / nơi cất");
        if (m_dep.principal > 0)
            m_principal.SetWindowTextW(one::FormatMoney(m_dep.principal).c_str());
        wchar_t b[32];
        swprintf_s(b, L"%g", m_dep.rate);
        m_rate.SetWindowTextW(b);
        m_term.SetWindowTextW(std::to_wstring(m_dep.termMonths > 0 ? m_dep.termMonths : 6).c_str());
        one::SetDtp(m_start, m_dep.start.IsValid() ? m_dep.start : one::Date::Today());
        m_note.SetWindowTextW(m_dep.note.c_str());
        m_term.EnableWindow(m_dep.kind == DepositKind::Term);
        m_name.SetFocus();
        return FALSE;
    }

    afx_msg void OnKind() { m_term.EnableWindow(m_kind.GetCurSel() == 0); }

    void OnOK() override
    {
        Deposit d = m_dep;
        d.name = GetText(m_name);
        if (d.name.find_first_not_of(L" \t") == std::wstring::npos) {
            AfxMessageBox(L"Nhập tên sổ.", MB_ICONINFORMATION);
            m_name.SetFocus();
            return;
        }
        d.place = GetText(m_place);
        d.kind = m_kind.GetCurSel() == 0 ? DepositKind::Term : DepositKind::Flexible;
        auto amt = one::ParseMoney(GetText(m_principal));
        if (!amt || *amt <= 0) {
            AfxMessageBox(L"Tiền gốc chưa đúng. Ví dụ: 50000000, 50tr.", MB_ICONINFORMATION);
            m_principal.SetFocus();
            return;
        }
        if (m_limit >= 0 && *amt > m_limit) {
            AfxMessageBox((L"Số tiền gửi vượt số tiền được chia cho Tiết kiệm (còn " + one::FormatMoney(m_limit) + L").\nVào Chia tiêu dùng để chia thêm vào quỹ Tiết kiệm.").c_str(), MB_ICONINFORMATION);
            m_principal.SetFocus();
            return;
        }
        d.principal = *amt;
        std::wstring rate = GetText(m_rate);
        for (auto& c : rate)
            if (c == L',')
                c = L'.';
        wchar_t* end = nullptr;
        const double rv = wcstod(rate.c_str(), &end);
        if (rate.empty() || end == rate.c_str() || *end != L'\0' || rv < 0 || rv > 100) {
            AfxMessageBox(L"Lãi suất chưa đúng (0 đến 100 %/năm).", MB_ICONINFORMATION);
            m_rate.SetFocus();
            return;
        }
        d.rate = rv;
        if (d.kind == DepositKind::Term) {
            const std::wstring t = GetText(m_term);
            wchar_t* e2 = nullptr;
            const long months = wcstol(t.c_str(), &e2, 10);
            if (t.empty() || e2 == t.c_str() || *e2 != L'\0' || months < 1 || months > 600) {
                AfxMessageBox(L"Kỳ hạn phải là số tháng từ 1 đến 600.", MB_ICONINFORMATION);
                m_term.SetFocus();
                return;
            }
            d.termMonths = static_cast<int>(months);
        }
        d.start = GetDtp(m_start);
        d.note = GetText(m_note);
        m_dep = d;
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    Deposit       m_dep;
    int64_t       m_limit = -1;
    CEdit         m_name, m_place, m_principal, m_rate, m_term, m_note;
    CComboBox     m_kind;
    CDateTimeCtrl m_start;
};

BEGIN_MESSAGE_MAP(CDepositDlg, CDialog)
    ON_CBN_SELCHANGE(IDC_SV_KIND, &CDepositDlg::OnKind)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
// Tất toán sổ
// ---------------------------------------------------------------------------
class CCloseDlg : public one::CFormDlg {
public:
    CCloseDlg(CWnd* owner, const DepositRow& row) : CFormDlg(owner), m_row(row) { m_date = one::Date::Today(); m_interest = row.interest; }
    one::Date When() const { return m_date; }
    int64_t Interest() const { return m_interest; }
    INT_PTR Run() { return one::RunTemplate(*this, L"Tất toán sổ", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        {
            const std::wstring info = m_row.d.name + L"\nGốc " + one::FormatMoney(m_row.d.principal) + L" · lãi dự kiến " + one::FormatMoney(m_row.interest) +
                                      L"\nTiền gốc + lãi sẽ chuyển về quỹ \"Chờ chia\" (ghi thành một khoản thu bên Thu-Chi).";
            auto s = std::make_unique<CStatic>();
            s->Create(info.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 3), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH * 3 + m_gap;
        }
        Label(L"Ngày tất toán:");
        DateField(m_dtp, IDC_SV_CLOSED_DATE, S(140));
        Next();
        Label(L"Lãi thực nhận:");
        Edit(m_edit, IDC_SV_INTEREST);
        one::AttachMoneyFormat(m_edit.GetSafeHwnd());
        Next();
        EndForm();
        one::SetDtp(m_dtp, m_date);
        m_edit.SetWindowTextW(one::FormatMoney(m_interest).c_str());
        m_edit.SetFocus();
        m_edit.SetSel(0, -1);
        return FALSE;
    }
    void OnOK() override
    {
        auto v = one::ParseMoney(GetText(m_edit));
        if (!v || *v < 0) {
            AfxMessageBox(L"Lãi chưa đúng. Nhập 0 nếu không có lãi.", MB_ICONINFORMATION);
            m_edit.SetFocus();
            return;
        }
        m_interest = *v;
        m_date = GetDtp(m_dtp);
        CDialog::OnOK();
    }

private:
    DepositRow    m_row;
    one::Date     m_date;
    int64_t       m_interest = 0;
    CDateTimeCtrl m_dtp;
    CEdit         m_edit;
};

std::wstring DepStatus(const DepositRow& r)
{
    if (r.d.closed)
        return L"Đã tất toán" + (r.d.closedDate ? L" " + r.d.closedDate->ToDisplay() : std::wstring());
    if (!r.maturity)
        return L"Không kỳ hạn";
    if (r.daysToMaturity < 0)
        return L"Đã đáo hạn " + std::to_wstring(-r.daysToMaturity) + L" ngày — tất toán đi";
    if (r.daysToMaturity == 0)
        return L"Đáo hạn hôm nay";
    return L"Còn " + std::to_wstring(r.daysToMaturity) + L" ngày";
}

} // namespace

// ===========================================================================
// Trang thống kê
// ===========================================================================
BEGIN_MESSAGE_MAP(CSavStatsPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

BOOL CSavStatsPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!CWnd::Create(cls, L"", WS_CHILD | WS_VSCROLL, CRect(), parent, id))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_body.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 85 / 100;
    m_small.CreateFontIndirectW(&lf);
    lf = ncm.lfMessageFont;
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    m_big.CreateFontIndirectW(&lf);
    return TRUE;
}

void CSavStatsPanel::SetData(Data d)
{
    m_data = std::move(d);
    m_scroll = 0;
    UpdateScroll();
    Invalidate();
}

int CSavStatsPanel::Draw(CDC& dc, int width, bool measure)
{
    const int left = 14;
    int y = 10 - m_scroll;
    dc.SetBkMode(TRANSPARENT);
    auto text = [&](CFont& f, COLORREF c, const std::wstring& s, int x, int yy, int w = 3000, UINT fmt = DT_LEFT) {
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
    const int lineH = text(m_body, kText, L"Ág", 0, -1000);
    const int smallH = text(m_small, kMuted, L"Ág", 0, -1000);
    const int innerW = (std::max)(300, width - 2 * left);

    y += text(m_big, kAccentDark, L"Thống kê tiết kiệm", left, y) + 10;

    // ---- Thẻ số liệu
    struct Kpi {
        std::wstring title, value, sub;
        COLORREF     accent;
    };
    const Totals& t = m_data.totals;
    std::vector<Kpi> kpis;
    kpis.push_back({ L"Tổng đang để dành", one::FormatMoney(t.Total()), L"sổ gửi + quỹ tiết kiệm", kAccentDark });
    kpis.push_back({ L"Gốc trong sổ gửi", one::FormatMoney(t.depositsPrincipal), std::to_wstring(t.openDeposits) + L" sổ đang gửi", kBlue });
    kpis.push_back({ L"Lãi dự kiến", one::FormatMoney(t.interestExpected), L"của các sổ đang gửi", kGreen });
    {
        wchar_t b[48];
        swprintf_s(b, L"%.2f%%/năm", m_data.avgRate);
        kpis.push_back({ L"Lãi suất bình quân", b, L"tính theo tiền gốc", kOrange });
    }
    kpis.push_back({ L"Còn có thể gửi sổ", one::FormatMoney(t.fromBudget), L"đã chia cho quỹ Tiết kiệm", RGB(128, 134, 139) });
    const int gap = 12, cardH = lineH * 3 + 26;
    const int perRow = (std::max)(1, (innerW + gap) / (210 + gap));
    const int cardW = (std::min)(260, (innerW - (perRow - 1) * gap) / perRow);
    for (size_t i = 0; i < kpis.size(); ++i) {
        const int col = static_cast<int>(i) % perRow, row = static_cast<int>(i) / perRow;
        const int x = left + col * (cardW + gap), yy = y + row * (cardH + gap);
        if (!measure) {
            dc.FillSolidRect(x, yy, cardW, cardH, RGB(246, 248, 250));
            dc.FillSolidRect(x, yy, 4, cardH, kpis[i].accent);
        }
        text(m_small, kMuted, kpis[i].title, x + 14, yy + 8, cardW - 20);
        text(m_bold, kText, kpis[i].value, x + 14, yy + 10 + smallH, cardW - 20);
        text(m_small, kMuted, kpis[i].sub, x + 14, yy + cardH - smallH - 8, cardW - 20);
    }
    y += ((static_cast<int>(kpis.size()) + perRow - 1) / perRow) * (cardH + gap) + 8;

    auto hbars = [&](const std::wstring& title, std::vector<std::pair<std::wstring, int64_t>> items, COLORREF color) {
        y += text(m_bold, kText, title, left, y) + 8;
        if (items.empty()) {
            y += text(m_body, kMuted, L"Chưa có dữ liệu.", left, y) + 14;
            return;
        }
        std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        if (items.size() > 10)
            items.resize(10);
        const int labelW = (std::min)(220, innerW / 3), valueW = 130;
        const int barMax = (std::max)(60, innerW - labelW - valueW - 16);
        const int64_t top = (std::max)(static_cast<int64_t>(1), items.front().second);
        for (const auto& it : items) {
            text(m_body, kText, it.first, left, y, labelW);
            const int bw = static_cast<int>(static_cast<double>(barMax) * static_cast<double>(it.second) / static_cast<double>(top));
            if (!measure) {
                dc.FillSolidRect(left + labelW + 8, y + 3, barMax, lineH - 6, RGB(236, 238, 241));
                dc.FillSolidRect(left + labelW + 8, y + 3, (std::max)(2, bw), lineH - 6, color);
            }
            text(m_body, kMuted, one::FormatMoneyShort(it.second), left + labelW + 16 + barMax, y, valueW);
            y += lineH + 6;
        }
        y += 12;
    };

    {
        std::vector<std::pair<std::wstring, int64_t>> items;
        for (const auto& r : m_data.open)
            items.push_back({ r.d.name, r.d.principal });
        hbars(L"Tiền gốc theo sổ", items, kBlue);
    }

    // ---- Đáo hạn 12 tháng tới (cột đứng)
    {
        y += text(m_bold, kText, L"Tiền đáo hạn 12 tháng tới (gốc + lãi dự kiến)", left, y) + 8;
        const one::Date today = one::Date::Today();
        std::vector<int64_t> sums(12, 0);
        bool any = false;
        for (const auto& r : m_data.open) {
            if (!r.maturity)
                continue;
            const int idx = (r.maturity->y - today.y) * 12 + (r.maturity->m - today.m);
            if (idx < 0)
                sums[0] += r.d.principal + r.interest;   // đã quá hạn: tính vào tháng này
            else if (idx < 12)
                sums[static_cast<size_t>(idx)] += r.d.principal + r.interest;
            else
                continue;
            any = true;
        }
        if (!any) {
            y += text(m_body, kMuted, L"Không có sổ nào đáo hạn trong 12 tháng tới.", left, y) + 14;
        } else {
            const int chartH = 150, colGap = 6;
            const int colW = (std::max)(18, (innerW - 11 * colGap) / 12);
            int64_t top = 1;
            for (int64_t v : sums)
                top = (std::max)(top, v);
            for (int i = 0; i < 12; ++i) {
                const int x = left + i * (colW + colGap);
                const int h = static_cast<int>(static_cast<double>(chartH) * static_cast<double>(sums[static_cast<size_t>(i)]) / static_cast<double>(top));
                if (!measure) {
                    dc.FillSolidRect(x, y + chartH - (std::max)(sums[static_cast<size_t>(i)] > 0 ? 2 : 0, h), colW, (std::max)(sums[static_cast<size_t>(i)] > 0 ? 2 : 0, h), i == 0 ? kOrange : kAccentDark);
                }
                if (sums[static_cast<size_t>(i)] > 0)
                    text(m_small, kMuted, one::FormatMoneyShort(sums[static_cast<size_t>(i)]), x - 4, y + chartH - h - smallH - 2, colW + 8, DT_CENTER);
                const one::Date mo = today.FirstOfMonth().AddMonths(i);
                wchar_t b[16];
                swprintf_s(b, L"%02d/%02d", mo.m, mo.y % 100);
                text(m_small, kMuted, b, x - 4, y + chartH + 4, colW + 8, DT_CENTER);
            }
            y += chartH + smallH + 18;
        }
        y += 8;
    }

    {
        std::map<std::wstring, int64_t> byPlace;
        for (const auto& r : m_data.open)
            byPlace[r.d.place.empty() ? L"(chưa ghi nơi gửi)" : r.d.place] += r.d.principal;
        std::vector<std::pair<std::wstring, int64_t>> items(byPlace.begin(), byPlace.end());
        hbars(L"Tiền gốc theo nơi gửi", items, kOrange);
    }
    return y + m_scroll + 16;
}

void CSavStatsPanel::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    m_height = Draw(dc, rc.Width(), true);
    m_scroll = (std::max)(0, (std::min)(m_scroll, m_height - rc.Height()));
    SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, (std::max)(0, m_height), static_cast<UINT>(rc.Height()), m_scroll };
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CSavStatsPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    Draw(dc, rc.Width(), false);
}

void CSavStatsPanel::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate();
}

void CSavStatsPanel::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*)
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

BOOL CSavStatsPanel::OnMouseWheel(UINT, short zDelta, CPoint)
{
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    return TRUE;
}

// ===========================================================================
// Màn hình chính
// ===========================================================================
BEGIN_MESSAGE_MAP(CSavingsView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DEFERRED_REFRESH, &CSavingsView::OnDeferredRefresh)
    ON_COMMAND(IDC_SV_PAGE_DEPOSITS, &CSavingsView::OnPageDeposits)
    ON_COMMAND(IDC_SV_PAGE_STATS, &CSavingsView::OnPageStats)
    ON_COMMAND(ID_SV_DEP_ADD, &CSavingsView::OnDepAdd)
    ON_COMMAND(ID_SV_DEP_EDIT, &CSavingsView::OnDepEdit)
    ON_COMMAND(ID_SV_DEP_DELETE, &CSavingsView::OnDepDelete)
    ON_COMMAND(ID_SV_DEP_CLOSE, &CSavingsView::OnDepClose)
    ON_COMMAND(ID_SV_IMPORT_OLD, &CSavingsView::OnImportOld)
    ON_NOTIFY(NM_DBLCLK, IDC_SV_DEPOSITS, &CSavingsView::OnDepDblClk)
END_MESSAGE_MAP()

CSavingsView::CSavingsView(SavingsRepository& repo) : m_repo(repo)
{
}

CSavingsView::~CSavingsView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CSavingsView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CSavingsView::CreateView(CWnd* parent, const one::ViewRequest&)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_font.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 15 / 10;
    m_title.CreateFontIndirectW(&lf);

    auto label = [&](CStatic& s, const wchar_t* t, UINT id, CFont* f) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(), this, id);
        s.SetFont(f);
    };
    AddButton(IDC_SV_PAGE_DEPOSITS, L"Sổ gửi", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    AddButton(IDC_SV_PAGE_STATS, L"Thống kê", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_SV_DEP_ADD, L"+ Thêm sổ", BS_DEFPUSHBUTTON);
    AddButton(ID_SV_DEP_EDIT, L"Sửa...");
    AddButton(ID_SV_DEP_DELETE, L"Xóa");
    AddButton(ID_SV_DEP_CLOSE, L"Tất toán...");
    AddButton(ID_SV_IMPORT_OLD, L"Nhập từ Tài chính cũ");
    label(m_summary, L"", IDC_SV_SUMMARY, &m_bold);
    label(m_summary2, L"", IDC_SV_SUMMARY + 100, &m_font);

    m_deps.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER, CRect(), this, IDC_SV_DEPOSITS);
    m_deps.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_deps.SetFont(&m_font);
    m_deps.InsertColumn(0, L"Sổ", LVCFMT_LEFT, 190);
    m_deps.InsertColumn(1, L"Nơi gửi", LVCFMT_LEFT, 150);
    m_deps.InsertColumn(2, L"Tiền gốc", LVCFMT_RIGHT, 125);
    m_deps.InsertColumn(3, L"Lãi %/năm", LVCFMT_RIGHT, 85);
    m_deps.InsertColumn(4, L"Kỳ hạn", LVCFMT_LEFT, 100);
    m_deps.InsertColumn(5, L"Ngày gửi", LVCFMT_LEFT, 100);
    m_deps.InsertColumn(6, L"Đáo hạn", LVCFMT_LEFT, 100);
    m_deps.InsertColumn(7, L"Lãi cuối kỳ (dự kiến)", LVCFMT_RIGHT, 150);
    m_deps.InsertColumn(8, L"Lãi đến nay", LVCFMT_RIGHT, 120);
    m_deps.InsertColumn(9, L"Trạng thái", LVCFMT_LEFT, 230);
    m_stats.Create(this, IDC_SV_STATS);

    SetPage(0);
    m_sub = m_repo.Core().Events().Subscribe("savings.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    // Số tiền chuyển vào quỹ tiết kiệm đổi (Chia tiêu dùng) thì làm mới tổng.
    return TRUE;
}

LRESULT CSavingsView::OnDeferredRefresh(WPARAM, LPARAM)
{
    Refresh();
    return 0;
}

void CSavingsView::SetPage(int page)
{
    m_page = page;
    static_cast<CButton*>(GetDlgItem(IDC_SV_PAGE_DEPOSITS))->SetCheck(page == 0 ? BST_CHECKED : BST_UNCHECKED);
    static_cast<CButton*>(GetDlgItem(IDC_SV_PAGE_STATS))->SetCheck(page == 1 ? BST_CHECKED : BST_UNCHECKED);
    for (UINT id : { ID_SV_DEP_ADD, ID_SV_DEP_EDIT, ID_SV_DEP_DELETE, ID_SV_DEP_CLOSE })
        GetDlgItem(id)->ShowWindow(page == 0 ? SW_SHOW : SW_HIDE);
    m_deps.ShowWindow(page == 0 ? SW_SHOW : SW_HIDE);
    m_stats.ShowWindow(page == 1 ? SW_SHOW : SW_HIDE);
    Layout();
    Refresh();
}

void CSavingsView::OnPageDeposits() { SetPage(0); }
void CSavingsView::OnPageStats() { SetPage(1); }

void CSavingsView::Layout()
{
    if (!m_deps.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&m_title);
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_font);
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    m_headerH = 10 + titleH + 2 + lineH + 14;
    auto txtW = [&](const wchar_t* t) { return static_cast<int>(dc.GetTextExtent(t).cx); };
    auto place = [&](CWnd& w, int l, int t, int wd, int h) { w.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };

    int y = m_headerH + kPad;
    place(m_summary, kPad, y, rc.Width() - 2 * kPad, lineH + 8);
    y += lineH + 8;
    place(m_summary2, kPad, y, rc.Width() - 2 * kPad, lineH + 6);
    y += lineH + 10;

    int x = kPad;
    auto putBtn = [&](UINT id) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int bw = txtW(t) + 28;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 4;
    };
    putBtn(IDC_SV_PAGE_DEPOSITS);
    putBtn(IDC_SV_PAGE_STATS);
    x += 16;
    if (m_page == 0) {
        for (UINT id : { ID_SV_DEP_ADD, ID_SV_DEP_EDIT, ID_SV_DEP_DELETE, ID_SV_DEP_CLOSE })
            putBtn(id);
        x += 12;
    }
    putBtn(ID_SV_IMPORT_OLD);
    y += btnH + 8;

    const int remain = rc.bottom - kPad - y;
    place(m_deps, kPad, y, rc.Width() - 2 * kPad, remain);
    place(m_stats, kPad, y, rc.Width() - 2 * kPad, remain);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CSavingsView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

int64_t CSavingsView::SelectedDeposit()
{
    const int sel = m_deps.GetNextItem(-1, LVNI_SELECTED);
    return sel < 0 ? 0 : static_cast<int64_t>(m_deps.GetItemData(sel));
}

void CSavingsView::Refresh()
{
    if (!m_deps.GetSafeHwnd())
        return;
    m_repo.Core().Ui().RunGuarded(L"tải tiết kiệm", [&] {
        const int64_t keepDep = SelectedDeposit();
        m_depRows = m_repo.Deposits(false);
        m_deps.SetRedraw(FALSE);
        m_deps.DeleteAllItems();
        int row = 0;
        for (const auto& r : m_depRows) {
            const Deposit& d = r.d;
            m_deps.InsertItem(row, d.name.c_str());
            m_deps.SetItemData(row, static_cast<DWORD_PTR>(d.id));
            m_deps.SetItemText(row, 1, d.place.c_str());
            m_deps.SetItemText(row, 2, one::FormatMoney(d.principal).c_str());
            wchar_t b[32];
            swprintf_s(b, L"%g%%", d.rate);
            m_deps.SetItemText(row, 3, b);
            m_deps.SetItemText(row, 4, d.kind == DepositKind::Term ? (std::to_wstring(d.termMonths) + L" tháng").c_str() : L"Không kỳ hạn");
            m_deps.SetItemText(row, 5, d.start.ToDisplay().c_str());
            m_deps.SetItemText(row, 6, r.maturity ? r.maturity->ToDisplay().c_str() : L"");
            m_deps.SetItemText(row, 7, one::FormatMoney(r.interest).c_str());
            m_deps.SetItemText(row, 8, one::FormatMoney(r.accrued).c_str());
            m_deps.SetItemText(row, 9, DepStatus(r).c_str());
            if (d.id == keepDep)
                m_deps.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ++row;
        }
        if (keepDep == 0 && row > 0)
            m_deps.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_deps.SetRedraw(TRUE);

        const Totals t = m_repo.Summarize();
        m_summary.SetWindowTextW((L"Tổng đang để dành: " + one::FormatMoney(t.Total()) + L"   ·   Trong sổ gửi: " + one::FormatMoney(t.depositsPrincipal) + L" (" +
                                  std::to_wstring(t.openDeposits) + L" sổ)   ·   Còn có thể gửi sổ: " + one::FormatMoney(t.fromBudget)).c_str());
        std::wstring s2;
        if (t.matured)
            s2 += std::to_wstring(t.matured) + L" sổ đã đáo hạn, chưa tất toán";
        if (t.dueSoon)
            s2 += (s2.empty() ? L"" : L"  ·  ") + std::to_wstring(t.dueSoon) + L" sổ đáo hạn trong 30 ngày tới";
        if (!s2.empty())
            s2 += L"  ·  ";
        s2 += L"Lãi dự kiến của các sổ đang gửi: " + one::FormatMoney(t.interestExpected);
        if (m_depRows.empty() && m_repo.HasLegacyData())
            s2 = L"Có sổ tiết kiệm cũ bên Tài chính: bấm \"Nhập từ Tài chính cũ\" để chuyển sang đây.";
        m_summary2.SetWindowTextW(s2.c_str());
        GetDlgItem(ID_SV_IMPORT_OLD)->EnableWindow(m_repo.HasLegacyData());

        CSavStatsPanel::Data sd;
        sd.totals = t;
        double weighted = 0;
        int64_t sumP = 0;
        for (const auto& r : m_depRows)
            if (!r.d.closed) {
                sd.open.push_back(r);
                weighted += r.d.rate * static_cast<double>(r.d.principal);
                sumP += r.d.principal;
            }
        sd.avgRate = sumP > 0 ? weighted / static_cast<double>(sumP) : 0;
        m_stats.SetData(std::move(sd));
    });
    Invalidate(FALSE);
}

void CSavingsView::OnDepDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    OnDepEdit();
}

void CSavingsView::OnDepAdd()
{
    Deposit d;
    d.start = one::Date::Today();
    const int64_t avail = m_repo.AvailableToDeposit();
    if (avail <= 0) {
        AfxMessageBox(L"Chưa có tiền được chia cho Tiết kiệm nên chưa tạo được sổ gửi.\nVào Chia tiêu dùng, chia tiền vào quỹ loại Tiết kiệm, rồi quay lại.", MB_ICONINFORMATION);
        return;
    }
    CDepositDlg dlg(this, d, avail);
    if (dlg.Run() != IDOK)
        return;
    Deposit nd = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"thêm sổ gửi", [&] { m_repo.SaveDeposit(nd); });
}

void CSavingsView::OnDepEdit()
{
    const int64_t id = SelectedDeposit();
    auto row = id ? m_repo.GetDeposit(id) : std::nullopt;
    if (!row)
        return;
    if (row->d.closed) {
        AfxMessageBox(L"Sổ đã tất toán nên không sửa được.", MB_ICONINFORMATION);
        return;
    }
    CDepositDlg dlg(this, row->d, row->d.funded ? m_repo.AvailableToDeposit() + row->d.principal : -1);
    if (dlg.Run() != IDOK)
        return;
    Deposit nd = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"lưu sổ gửi", [&] { m_repo.SaveDeposit(nd); });
}

void CSavingsView::OnDepDelete()
{
    const int64_t id = SelectedDeposit();
    auto row = id ? m_repo.GetDeposit(id) : std::nullopt;
    if (!row)
        return;
    const std::wstring q = L"Xóa sổ \"" + row->d.name + L" · " + one::FormatMoney(row->d.principal) + L"\"?\nViệc này không thể hoàn tác.";
    if (AfxMessageBox(q.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa sổ gửi", [&] { m_repo.DeleteDeposit(id); });
}

void CSavingsView::OnDepClose()
{
    const int64_t id = SelectedDeposit();
    auto row = id ? m_repo.GetDeposit(id) : std::nullopt;
    if (!row)
        return;
    if (row->d.closed) {
        AfxMessageBox(L"Sổ này đã tất toán rồi.", MB_ICONINFORMATION);
        return;
    }
    CCloseDlg dlg(this, *row);
    if (dlg.Run() != IDOK)
        return;
    const one::Date when = dlg.When();
    const int64_t interest = dlg.Interest();
    m_repo.Core().Ui().RunGuarded(L"tất toán sổ", [&] { m_repo.CloseDeposit(id, when, interest); });
}

void CSavingsView::OnImportOld()
{
    if (AfxMessageBox(L"Nhập sổ tiết kiệm cũ từ module Tài chính sang đây?\nDữ liệu bên Tài chính được giữ nguyên; sổ nào đã nhập rồi sẽ được bỏ qua.",
                      MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    int n = 0;
    if (m_repo.Core().Ui().RunGuarded(L"nhập sổ tiết kiệm cũ", [&] { n = m_repo.ImportFromFinance(); }))
        m_repo.Core().Ui().SetStatusText(L"Đã nhập " + std::to_wstring(n) + L" sổ gửi từ Tài chính.");
}

BOOL CSavingsView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && ::GetFocus() == m_deps.GetSafeHwnd()) {
        OnDepDelete();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CSavingsView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    int y = 10;
    CFont* old = dc.SelectObject(&m_title);
    dc.SetTextColor(kAccentDark);
    const wchar_t* title = L"🐖  Tiết kiệm";
    dc.TextOutW(kPad + 4, y, title, static_cast<int>(wcslen(title)));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const wchar_t* tag = L"Sổ gửi tiết kiệm ngân hàng: kỳ hạn, lãi, đáo hạn, nhắc nhở. Cộng thêm số đã chuyển vào các quỹ Tiết kiệm của Chia tiêu dùng.";
    dc.TextOutW(kPad + 4, y, tag, static_cast<int>(wcslen(tag)));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CSavingsView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd) {
            const UINT id = static_cast<UINT>(pWnd->GetDlgCtrlID());
            if (id == IDC_SV_SUMMARY)
                c = kAccentDark;
            else if (id == IDC_SV_SUMMARY + 100)
                c = kMuted;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace savings
