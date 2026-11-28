#include "pch.h"
#include "Modules/Budget/BudgetView.h"
#include "Modules/Budget/BudgetRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace budget {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(2, 119, 189);
const COLORREF kOk = RGB(30, 142, 62);
const COLORREF kWarn = RGB(240, 150, 0);
const COLORREF kOver = RGB(217, 48, 37);
const int kPad = 8;
constexpr UINT WM_DEFERRED_REFRESH = WM_APP + 62;

COLORREF LevelColor(Level l) { return l == Level::Over ? kOver : (l == Level::Warn ? kWarn : kOk); }

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

// Dựng hộp thoại modal từ mẫu rỗng trong bộ nhớ (control tạo trong OnInitDialog).
INT_PTR RunTemplate(CDialog& dlg, const wchar_t* title, CWnd* owner)
{
    std::vector<WORD> t;
    auto put = [&](WORD w) { t.push_back(w); };
    auto put32 = [&](DWORD d) { put(LOWORD(d)); put(HIWORD(d)); };
    put32(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER);
    put32(0);
    put(0);
    put(0); put(0); put(100); put(60);
    put(0); put(0);
    for (const wchar_t* p = title; ; ++p) {
        put(static_cast<WORD>(*p));
        if (!*p)
            break;
    }
    put(9);
    for (const wchar_t* p = L"Segoe UI"; ; ++p) {
        put(static_cast<WORD>(*p));
        if (!*p)
            break;
    }
    HGLOBAL h = ::GlobalAlloc(GMEM_FIXED, t.size() * sizeof(WORD));   // GMEM_FIXED: MFC đọc bằng LockResource
    if (!h)
        return -1;
    memcpy(h, t.data(), t.size() * sizeof(WORD));
    if (!dlg.InitModalIndirect(h, owner)) {
        ::GlobalFree(h);
        return -1;
    }
    const INT_PTR r = dlg.DoModal();
    ::GlobalFree(h);
    return r;
}

// Khung chung cho hộp thoại nhập: nhãn bên trái, control bên phải, nút Lưu / Hủy dưới cùng.
class CFormDlg : public CDialog {
protected:
    CFormDlg(CWnd* owner) : CDialog(), m_owner(owner) {}

    void BeginForm()
    {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        m_font.CreateFontIndirectW(&lf);
        CClientDC dc(this);
        m_dpi = dc.GetDeviceCaps(LOGPIXELSX);
        m_lx = S(16);
        m_lw = S(130);
        m_ex = m_lx + m_lw + S(8);
        m_ew = S(300);
        m_rowH = S(26);
        m_gap = S(12);
        m_y = S(16);
    }
    int S(int v) const { return ::MulDiv(v, m_dpi, 96); }

    void Label(const wchar_t* text)
    {
        auto s = std::make_unique<CStatic>();
        s->Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(m_lx, m_y, m_lx + m_lw, m_y + m_rowH), this);
        s->SetFont(&m_font);
        m_labels.push_back(std::move(s));
    }
    void Edit(CEdit& e, UINT id)
    {
        e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(m_ex, m_y, m_ex + m_ew, m_y + m_rowH), this, id);
        e.SetFont(&m_font);
    }
    void Combo(CComboBox& c, UINT id, DWORD style = CBS_DROPDOWNLIST)
    {
        c.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | style, CRect(m_ex, m_y, m_ex + m_ew, m_y + S(260)), this, id);
        c.SetFont(&m_font);
    }
    void Date(CDateTimeCtrl& d, UINT id, int width = 0)
    {
        d.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(m_ex, m_y, m_ex + (width ? width : m_ew), m_y + m_rowH), this, id);
        d.SetFont(&m_font);
        d.SetFormat(L"dd/MM/yyyy");
    }
    void Next() { m_y += m_rowH + m_gap; }
    void EndForm()
    {
        m_y += S(6);
        const int bw = S(96), bh = S(32);
        m_ok.Create(L"Lưu", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(m_ex + m_ew - 2 * bw - S(8), m_y, m_ex + m_ew - bw - S(8), m_y + bh), this, IDOK);
        m_cancel.Create(L"Hủy", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(m_ex + m_ew - bw, m_y, m_ex + m_ew, m_y + bh), this, IDCANCEL);
        m_ok.SetFont(&m_font);
        m_cancel.SetFont(&m_font);
        m_y += bh + S(16);
        CRect wr(0, 0, m_ex + m_ew + S(16), m_y);
        ::AdjustWindowRectEx(&wr, GetStyle(), FALSE, GetExStyle());
        SetWindowPos(nullptr, 0, 0, wr.Width(), wr.Height(), SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow(m_owner);
    }

    CWnd*   m_owner;
    CFont   m_font;
    int     m_dpi = 96, m_lx = 0, m_lw = 0, m_ex = 0, m_ew = 0, m_rowH = 0, m_gap = 0, m_y = 0;
    CButton m_ok, m_cancel;
    std::vector<std::unique_ptr<CStatic>> m_labels;
};


