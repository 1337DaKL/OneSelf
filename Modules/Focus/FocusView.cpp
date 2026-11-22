#include "pch.h"
#include "Modules/Focus/FocusView.h"
#include "Modules/Focus/FocusRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace focus {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(20, 110, 100);
const COLORREF kOk = RGB(52, 168, 83);
const COLORREF kWarn = RGB(240, 150, 0);
const COLORREF kBad = RGB(217, 48, 37);
const int kPad = 8;
constexpr UINT_PTR kRefreshTimer = 7;

std::wstring Duration(int seconds)
{
    if (seconds < 60)
        return std::to_wstring(seconds) + L" giây";
    const int m = seconds / 60;
    if (m < 60)
        return std::to_wstring(m) + L" phút";
    wchar_t b[40];
    swprintf_s(b, L"%d giờ %02d phút", m / 60, m % 60);
    return b;
}

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

std::wstring ToCrLf(const std::wstring& s)
{
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r'))
            out += L'\r';
        out += s[i];
    }
    return out;
}

// ---------------------------------------------------------------------------
// Hộp thoại sửa quy tắc nhận diện (dựng trong bộ nhớ, control tạo trong OnInitDialog).
// ---------------------------------------------------------------------------
class CRulesDlg : public CDialog {
public:
    explicit CRulesDlg(CWnd* owner, std::wstring text) : CDialog(), m_owner(owner), m_text(std::move(text)) {}
    std::wstring Text() const { return m_text; }

    INT_PTR Run()
    {
        std::vector<WORD> t;
        auto put = [&](WORD w) { t.push_back(w); };
        auto put32 = [&](DWORD d) { put(LOWORD(d)); put(HIWORD(d)); };
        put32(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | DS_MODALFRAME | DS_SETFONT | DS_CENTER);
        put32(0);
        put(0);
        put(0); put(0); put(100); put(60);
        put(0); put(0);
        for (const wchar_t* p = L"Quy tắc nhận diện trang web / ứng dụng"; ; ++p) {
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
        if (!InitModalIndirect(h, m_owner)) {
            ::GlobalFree(h);
            return -1;
        }
        const INT_PTR r = DoModal();
        ::GlobalFree(h);
        return r;
    }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        m_font.CreateFontIndirectW(&lf);
        m_help.Create(L"Mỗi dòng: Tên hiển thị | từ khóa 1; từ khóa 2 | 1 (mạng xã hội) hoặc 0 (không).\r\n"
                      L"Trình duyệt: từ khóa khớp với tiêu đề tab. Ứng dụng khác: khớp với tên file .exe. Dòng nằm trên được ưu tiên; dòng bắt đầu bằng # là ghi chú.",
                      WS_CHILD | WS_VISIBLE, CRect(0, 0, 10, 10), this, 0xFFFF);
        m_help.SetFont(&m_font);
        m_edit.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL | ES_AUTOHSCROLL | WS_HSCROLL,
                      CRect(0, 0, 10, 10), this, IDC_FC_RULES_EDIT);
        m_edit.SetFont(&m_font);
        m_edit.SetWindowTextW(ToCrLf(m_text).c_str());
        m_ok.Create(L"Lưu", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(), this, IDOK);
        m_cancel.Create(L"Hủy", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(), this, IDCANCEL);
        m_def.Create(L"Về mặc định", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(), this, IDC_FC_RULES_EDIT + 1);
        m_ok.SetFont(&m_font);
        m_cancel.SetFont(&m_font);
        m_def.SetFont(&m_font);
        SetWindowPos(nullptr, 0, 0, 720, 560, SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow(m_owner);
        DoLayout();
        m_edit.SetFocus();
        return FALSE;
    }

    void DoLayout()
    {
        if (!m_edit.GetSafeHwnd())
            return;
        CRect rc;
        GetClientRect(&rc);
        const int pad = 10, bh = 30;
        m_help.MoveWindow(pad, pad, rc.Width() - 2 * pad, 48);
        m_edit.MoveWindow(pad, pad + 54, rc.Width() - 2 * pad, rc.Height() - 54 - 3 * pad - bh);
        const int by = rc.Height() - pad - bh;
        m_cancel.MoveWindow(rc.Width() - pad - 90, by, 90, bh);
        m_ok.MoveWindow(rc.Width() - pad - 190, by, 90, bh);
        m_def.MoveWindow(pad, by, 120, bh);
    }