// ---------------------------------------------------------------------------
// Đặt / sửa một hạn mức
// ---------------------------------------------------------------------------
class CLimitDlg : public CFormDlg {
public:
    CLimitDlg(CWnd* owner, BudgetRepository& repo, Limit l) : CFormDlg(owner), m_repo(repo), m_limit(std::move(l)) {}
    const Limit& Result() const { return m_limit; }
    INT_PTR Run() { return RunTemplate(*this, m_limit.id ? L"Sửa hạn mức" : L"Đặt hạn mức", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        Label(L"Hạng mục:");
        Combo(m_item, IDC_BG_ITEM);
        Next();
        Label(L"Hạn mức mỗi tháng:");
        Edit(m_amount, IDC_BG_AMOUNT);
        Next();
        Label(L"Nhắc khi dùng tới (%):");
        Edit(m_alert, IDC_BG_ALERT);
        Next();
        {
            auto s = std::make_unique<CStatic>();
            s->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH), this, IDC_BG_HINT);
            s->SetFont(&m_font);
            m_hint = s.get();
            m_labels.push_back(std::move(s));
            m_y += m_rowH + m_gap;
        }
        EndForm();

        const auto limits = m_repo.Limits();
        auto taken = [&](const std::wstring& uid) {
            for (const auto& l : limits)
                if (l.itemUid == uid && l.id != m_limit.id)
                    return true;
            return false;
        };
        if (!taken(L"")) {
            m_uids.push_back(L"");
            m_item.AddString(L"Tổng chi tiêu cả tháng");
        }
        for (const auto& c : m_repo.Categories()) {
            if (taken(c.uid))
                continue;
            m_uids.push_back(c.uid);
            m_item.AddString(c.name.c_str());
        }
        int sel = 0;
        for (size_t i = 0; i < m_uids.size(); ++i)
            if (m_uids[i] == m_limit.itemUid)
                sel = static_cast<int>(i);
        m_item.SetCurSel(sel);
        if (m_limit.id)
            m_item.EnableWindow(FALSE);
        if (m_limit.amount > 0)
            m_amount.SetWindowTextW(std::to_wstring(m_limit.amount).c_str());
        m_amount.SetCueBanner(L"vd: 3000000, 3tr, 500k");
        m_alert.SetWindowTextW(std::to_wstring(m_limit.alertPct).c_str());
        UpdateHint(m_limit.amount <= 0);
        m_amount.SetFocus();
        return FALSE;
    }

    void UpdateHint(bool prefill)
    {
        const int sel = m_item.GetCurSel();
        if (sel < 0 || sel >= static_cast<int>(m_uids.size()))
            return;
        const int64_t avg = m_repo.AverageSpent(m_uids[static_cast<size_t>(sel)], 3);
        m_hint->SetWindowTextW(avg > 0 ? (L"Trung bình 3 tháng gần đây bạn chi: " + one::FormatMoney(avg)).c_str()
                                       : L"Chưa có số liệu chi tiêu những tháng trước.");
        if (prefill && avg > 0) {
            const int64_t round = ((avg + 9999) / 10000) * 10000;   // làm tròn lên chục nghìn
            m_amount.SetWindowTextW(std::to_wstring(round).c_str());
            m_amount.SetSel(0, -1);
        }
    }

    afx_msg void OnItemChanged() { UpdateHint(true); }

    void OnOK() override
    {
        auto amt = one::ParseMoney(GetText(m_amount));
        if (!amt || *amt <= 0) {
            AfxMessageBox(L"Hạn mức chưa đúng. Ví dụ: 3000000, 3tr, 500k.", MB_ICONINFORMATION);
            m_amount.SetFocus();
            return;
        }
        const std::wstring a = GetText(m_alert);
        wchar_t* end = nullptr;
        const long pct = wcstol(a.c_str(), &end, 10);
        if (a.empty() || end == a.c_str() || *end != L'\0' || pct < 1 || pct > 100) {
            AfxMessageBox(L"Ngưỡng nhắc phải là số từ 1 đến 100.", MB_ICONINFORMATION);
            m_alert.SetFocus();
            return;
        }
        const int sel = m_item.GetCurSel();
        if (sel < 0 || sel >= static_cast<int>(m_uids.size())) {
            AfxMessageBox(L"Chọn hạng mục.", MB_ICONINFORMATION);
            return;
        }
        m_limit.itemUid = m_uids[static_cast<size_t>(sel)];
        m_limit.amount = *amt;
        m_limit.alertPct = static_cast<int>(pct);
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    BudgetRepository&         m_repo;
    Limit                     m_limit;
    std::vector<std::wstring> m_uids;
    CComboBox                 m_item;
    CEdit                     m_amount, m_alert;
    CStatic*                  m_hint = nullptr;
};

BEGIN_MESSAGE_MAP(CLimitDlg, CDialog)
    ON_CBN_SELCHANGE(IDC_BG_ITEM, &CLimitDlg::OnItemChanged)
END_MESSAGE_MAP()

std::wstring MonthTitle(const one::Date& m)
{
    return L"Tháng " + std::to_wstring(m.m) + L"/" + std::to_wstring(m.y);
}

std::wstring StatusText(const LimitRow& r)
{
    switch (r.level) {
    case Level::Over: return L"Đã vượt " + one::FormatMoney(-r.remaining);
    case Level::Warn: return L"Gần chạm hạn mức";
    default:          return L"Ổn";
    }
}

} // namespace

BEGIN_MESSAGE_MAP(CBudgetView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DEFERRED_REFRESH, &CBudgetView::OnDeferredRefresh)
    ON_COMMAND(ID_BG_ADD, &CBudgetView::OnAdd)
    ON_COMMAND(ID_BG_EDIT, &CBudgetView::OnEdit)
    ON_COMMAND(ID_BG_DELETE, &CBudgetView::OnDelete)
    ON_COMMAND(ID_BG_PREV, &CBudgetView::OnPrev)
    ON_COMMAND(ID_BG_NEXT, &CBudgetView::OnNext)
    ON_COMMAND(ID_BG_THIS, &CBudgetView::OnThisMonth)
    ON_NOTIFY(NM_DBLCLK, IDC_BG_LIST, &CBudgetView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_BG_LIST, &CBudgetView::OnListCustomDraw)
END_MESSAGE_MAP()

CBudgetView::CBudgetView(BudgetRepository& repo) : m_repo(repo), m_month(one::Date::Today().FirstOfMonth())
{
}