    afx_msg void OnSize(UINT t, int cx, int cy)
    {
        CDialog::OnSize(t, cx, cy);
        DoLayout();
    }
    afx_msg void OnDefault()
    {
        m_edit.SetWindowTextW(ToCrLf(DefaultRulesText()).c_str());
    }
    void OnOK() override
    {
        const std::wstring text = GetText(m_edit);
        std::wstring err;
        ParseRules(text, &err);
        if (!err.empty()) {
            AfxMessageBox((L"Có dòng chưa đúng:\n\n" + err).c_str(), MB_ICONWARNING);
            return;
        }
        m_text = text;
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    CWnd*        m_owner;
    std::wstring m_text;
    CFont        m_font;
    CStatic      m_help;
    CEdit        m_edit;
    CButton      m_ok, m_cancel, m_def;
};

BEGIN_MESSAGE_MAP(CRulesDlg, CDialog)
    ON_WM_SIZE()
    ON_BN_CLICKED(IDC_FC_RULES_EDIT + 1, &CRulesDlg::OnDefault)
END_MESSAGE_MAP()

} // namespace

BEGIN_MESSAGE_MAP(CFocusView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_TIMER()
    ON_COMMAND(ID_FC_SAVE, &CFocusView::OnSave)
    ON_COMMAND(ID_FC_RULES, &CFocusView::OnRules)
    ON_COMMAND(ID_FC_TEST, &CFocusView::OnTest)
    ON_COMMAND(ID_FC_CLEAR, &CFocusView::OnClear)
    ON_CBN_SELCHANGE(IDC_FC_RANGE, &CFocusView::OnRange)
END_MESSAGE_MAP()

CFocusView::CFocusView(FocusRepository& repo, FocusTracker& tracker) : m_repo(repo), m_tracker(tracker)
{
}

CFocusView::~CFocusView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CFocusView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CFocusView::CreateView(CWnd* parent, const one::ViewRequest&)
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
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 22 / 10;
    lf.lfWeight = FW_BOLD;
    m_big.CreateFontIndirectW(&lf);

    auto label = [&](CStatic& s, const wchar_t* t, UINT id) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(0, 0, 10, 10), this, id);
        s.SetFont(&m_font);
    };
    m_enabled.Create(L"Bật theo dõi", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(0, 0, 10, 10), this, IDC_FC_ENABLED);
    m_enabled.SetFont(&m_font);
    label(m_limitLabel, L"Hạn mức mạng xã hội (phút/ngày):", IDC_FC_LIMIT_LABEL);
    m_limit.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"30", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, CRect(), this, IDC_FC_LIMIT);
    m_limit.SetFont(&m_font);
    label(m_repeatLabel, L"Nhắc lại sau (phút):", IDC_FC_REPEAT_LABEL);
    m_repeat.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"10", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, CRect(), this, IDC_FC_REPEAT);
    m_repeat.SetFont(&m_font);
    AddButton(ID_FC_SAVE, L"Lưu cài đặt", BS_DEFPUSHBUTTON | WS_GROUP);
    AddButton(ID_FC_RULES, L"Quy tắc nhận diện...");
    AddButton(ID_FC_TEST, L"Xem thử hộp nhắc");
    AddButton(ID_FC_CLEAR, L"Xóa dữ liệu...");

    label(m_rangeLabel, L"Thống kê theo:", IDC_FC_SUMMARY);
    m_range.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 200), this, IDC_FC_RANGE);
    m_range.SetFont(&m_font);
    m_range.AddString(L"Hôm nay");
    m_range.AddString(L"7 ngày qua");
    m_range.AddString(L"30 ngày qua");
    m_range.SetCurSel(0);

    auto list = [&](CListCtrl& l, UINT id) {
        l.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                 CRect(), this, id);
        l.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        l.SetFont(&m_font);
    };
    list(m_apps, IDC_FC_APPS);
    m_apps.InsertColumn(0, L"Phần mềm / ứng dụng", LVCFMT_LEFT, 220);
    m_apps.InsertColumn(1, L"Thời gian", LVCFMT_RIGHT, 110);
    m_apps.InsertColumn(2, L"Tỉ lệ", LVCFMT_RIGHT, 60);
    list(m_sites, IDC_FC_SITES);
    m_sites.InsertColumn(0, L"Trang web / nơi truy cập", LVCFMT_LEFT, 220);
    m_sites.InsertColumn(1, L"Thời gian", LVCFMT_RIGHT, 110);
    m_sites.InsertColumn(2, L"Tỉ lệ", LVCFMT_RIGHT, 60);
    m_sites.InsertColumn(3, L"Loại", LVCFMT_LEFT, 90);

    LoadSettings();
    Refresh();
    Layout();

    m_sub = m_repo.Core().Events().Subscribe("focus.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Refresh();
    });
    SetTimer(kRefreshTimer, 15000, nullptr);   // số liệu đang giữ trong bộ nhớ cũng được cập nhật
    return TRUE;
}