CBudgetView::~CBudgetView()
{
    m_sub.Reset();
    m_subFin.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CBudgetView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CBudgetView::CreateView(CWnd* parent, const one::ViewRequest&)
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

    auto label = [&](CStatic& s, const wchar_t* t, UINT id, CFont* f, DWORD extra = 0) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | extra, CRect(), this, id);
        s.SetFont(f);
    };
    AddButton(ID_BG_ADD, L"+ Đặt hạn mức", BS_DEFPUSHBUTTON | WS_GROUP);
    AddButton(ID_BG_EDIT, L"Sửa...");
    AddButton(ID_BG_DELETE, L"Xóa");
    AddButton(ID_BG_PREV, L"◀");
    label(m_monthLabel, L"", IDC_BG_MONTH, &m_bold, SS_CENTER);
    AddButton(ID_BG_NEXT, L"▶");
    AddButton(ID_BG_THIS, L"Tháng này");
    label(m_summary, L"", IDC_BG_SUMMARY, &m_bold);
    label(m_summary2, L"", IDC_BG_SUMMARY + 100, &m_font);
    label(m_uncappedTitle, L"Chi tiêu chưa có hạn mức trong tháng này", IDC_BG_SUMMARY + 101, &m_bold);

    auto list = [&](CListCtrl& l, UINT id) {
        l.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                 CRect(), this, id);
        l.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        l.SetFont(&m_font);
    };
    list(m_list, IDC_BG_LIST);
    m_list.InsertColumn(0, L"Hạng mục", LVCFMT_LEFT, 200);
    m_list.InsertColumn(1, L"Hạn mức", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(2, L"Đã chi", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(3, L"Còn lại", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(4, L"Tiến độ", LVCFMT_LEFT, 240);
    m_list.InsertColumn(5, L"Dự kiến cuối tháng", LVCFMT_RIGHT, 140);
    m_list.InsertColumn(6, L"Trạng thái", LVCFMT_LEFT, 170);
    list(m_uncapped, IDC_BG_UNCAPPED);
    m_uncapped.InsertColumn(0, L"Hạng mục", LVCFMT_LEFT, 240);
    m_uncapped.InsertColumn(1, L"Đã chi", LVCFMT_RIGHT, 130);
    m_uncapped.InsertColumn(2, L"% tổng chi", LVCFMT_RIGHT, 100);

    Layout();
    Refresh();
    m_sub = m_repo.Core().Events().Subscribe("budget.changed", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    m_subFin = m_repo.Core().Events().Subscribe("finance.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    return TRUE;
}

LRESULT CBudgetView::OnDeferredRefresh(WPARAM, LPARAM)
{
    Refresh();
    return 0;
}

void CBudgetView::Layout()
{
    if (!m_list.GetSafeHwnd())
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
    for (UINT id : { ID_BG_ADD, ID_BG_EDIT, ID_BG_DELETE }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int bw = txtW(t) + 28;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 4;
    }
    x += 24;
    GetDlgItem(ID_BG_PREV)->MoveWindow(x, y, btnH + 10, btnH);
    x += btnH + 14;
    place(m_monthLabel, x, y, txtW(L"Tháng 12/2026") + 24, btnH);
    x += txtW(L"Tháng 12/2026") + 28;
    GetDlgItem(ID_BG_NEXT)->MoveWindow(x, y, btnH + 10, btnH);
    x += btnH + 14;
    GetDlgItem(ID_BG_THIS)->MoveWindow(x, y, txtW(L"Tháng này") + 28, btnH);
    y += btnH + 8;

    const int remain = rc.bottom - kPad - y;
    const int topH = (std::max)(120, remain * 60 / 100);
    place(m_list, kPad, y, rc.Width() - 2 * kPad, topH);
    y += topH + 8;
    place(m_uncappedTitle, kPad, y, rc.Width() - 2 * kPad, lineH + 6);
    y += lineH + 10;
    place(m_uncapped, kPad, y, (std::min)(520, static_cast<int>(rc.Width()) - 2 * kPad), rc.bottom - kPad - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CBudgetView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

int64_t CBudgetView::SelectedId()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel < 0 ? 0 : static_cast<int64_t>(m_list.GetItemData(sel));
}

void CBudgetView::Refresh()
{
    if (!m_list.GetSafeHwnd())
        return;
    m_repo.Core().Ui().RunGuarded(L"tải ngân sách", [&] {
        const int64_t keep = SelectedId();
        m_ov = m_repo.Compute(m_month);
        m_monthLabel.SetWindowTextW(MonthTitle(m_month).c_str());

        m_list.SetRedraw(FALSE);
        m_list.DeleteAllItems();
        int row = 0;
        for (const auto& r : m_ov.rows) {
            m_list.InsertItem(row, r.name.c_str());
            m_list.SetItemData(row, static_cast<DWORD_PTR>(r.limit.id));
            m_list.SetItemText(row, 1, one::FormatMoney(r.limit.amount).c_str());
            m_list.SetItemText(row, 2, one::FormatMoney(r.spent).c_str());
            m_list.SetItemText(row, 3, ((r.remaining < 0 ? L"−" : L"") + one::FormatMoney(std::llabs(r.remaining))).c_str());
            m_list.SetItemText(row, 4, (std::to_wstring(r.percent) + L"%").c_str());
            m_list.SetItemText(row, 5, r.projected > 0 ? one::FormatMoney(r.projected).c_str() : L"");
            m_list.SetItemText(row, 6, StatusText(r).c_str());
            if (r.limit.id == keep)
                m_list.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ++row;
        }
        if (keep == 0 && row > 0)
            m_list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.SetRedraw(TRUE);

        std::wstring s1 = L"Đã chi trong tháng: " + one::FormatMoney(m_ov.totalSpent);
        if (const LimitRow* t = m_ov.TotalRow())
            s1 += L"   ·   Hạn mức tổng: " + one::FormatMoney(t->limit.amount) + (t->remaining >= 0 ? L" (còn " : L" (vượt ") +
                  one::FormatMoney(std::llabs(t->remaining)) + L")";
        m_summary.SetWindowTextW(s1.c_str());
        std::wstring s2;
        if (m_ov.financeMissing) {
            s2 = L"Module Tài chính chưa bật hoặc chưa có dữ liệu: bật Tài chính để ngân sách lấy số liệu chi tiêu.";
        } else if (m_ov.rows.empty()) {
            s2 = L"Chưa có hạn mức nào. Bấm \"+ Đặt hạn mức\" để giới hạn chi tiêu cho từng hạng mục hoặc cả tháng.";
        } else {
            if (m_ov.overCount)
                s2 += std::to_wstring(m_ov.overCount) + L" hạng mục đã vượt hạn mức";
            if (m_ov.warnCount)
                s2 += (s2.empty() ? L"" : L"  ·  ") + std::to_wstring(m_ov.warnCount) + L" hạng mục gần chạm hạn mức";
            if (s2.empty())
                s2 = L"Mọi hạng mục đều trong hạn mức";
            if (m_ov.daysLeft > 0)
                s2 += L"  ·  Còn " + std::to_wstring(m_ov.daysLeft) + L" ngày nữa hết tháng";
        }
        m_summary2.SetWindowTextW(s2.c_str());

        m_uncapped.SetRedraw(FALSE);
        m_uncapped.DeleteAllItems();
        int ur = 0;
        for (const auto& u : m_ov.uncapped) {
            m_uncapped.InsertItem(ur, u.name.c_str());
            m_uncapped.SetItemText(ur, 1, one::FormatMoney(u.spent).c_str());
            const int pct = m_ov.totalSpent > 0 ? static_cast<int>(u.spent * 100 / m_ov.totalSpent) : 0;
            m_uncapped.SetItemText(ur, 2, (std::to_wstring(pct) + L"%").c_str());
            ++ur;
        }
        m_uncapped.SetRedraw(TRUE);
    });
    Invalidate(FALSE);
}

void CBudgetView::OnPrev()
{
    m_month = m_month.AddMonths(-1);
    Refresh();
}

void CBudgetView::OnNext()
{
    m_month = m_month.AddMonths(1);
    Refresh();
}

void CBudgetView::OnThisMonth()
{
    m_month = one::Date::Today().FirstOfMonth();
    Refresh();
}

void CBudgetView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    OnEdit();
}

void CBudgetView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT:
        *pResult = CDRF_NOTIFYSUBITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        const int i = static_cast<int>(cd->nmcd.dwItemSpec);
        if (i < 0 || i >= static_cast<int>(m_ov.rows.size()))
            break;
        const LimitRow& r = m_ov.rows[static_cast<size_t>(i)];
        if (cd->iSubItem == 4) {   // thanh tiến độ vẽ tay
            CRect cell;
            m_list.GetSubItemRect(i, 4, LVIR_BOUNDS, cell);
            CDC* dc = CDC::FromHandle(cd->nmcd.hdc);
            const bool selected = (m_list.GetItemState(i, LVIS_SELECTED) & LVIS_SELECTED) != 0;
            dc->FillSolidRect(cell, selected ? RGB(226, 236, 252) : ::GetSysColor(COLOR_WINDOW));
            CRect bar = cell;
            bar.DeflateRect(8, (cell.Height() - 12) / 2);
            bar.right -= 52;
            if (bar.Width() > 10) {
                dc->FillSolidRect(bar, RGB(232, 234, 237));
                CRect fill = bar;
                const double ratio = (std::min)(1.0, r.percent / 100.0);
                fill.right = fill.left + static_cast<int>(bar.Width() * ratio);
                dc->FillSolidRect(fill, LevelColor(r.level));
                const int mark = bar.left + bar.Width() * r.limit.alertPct / 100;   // vạch đánh dấu ngưỡng nhắc
                dc->FillSolidRect(mark, bar.top - 2, 1, bar.Height() + 4, RGB(120, 124, 130));
            }
            dc->SetBkMode(TRANSPARENT);
            dc->SetTextColor(LevelColor(r.level));
            CFont* old = dc->SelectObject(&m_bold);
            CRect tr = cell;
            tr.left = bar.right + 6;
            tr.right -= 4;
            const std::wstring pct = std::to_wstring(r.percent) + L"%";
            dc->DrawTextW(pct.c_str(), static_cast<int>(pct.size()), tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            dc->SelectObject(old);
            *pResult = CDRF_SKIPDEFAULT;
            break;
        }
        if (cd->iSubItem == 2 || cd->iSubItem == 6)
            cd->clrText = LevelColor(r.level);
        else if (cd->iSubItem == 3 && r.remaining < 0)
            cd->clrText = kOver;
        else if (cd->iSubItem == 5 && r.projected > r.limit.amount)
            cd->clrText = kWarn;
        else
            cd->clrText = kText;
        break;
    }
    default:
        break;
    }
}

void CBudgetView::OnAdd()
{
    Limit l;
    l.alertPct = 80;
    CLimitDlg dlg(this, m_repo, l);
    if (dlg.Run() != IDOK)
        return;
    Limit nl = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"đặt hạn mức", [&] { m_repo.Save(nl); });
}

void CBudgetView::OnEdit()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    CLimitDlg dlg(this, m_repo, *row);
    if (dlg.Run() != IDOK)
        return;
    Limit nl = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"lưu hạn mức", [&] { m_repo.Save(nl); });
}

void CBudgetView::OnDelete()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    const std::wstring q = L"Xóa hạn mức \"" + m_repo.NameOf(row->itemUid) + L" · " + one::FormatMoney(row->amount) +
                           L"\"?\nChi tiêu đã ghi trong Tài chính không bị ảnh hưởng.";
    if (AfxMessageBox(q.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa hạn mức", [&] { m_repo.Delete(id); });
}

BOOL CBudgetView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && ::GetFocus() == m_list.GetSafeHwnd()) {
        OnDelete();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CBudgetView::OnPaint()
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
    const wchar_t* title = L"🎯  Ngân sách";
    dc.TextOutW(kPad + 4, y, title, static_cast<int>(wcslen(title)));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const wchar_t* tag = L"Đặt hạn mức chi tiêu mỗi tháng theo hạng mục; số đã chi lấy từ Tài chính. Nhắc khi dùng tới ngưỡng và khi vượt hạn mức.";
    dc.TextOutW(kPad + 4, y, tag, static_cast<int>(wcslen(tag)));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CBudgetView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd) {
            const UINT id = static_cast<UINT>(pWnd->GetDlgCtrlID());
            if (id == IDC_BG_SUMMARY)
                c = kAccentDark;
            else if (id == IDC_BG_SUMMARY + 100)
                c = kMuted;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace budget