void CFocusView::LoadSettings()
{
    const Settings s = m_repo.Load();
    m_enabled.SetCheck(s.enabled ? BST_CHECKED : BST_UNCHECKED);
    m_limit.SetWindowTextW(std::to_wstring(s.limitMinutes).c_str());
    m_repeat.SetWindowTextW(std::to_wstring(s.repeatMinutes).c_str());
}

void CFocusView::Reload()
{
    LoadSettings();
    Refresh();
}

void CFocusView::OnTimer(UINT_PTR id)
{
    if (id == kRefreshTimer && IsWindowVisible())
        Refresh();
}

void CFocusView::Layout()
{
    if (!m_sites.GetSafeHwnd())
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
    auto w = [&](const wchar_t* t) { return dc.GetTextExtent(t).cx + 26; };
    auto place = [&](CWnd& wnd, int l, int t, int wd, int h) { wnd.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };

    int x = kPad, y = m_headerH + kPad;
    place(m_enabled, x, y, w(L"Bật theo dõi") + 8, btnH);
    x += w(L"Bật theo dõi") + 18;
    place(m_limitLabel, x, y, dc.GetTextExtent(L"Hạn mức mạng xã hội (phút/ngày):").cx + 6, btnH);
    x += dc.GetTextExtent(L"Hạn mức mạng xã hội (phút/ngày):").cx + 10;
    place(m_limit, x, y, 56, btnH);
    x += 62;
    place(m_repeatLabel, x, y, dc.GetTextExtent(L"Nhắc lại sau (phút):").cx + 6, btnH);
    x += dc.GetTextExtent(L"Nhắc lại sau (phút):").cx + 10;
    place(m_repeat, x, y, 50, btnH);
    x += 56;
    y += btnH + 6;

    x = kPad;
    for (UINT id : { ID_FC_SAVE, ID_FC_RULES, ID_FC_TEST, ID_FC_CLEAR }) {
        CString txt;
        GetDlgItem(id)->GetWindowTextW(txt);
        const int bw = dc.GetTextExtent(txt).cx + 28;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 6;
    }
    y += btnH + 10;

    // Khối vẽ tay: tóm tắt hôm nay + biểu đồ 14 ngày
    const int panelH = 150;
    m_panelRc.SetRect(kPad, y, rc.right - kPad, y + panelH);
    y += panelH + 8;

    place(m_rangeLabel, kPad, y, dc.GetTextExtent(L"Thống kê theo:").cx + 8, btnH);
    place(m_range, kPad + dc.GetTextExtent(L"Thống kê theo:").cx + 14, y, 150, 220);
    y += btnH + 6;
    const int half = (rc.Width() - 3 * kPad) / 2;
    place(m_apps, kPad, y, half, rc.bottom - kPad - y);
    place(m_sites, kPad * 2 + half, y, half, rc.bottom - kPad - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CFocusView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CFocusView::Refresh()
{
    if (!m_sites.GetSafeHwnd())
        return;
    const one::Date today = one::Date::Today();
    m_repo.Core().Ui().RunGuarded(L"tải thống kê dùng máy", [&] {
        const Settings cfg = m_repo.Load();
        m_limitSec = cfg.limitMinutes * 60;
        m_social = m_tracker.SocialSecondsToday();
        m_totalToday = m_repo.TotalSeconds(today);
        m_days = m_repo.SocialByDay(today.AddDays(-13), today);
        FillLists();
    });
    Invalidate(FALSE);
}

void CFocusView::FillLists()
{
    const one::Date today = one::Date::Today();
    const int sel = m_range.GetCurSel();
    const int span = sel == 1 ? 6 : (sel == 2 ? 29 : 0);
    const auto rows = m_repo.Usage(today.AddDays(-span), today);
    int appTotal = 0, siteTotal = 0;
    for (const auto& r : rows)
        (r.kind == Kind::App ? appTotal : siteTotal) += r.seconds;

    auto fill = [&](CListCtrl& l, Kind kind, int total) {
        l.SetRedraw(FALSE);
        l.DeleteAllItems();
        int row = 0;
        for (const auto& r : rows) {
            if (r.kind != kind)
                continue;
            l.InsertItem(row, r.name.c_str());
            l.SetItemText(row, 1, Duration(r.seconds).c_str());
            const int pct = total > 0 ? static_cast<int>(100.0 * r.seconds / total + 0.5) : 0;
            l.SetItemText(row, 2, (std::to_wstring(pct) + L"%").c_str());
            if (kind == Kind::Site)
                l.SetItemText(row, 3, r.social ? L"Mạng xã hội" : L"");
            ++row;
        }
        l.SetRedraw(TRUE);
    };
    fill(m_apps, Kind::App, appTotal);
    fill(m_sites, Kind::Site, siteTotal);
}

void CFocusView::OnRange()
{
    m_repo.Core().Ui().RunGuarded(L"tải thống kê dùng máy", [&] { FillLists(); });
}

void CFocusView::OnSave()
{
    Settings s;
    s.enabled = m_enabled.GetCheck() == BST_CHECKED;
    s.limitMinutes = _wtoi(GetText(m_limit).c_str());
    s.repeatMinutes = _wtoi(GetText(m_repeat).c_str());
    if (s.limitMinutes < 1 || s.limitMinutes > 24 * 60 || s.repeatMinutes < 1 || s.repeatMinutes > 240) {
        AfxMessageBox(L"Hạn mức từ 1 đến 1440 phút mỗi ngày, nhắc lại từ 1 đến 240 phút.", MB_ICONINFORMATION);
        return;
    }
    if (m_repo.Core().Ui().RunGuarded(L"lưu cài đặt theo dõi", [&] { m_repo.Save(s); })) {
        m_tracker.ReloadConfig();
        m_repo.Core().Ui().SetStatusText(L"Đã lưu cài đặt. Hạn mức mạng xã hội: " + std::to_wstring(s.limitMinutes) + L" phút/ngày.");
        Refresh();
    }
}

void CFocusView::OnRules()
{
    CRulesDlg dlg(this, m_repo.RulesText());
    if (dlg.Run() != IDOK)
        return;
    if (m_repo.Core().Ui().RunGuarded(L"lưu quy tắc nhận diện", [&] { m_repo.SaveRulesText(dlg.Text()); })) {
        m_tracker.ReloadConfig();
        m_repo.Core().Ui().SetStatusText(L"Đã lưu quy tắc nhận diện.");
    }
}

void CFocusView::OnTest()
{
    m_tracker.ShowTestAlert();
}

void CFocusView::OnClear()
{
    if (AfxMessageBox(L"Xóa toàn bộ thống kê dùng máy?\nViệc này không thể hoàn tác.", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa thống kê dùng máy", [&] { m_repo.ClearAll(); });
}

void CFocusView::OnPaint()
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
    dc.TextOutW(kPad + 4, y, L"🎯  Tập trung", static_cast<int>(wcslen(L"🎯  Tập trung")));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const std::wstring tag = L"Ngồi vào máy tính là để học và làm việc, không phải để lướt. Số liệu chỉ nằm trên máy này, không lưu tiêu đề hay địa chỉ trang.";
    dc.TextOutW(kPad + 4, y, tag.c_str(), static_cast<int>(tag.size()));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));

    if (m_panelRc.IsRectEmpty()) {
        dc.SelectObject(old);
        return;
    }
    // ---- khung tóm tắt
    dc.FillSolidRect(m_panelRc, RGB(248, 249, 250));
    const int px = m_panelRc.left + 14;
    int py = m_panelRc.top + 10;
    dc.SelectObject(&m_bold);
    dc.SetTextColor(kMuted);
    dc.TextOutW(px, py, L"Mạng xã hội hôm nay", static_cast<int>(wcslen(L"Mạng xã hội hôm nay")));
    py += dc.GetTextExtent(L"Ág").cy + 2;
    const bool over = m_social >= m_limitSec;
    const double ratio = m_limitSec > 0 ? static_cast<double>(m_social) / m_limitSec : 0;
    const COLORREF col = over ? kBad : (ratio >= 0.8 ? kWarn : kOk);
    dc.SelectObject(&m_big);
    dc.SetTextColor(col);
    const std::wstring big = Duration(m_social) + L" / " + Duration(m_limitSec);
    dc.TextOutW(px, py, big.c_str(), static_cast<int>(big.size()));
    py += dc.GetTextExtent(L"Ág").cy + 6;
    const int barW = (std::min)(360, m_panelRc.Width() / 2 - 40);
    dc.FillSolidRect(px, py, barW, 10, RGB(228, 230, 233));
    dc.FillSolidRect(px, py, static_cast<int>(barW * (std::min)(1.0, ratio)), 10, col);
    py += 18;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kText);
    std::wstring sub = over ? L"Đã quá hạn mức " + Duration(m_social - m_limitSec) + L" — hãy quay lại việc chính." : L"Còn " + Duration(m_limitSec - m_social) + L" hôm nay.";
    dc.TextOutW(px, py, sub.c_str(), static_cast<int>(sub.size()));
    py += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SetTextColor(kMuted);
    const std::wstring tot = L"Tổng thời gian dùng máy hôm nay: " + Duration(m_totalToday);
    dc.TextOutW(px, py, tot.c_str(), static_cast<int>(tot.size()));

    // ---- biểu đồ 14 ngày (phút mạng xã hội mỗi ngày) + đường hạn mức
    const int cx0 = m_panelRc.left + m_panelRc.Width() / 2 + 10;
    const int cw = m_panelRc.right - 14 - cx0;
    const int ch = m_panelRc.Height() - 52;
    const int cy0 = m_panelRc.top + 30;
    dc.SelectObject(&m_bold);
    dc.SetTextColor(kMuted);
    dc.TextOutW(cx0, m_panelRc.top + 8, L"14 ngày gần đây (mạng xã hội)", static_cast<int>(wcslen(L"14 ngày gần đây (mạng xã hội)")));
    dc.SelectObject(&m_font);
    if (cw > 100) {
        const one::Date today = one::Date::Today();
        int maxS = m_limitSec;
        for (const auto& kv : m_days)
            maxS = (std::max)(maxS, kv.second);
        maxS = (std::max)(maxS, 60);
        const int slot = cw / 14;
        for (int i = 0; i < 14; ++i) {
            const one::Date d = today.AddDays(-(13 - i));
            auto f = m_days.find(d.ToSerial());
            const int sec = f == m_days.end() ? 0 : f->second;
            const int bh = sec ? (std::max)(2, static_cast<int>(static_cast<long long>(ch) * sec / maxS)) : 0;
            const COLORREF c = sec >= m_limitSec ? kBad : (sec >= m_limitSec * 8 / 10 ? kWarn : kOk);
            dc.FillSolidRect(cx0 + i * slot, cy0 + ch - bh, slot - 3, bh, c);
            if (i == 13 || i % 3 == 0) {
                wchar_t lbl[8];
                swprintf_s(lbl, L"%d", d.d);
                dc.SetTextColor(kMuted);
                dc.TextOutW(cx0 + i * slot, cy0 + ch + 2, lbl, static_cast<int>(wcslen(lbl)));
            }
        }
        const int ly = cy0 + ch - static_cast<int>(static_cast<long long>(ch) * m_limitSec / maxS);
        CPen pen(PS_DOT, 1, RGB(120, 120, 120));
        CPen* op = dc.SelectObject(&pen);
        dc.MoveTo(cx0, ly);
        dc.LineTo(cx0 + cw, ly);
        dc.SelectObject(op);
    }
    dc.SelectObject(old);
}

HBRUSH CFocusView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace focus
