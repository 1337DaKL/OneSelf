#include "pch.h"
#include "Modules/Letters/LettersView.h"
#include "Modules/Letters/LettersRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <map>
#include <set>

namespace letters {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccent = RGB(232, 113, 60);
const COLORREF kAccentDark = RGB(170, 70, 20);
const COLORREF kGreen = RGB(30, 130, 60);
const int kPad = 8;
constexpr UINT_PTR kMinuteTimer = 1;

std::wstring Trim(std::wstring s)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::wstring::npos)
        return L"";
    const size_t b = s.find_last_not_of(ws);
    return s.substr(a, b - a + 1);
}

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

std::wstring Display(const std::wstring& iso)
{
    auto d = one::Date::Parse(iso);
    return d ? d->ToDisplay() : iso;
}

std::wstring Flatten(std::wstring s, size_t maxLen)
{
    for (auto& c : s)
        if (c == L'\r' || c == L'\n')
            c = L' ';
    return s.size() <= maxLen ? s : s.substr(0, maxLen) + L"…";
}

// Hộp thoại edit nhiều dòng cần \r\n.
std::wstring ToCrLf(const std::wstring& s)
{
    std::wstring out;
    out.reserve(s.size() + 16);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r'))
            out += L'\r';
        out += s[i];
    }
    return out;
}

int SysHour()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    return st.wHour;
}

int64_t DaysBetween(const one::Date& a, const one::Date& b)
{
    return b.ToSerial() - a.ToSerial();
}

SYSTEMTIME ToSystemTime(const one::Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    return st;
}

std::wstring StateText(LetterState s)
{
    switch (s) {
    case LetterState::Draft:  return L"Bản nháp";
    case LetterState::Sealed: return L"🔒 Đã niêm phong";
    case LetterState::Ready:  return L"✉ Đến ngày mở!";
    default:                  return L"Đã mở";
    }
}

} // namespace

BEGIN_MESSAGE_MAP(CLettersView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_SETFOCUS()
    ON_WM_TIMER()
    ON_BN_CLICKED(IDC_LT_TAB_LETTERS, &CLettersView::OnTabLetters)
    ON_BN_CLICKED(IDC_LT_TAB_YEAR, &CLettersView::OnTabYear)
    ON_COMMAND(ID_LT_NEW, &CLettersView::OnNew)
    ON_COMMAND(ID_LT_SAVE, &CLettersView::OnSaveDraft)
    ON_COMMAND(ID_LT_SEAL, &CLettersView::OnSeal)
    ON_COMMAND(ID_LT_OPEN, &CLettersView::OnOpenLetter)
    ON_COMMAND(ID_LT_DELETE, &CLettersView::OnDeleteLetter)
    ON_COMMAND(ID_LT_YCOPY, &CLettersView::OnYearCopy)
    ON_EN_CHANGE(IDC_LT_TITLE, &CLettersView::OnLetterEdit)
    ON_EN_CHANGE(IDC_LT_BODY, &CLettersView::OnLetterEdit)
    ON_EN_CHANGE(IDC_LT_REFLECT, &CLettersView::OnLetterEdit)
    ON_CBN_SELCHANGE(IDC_LT_YEAR, &CLettersView::OnYearChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_LT_DATE, &CLettersView::OnLetterDate)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_LT_LIST, &CLettersView::OnLetterChanged)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_LT_LIST, &CLettersView::OnLetterCustomDraw)
END_MESSAGE_MAP()

CLettersView::CLettersView(LettersRepository& repo) : m_repo(repo)
{
}

CLettersView::~CLettersView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

// ===========================================================================
// Tạo giao diện
// ===========================================================================

BOOL CLettersView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    CreateChildren();
    m_repo.Core().Ui().RunGuarded(L"tải thư gửi chính mình", [&] { LoadLetters(); });
    FillYears();
    ShowLetter();
    SetTab(0);
    UpdateYearTab();
    SetTimer(kMinuteTimer, 60 * 1000, nullptr);   // mỗi phút kiểm tra xem đã đến đêm nhìn lại năm chưa

    m_sub = m_repo.Core().Events().Subscribe("letters.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    Navigate(request);
    return TRUE;
}

CButton* CLettersView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

CStatic* CLettersView::AddLabel(CStatic& s, UINT id, const wchar_t* text)
{
    s.Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(0, 0, 10, 10), this, id);
    s.SetFont(&m_font);
    return &s;
}

void CLettersView::CreateChildren()
{
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_font.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 12 / 10;
    m_read.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    lf.lfWeight = FW_SEMIBOLD;
    m_big.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 15 / 10;
    m_title.CreateFontIndirectW(&lf);
    lf = ncm.lfMessageFont;
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 115 / 100;
    wcscpy_s(lf.lfFaceName, L"Consolas");
    m_mono.CreateFontIndirectW(&lf);

    // Thanh tab (tab năm chỉ hiện vào đêm 29-30/12)
    AddButton(IDC_LT_TAB_LETTERS, L"✉  Thư", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    AddButton(IDC_LT_TAB_YEAR, L"📅  Nhìn lại một năm", BS_AUTORADIOBUTTON | BS_PUSHLIKE);

    auto own = [&](int t, CWnd* w) { m_tabWnds[t].push_back(w); };
    auto edit = [&](CEdit& e, UINT id, DWORD style, CFont* f) {
        e.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | style, CRect(0, 0, 10, 10), this, id);
        e.SetFont(f);
    };

    // ---- Tab 0: Thư
    own(0, AddButton(ID_LT_NEW, L"+ Viết thư mới", BS_PUSHBUTTON | WS_GROUP));
    own(0, AddButton(ID_LT_SAVE, L"Lưu nháp"));
    own(0, AddButton(ID_LT_SEAL, L"🔒 Niêm phong && gửi"));
    own(0, AddButton(ID_LT_OPEN, L"✉ Mở thư"));
    own(0, AddButton(ID_LT_DELETE, L"Xóa"));
    m_lList.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                   CRect(), this, IDC_LT_LIST);
    m_lList.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_lList.SetFont(&m_font);
    m_lList.InsertColumn(0, L"Tiêu đề", LVCFMT_LEFT, 190);
    m_lList.InsertColumn(1, L"Trạng thái", LVCFMT_LEFT, 120);
    m_lList.InsertColumn(2, L"Ngày mở", LVCFMT_LEFT, 90);
    own(0, &m_lList);
    own(0, AddLabel(m_lInfo, IDC_LT_INFO, L""));
    own(0, AddLabel(m_lblTitle, IDC_LT_LBL_TITLE, L"Tiêu đề"));
    edit(m_lTitle, IDC_LT_TITLE, 0, &m_read);
    own(0, &m_lTitle);
    own(0, AddLabel(m_lblDate, IDC_LT_LBL_DATE, L"Ngày mở thư (gửi cho bạn của ngày đó)"));
    m_lDate.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(0, 0, 10, 10), this, IDC_LT_DATE);
    m_lDate.SetFont(&m_read);
    m_lDate.SetFormat(L"dd/MM/yyyy");
    own(0, &m_lDate);
    own(0, AddLabel(m_lblBody, IDC_LT_LBL_BODY, L"Nội dung thư"));
    edit(m_lBody, IDC_LT_BODY, ES_MULTILINE | ES_WANTRETURN | WS_VSCROLL | ES_AUTOVSCROLL, &m_read);
    own(0, &m_lBody);
    own(0, AddLabel(m_lblReflect, IDC_LT_LBL_REFLECT, L"Hồi âm: đọc lại bây giờ, bạn nghĩ gì về lá thư này?"));
    edit(m_lReflect, IDC_LT_REFLECT, ES_MULTILINE | ES_WANTRETURN | WS_VSCROLL | ES_AUTOVSCROLL, &m_read);
    own(0, &m_lReflect);

    // ---- Tab 1: Nhìn lại một năm
    own(1, AddLabel(m_yLabel, IDC_LT_YLABEL, L"Năm:"));
    m_yYear.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this,
                   IDC_LT_YEAR);
    m_yYear.SetFont(&m_font);
    own(1, &m_yYear);
    own(1, AddButton(ID_LT_YCOPY, L"Sao chép báo cáo"));
    edit(m_yReport, IDC_LT_YREPORT, ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL, &m_mono);
    own(1, &m_yReport);
}

void CLettersView::SetTab(int tab)
{
    if (tab == 1 && !ReviewOpen(one::Date::Today(), SysHour()))
        tab = 0;   // chưa đến đêm nhìn lại năm
    if (tab != m_tab)
        SaveAll();
    m_tab = tab;
    for (int t = 0; t < 2; ++t)
        for (CWnd* w : m_tabWnds[t])
            w->ShowWindow(t == tab ? SW_SHOW : SW_HIDE);
    if (CButton* b = static_cast<CButton*>(GetDlgItem(IDC_LT_TAB_LETTERS)))
        b->SetCheck(tab == 0 ? BST_CHECKED : BST_UNCHECKED);
    if (CButton* b = static_cast<CButton*>(GetDlgItem(IDC_LT_TAB_YEAR)))
        b->SetCheck(tab == 1 ? BST_CHECKED : BST_UNCHECKED);
    if (tab == 0)
        ShowLetter();   // cập nhật ẩn/hiện ô hồi âm
    if (tab == 1)
        OnYearChange();
    Layout();
    Invalidate(FALSE);
}

// Chỉ hiện tab "Nhìn lại một năm" vào đêm 29-30/12; ngoài khung giờ đó thì ẩn hẳn.
void CLettersView::UpdateYearTab()
{
    const bool open = ReviewOpen(one::Date::Today(), SysHour());
    if (CWnd* b = GetDlgItem(IDC_LT_TAB_YEAR))
        b->ShowWindow(open ? SW_SHOW : SW_HIDE);
    if (!open && m_tab == 1)
        SetTab(0);
    Layout();
    Invalidate(FALSE);
}

void CLettersView::OnTimer(UINT_PTR id)
{
    if (id != kMinuteTimer)
        return;
    const bool open = ReviewOpen(one::Date::Today(), SysHour());
    CWnd* b = GetDlgItem(IDC_LT_TAB_YEAR);
    if (b && (b->IsWindowVisible() != FALSE) != open)
        UpdateYearTab();
    else
        Invalidate(FALSE);   // cập nhật dòng đếm ngược ở đầu trang khi sang ngày mới
}

bool CLettersView::SaveAll()
{
    return SaveLetterIfDirty();
}

void CLettersView::Navigate(const one::ViewRequest& request)
{
    if (!request.args.is_object())
        return;
    const std::wstring tab = one::JsonGetWString(request.args, "tab");
    if (tab == L"year") {
        SetTab(1);
        return;
    }
    const std::wstring uid = one::JsonGetWString(request.args, "select");
    if (!uid.empty()) {
        SaveAll();
        LoadLetters(uid);
        m_hasCur = false;
        for (const auto& l : m_letters)
            if (l.uid == uid) {
                m_cur = l;
                m_hasCur = true;
            }
        SetTab(0);
        ShowLetter();
        FillLetterList();
    }
}

one::ITableSource* CLettersView::GetExportTable()
{
    m_exportTable.Set(&m_lList, L"thu-gui-chinh-minh");
    return &m_exportTable;
}

// ===========================================================================
// Bố cục & vẽ
// ===========================================================================

void CLettersView::Layout()
{
    if (!m_lList.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&m_font);
    TEXTMETRICW tm{};
    dc.GetTextMetrics(&tm);
    const int lineH = tm.tmHeight;
    const int btnH = lineH + 12;
    dc.SelectObject(&m_title);
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_font);
    m_headerH = 10 + titleH + 2 + lineH + 14;

    // Thanh tab (tab năm chỉ chiếm chỗ khi đang hiện)
    int x = kPad;
    const int tabY = m_headerH;
    for (UINT id : { IDC_LT_TAB_LETTERS, IDC_LT_TAB_YEAR }) {
        CWnd* b = GetDlgItem(id);
        CString t;
        b->GetWindowTextW(t);
        const int w = dc.GetTextExtent(t).cx + 40;
        b->MoveWindow(x, tabY, w, btnH + 4);
        if (b->IsWindowVisible() || id == IDC_LT_TAB_LETTERS)
            x += w + 6;
    }
    const int top = tabY + btnH + 4 + kPad + 4;
    const CRect body(kPad, top, rc.right - kPad, rc.bottom - kPad);
    auto place = [&](CWnd& w, int l, int t, int wd, int h) { w.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };
    auto btnW = [&](UINT id) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        t.Replace(L"&&", L"&");
        return dc.GetTextExtent(t).cx + 28;
    };

    if (m_tab == 0) {
        int bx = body.left;
        for (UINT id : { ID_LT_NEW, ID_LT_SAVE, ID_LT_SEAL, ID_LT_OPEN, ID_LT_DELETE }) {
            const int w = btnW(id);
            GetDlgItem(id)->MoveWindow(bx, body.top, w, btnH);
            bx += w + 6;
        }
        const int cy = body.top + btnH + kPad;
        const int listW = (std::max)(280, (std::min)(440, body.Width() * 34 / 100));
        place(m_lList, body.left, cy, listW, body.bottom - cy);
        const int ex = body.left + listW + kPad * 2;
        const int ew = body.right - ex;
        int y = cy;
        const int infoH = lineH * 2 + 14;
        place(m_lInfo, ex, y, ew, infoH);
        y += infoH + 4;
        place(m_lblTitle, ex, y, ew, lineH);
        y += lineH + 2;
        place(m_lTitle, ex, y, ew, btnH + 6);
        y += btnH + 6 + 8;
        place(m_lblDate, ex, y, ew, lineH);
        y += lineH + 2;
        place(m_lDate, ex, y, 190, btnH + 4);
        y += btnH + 4 + 8;
        place(m_lblBody, ex, y, ew, lineH);
        y += lineH + 2;
        const bool refl = m_hasCur && !m_cur.openedAt.empty();
        const int avail = body.bottom - y;
        if (refl) {
            const int bodyH = (std::max)(60, avail * 52 / 100 - lineH);
            place(m_lBody, ex, y, ew, bodyH);
            y += bodyH + 8;
            place(m_lblReflect, ex, y, ew, lineH);
            y += lineH + 2;
            place(m_lReflect, ex, y, ew, body.bottom - y);
        } else {
            place(m_lBody, ex, y, ew, avail);
        }
    } else {
        place(m_yLabel, body.left, body.top + 6, 40, lineH);
        place(m_yYear, body.left + 44, body.top, 120, 300);
        const int cw = btnW(ID_LT_YCOPY);
        GetDlgItem(ID_LT_YCOPY)->MoveWindow(body.left + 44 + 120 + 10, body.top, cw, btnH);
        const int y = body.top + btnH + kPad;
        place(m_yReport, body.left, y, body.Width(), body.bottom - y);
    }
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CLettersView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CLettersView::OnSetFocus(CWnd* pOldWnd)
{
    CWnd::OnSetFocus(pOldWnd);
    if (m_tab == 0)
        m_lList.SetFocus();
}

void CLettersView::OnPaint()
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
    const std::wstring title = L"✉  Thư gửi chính mình";
    dc.TextOutW(kPad + 4, y, title.c_str(), static_cast<int>(title.size()));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const wchar_t* tagline[] = {
        L"Viết cho bạn của tương lai. Thư được niêm phong và chỉ mở được vào đúng ngày bạn chọn.",
        L"Tổng kết một năm của bạn: thư đã viết, câu trả lời đáng nhớ, chuỗi ngày kiên trì.",
    };
    dc.TextOutW(kPad + 4, y, tagline[m_tab], static_cast<int>(wcslen(tagline[m_tab])));

    // Đếm ngược tới đêm nhìn lại năm (trong vòng 7 ngày trước).
    const one::Date today = one::Date::Today();
    const one::Date first(today.y, kReviewMonth, kReviewFirstDay);
    const int64_t left = first.ToSerial() - today.ToSerial();
    if (left > 0 && left <= kReviewCountdownDays) {
        const std::wstring cd = L"📅  Còn " + std::to_wstring(left) + L" ngày nữa đến đêm Nhìn lại một năm (" +
                                first.ToDisplay() + L")";
        dc.SelectObject(&m_font);
        const CSize sz = dc.GetTextExtent(cd.c_str(), static_cast<int>(cd.size()));
        dc.SetTextColor(kAccent);
        dc.TextOutW((std::max)(kPad + 4, static_cast<int>(rc.right) - static_cast<int>(sz.cx) - kPad - 8), 14, cd.c_str(),
                    static_cast<int>(cd.size()));
    }
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CLettersView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        const int id = pWnd ? pWnd->GetDlgCtrlID() : 0;
        switch (id) {
        case IDC_LT_INFO: c = kAccentDark; break;
        case IDC_LT_LBL_TITLE: case IDC_LT_LBL_DATE: case IDC_LT_LBL_BODY: case IDC_LT_LBL_REFLECT: c = kMuted; break;
        default: break;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

BOOL CLettersView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && (::GetKeyState(VK_CONTROL) & 0x8000) && pMsg->wParam == 'S' && m_tab == 0) {
        OnSaveDraft();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CLettersView::Reload()
{
    if (m_selfBusy)
        return;
    m_repo.Core().Ui().RunGuarded(L"tải lại thư gửi chính mình", [&] { LoadLetters(m_cur.uid); });
    if (!m_letterDirty) {
        m_hasCur = false;
        for (const auto& l : m_letters)
            if (l.uid == m_cur.uid && !m_cur.uid.empty()) {
                m_cur = l;
                m_hasCur = true;
            }
        ShowLetter();
    }
    FillYears();
    if (m_tab == 1)
        OnYearChange();
}

// ===========================================================================
// Tab Thư
// ===========================================================================

void CLettersView::LoadLetters(const std::wstring& selectUid)
{
    (void)selectUid;
    m_letters = m_repo.ListLetters();
    FillLetterList();
}

const Letter* CLettersView::SelectedLetterInList() const
{
    const int i = m_lList.GetNextItem(-1, LVNI_SELECTED);
    if (i < 0)
        return nullptr;
    const size_t idx = static_cast<size_t>(m_lList.GetItemData(i));
    return idx < m_letters.size() ? &m_letters[idx] : nullptr;
}

void CLettersView::FillLetterList()
{
    const bool was = m_selfBusy;
    m_selfBusy = true;
    const one::Date today = one::Date::Today();
    m_lList.SetRedraw(FALSE);
    m_lList.DeleteAllItems();
    int sel = -1;
    for (size_t i = 0; i < m_letters.size(); ++i) {
        const Letter& l = m_letters[i];
        const int row = m_lList.InsertItem(static_cast<int>(i), l.title.c_str());
        m_lList.SetItemData(row, static_cast<DWORD_PTR>(i));
        m_lList.SetItemText(row, 1, StateText(l.State(today)).c_str());
        m_lList.SetItemText(row, 2, l.openDate.empty() ? L"" : Display(l.openDate).c_str());
        if (m_hasCur && !m_cur.uid.empty() && l.uid == m_cur.uid)
            sel = row;
    }
    if (sel >= 0) {
        m_lList.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_lList.EnsureVisible(sel, FALSE);
    }
    m_lList.SetRedraw(TRUE);
    m_lList.Invalidate();
    m_selfBusy = was;
}

void CLettersView::OnLetterCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        const size_t idx = static_cast<size_t>(cd->nmcd.lItemlParam);
        if (idx < m_letters.size() && !(cd->nmcd.uItemState & CDIS_SELECTED)) {
            switch (m_letters[idx].State(one::Date::Today())) {
            case LetterState::Ready:  cd->clrText = kGreen; break;
            case LetterState::Sealed: cd->clrText = kAccentDark; break;
            case LetterState::Opened: cd->clrText = RGB(128, 134, 139); break;
            default: break;
            }
        }
    }
}

// Hiển thị thư m_cur lên các control, bật/tắt theo trạng thái.
void CLettersView::ShowLetter()
{
    const bool was = m_selfBusy;
    m_selfBusy = true;
    const one::Date today = one::Date::Today();
    const bool has = m_hasCur;
    const LetterState st = has ? m_cur.State(today) : LetterState::Draft;
    const bool editable = has && st == LetterState::Draft;
    const bool opened = has && st == LetterState::Opened;
    auto open = one::Date::Parse(m_cur.openDate);

    std::wstring info;
    std::wstring body;
    if (!has) {
        info = L"Chọn một lá thư bên trái, hoặc bấm \"+ Viết thư mới\".\nThư gửi cho chính bạn trong tương lai sẽ được niêm phong cho đến ngày bạn chọn.";
        m_lTitle.SetWindowTextW(L"");
    } else {
        m_lTitle.SetWindowTextW(m_cur.title.c_str());
        switch (st) {
        case LetterState::Draft:
            info = L"Bản nháp — chưa niêm phong. Viết xong, chọn ngày mở rồi bấm \"Niêm phong & gửi\".\nSau khi niêm phong bạn không thể sửa hay đọc lại cho đến ngày mở.";
            body = m_cur.body;
            break;
        case LetterState::Sealed:
            info = L"🔒 Thư đã niêm phong. Nội dung được giấu cho tới ngày " + (open ? open->ToDisplay() : L"?") + L".";
            body = L"🔒  Thư đang được niêm phong.\r\n\r\nCòn " + std::to_wstring(open ? (std::max<int64_t>)(0, DaysBetween(today, *open)) : 0) +
                   L" ngày nữa đến ngày mở (" + (open ? open->ToDisplay() : L"?") +
                   L").\r\nHãy kiên nhẫn — bạn của ngày đó sẽ cảm ơn bạn.";
            break;
        case LetterState::Ready:
            info = L"✉ Thư đã đến ngày mở! Bấm \"Mở thư\" để đọc điều bạn đã viết cho chính mình.";
            body = L"✉  Đã đến ngày mở thư.\r\n\r\nBấm nút \"Mở thư\" phía trên để đọc.";
            break;
        case LetterState::Opened: {
            auto written = one::Date::Parse(m_cur.createdAt.substr(0, 10));
            auto openedOn = one::Date::Parse(m_cur.openedAt.substr(0, 10));
            info = L"Viết ngày " + (written ? written->ToDisplay() : L"?") + L" · mở ngày " +
                   (openedOn ? openedOn->ToDisplay() : L"?");
            if (written && openedOn)
                info += L" · cách nhau " + std::to_wstring(DaysBetween(*written, *openedOn)) + L" ngày";
            body = m_cur.body;
            break;
        }
        }
    }
    m_lInfo.SetWindowTextW(info.c_str());
    m_lBody.SetWindowTextW(ToCrLf(body).c_str());
    m_lBody.SetReadOnly(!editable);
    m_lTitle.SetReadOnly(!editable);
    m_lDate.EnableWindow(editable);
    if (has && open) {
        SYSTEMTIME s = ToSystemTime(*open);
        m_lDate.SetTime(&s);
    } else if (has && st == LetterState::Draft) {
        SYSTEMTIME s = ToSystemTime(one::Date::FromSerial(today.ToSerial() + 365));   // mặc định: một năm sau
        m_lDate.SetTime(&s);
    }
    m_lReflect.SetWindowTextW(ToCrLf(m_cur.reflection).c_str());
    const bool showRefl = opened && m_tab == 0;
    m_lReflect.ShowWindow(showRefl ? SW_SHOW : SW_HIDE);
    m_lblReflect.ShowWindow(showRefl ? SW_SHOW : SW_HIDE);
    m_letterDirty = false;
    UpdateLetterButtons();
    m_selfBusy = was;
    Layout();
}

void CLettersView::UpdateLetterButtons()
{
    const one::Date today = one::Date::Today();
    const LetterState st = m_hasCur ? m_cur.State(today) : LetterState::Draft;
    auto enable = [&](UINT id, bool on) {
        if (CWnd* w = GetDlgItem(id))
            w->EnableWindow(on);
    };
    enable(ID_LT_SAVE, m_hasCur && st == LetterState::Draft);
    enable(ID_LT_SEAL, m_hasCur && st == LetterState::Draft);
    enable(ID_LT_OPEN, m_hasCur && (st == LetterState::Ready || st == LetterState::Sealed));
    enable(ID_LT_DELETE, m_hasCur);
    if (CWnd* w = GetDlgItem(ID_LT_OPEN))
        w->SetWindowTextW(st == LetterState::Sealed ? L"⚠ Mở sớm" : L"✉ Mở thư");
    m_lDate.EnableWindow(m_hasCur && st == LetterState::Draft);
}

bool CLettersView::SaveLetterIfDirty()
{
    if (!m_hasCur || !m_letterDirty)
        return true;
    const LetterState st = m_cur.State(one::Date::Today());
    bool ok = true;
    m_selfBusy = true;
    if (st == LetterState::Draft) {
        Letter l = m_cur;
        l.title = Trim(GetText(m_lTitle));
        l.body = GetText(m_lBody);
        SYSTEMTIME s{};
        if (m_lDate.GetTime(&s) == GDT_VALID)
            l.openDate = one::Date(s.wYear, s.wMonth, s.wDay).ToIsoW();
        if (l.id == 0 && l.title.empty() && Trim(l.body).empty()) {
            m_letterDirty = false;
        } else {
            int64_t id = 0;
            ok = m_repo.Core().Ui().RunGuarded(L"lưu thư nháp", [&] { id = m_repo.SaveDraft(l); });
            if (ok) {
                auto saved = m_repo.GetLetter(id);
                if (saved)
                    m_cur = *saved;
                m_letterDirty = false;
                LoadLetters();
            }
        }
    } else if (st == LetterState::Opened) {
        ok = m_repo.Core().Ui().RunGuarded(L"lưu hồi âm", [&] { m_repo.SaveReflection(m_cur.id, GetText(m_lReflect)); });
        if (ok) {
            m_letterDirty = false;
            if (auto saved = m_repo.GetLetter(m_cur.id))
                m_cur = *saved;
            LoadLetters();
        }
    } else {
        m_letterDirty = false;
    }
    m_selfBusy = false;
    return ok;
}

void CLettersView::OnLetterEdit()
{
    if (!m_selfBusy && m_hasCur)
        m_letterDirty = true;
}

void CLettersView::OnLetterDate(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (!m_selfBusy && m_hasCur)
        m_letterDirty = true;
}

void CLettersView::OnLetterChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_selfBusy || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED))
        return;
    const size_t idx = static_cast<size_t>(m_lList.GetItemData(nm->iItem));
    if (idx >= m_letters.size())
        return;
    const std::wstring uid = m_letters[idx].uid;
    if (m_hasCur && m_cur.uid == uid)
        return;
    if (!SaveLetterIfDirty())
        return;
    m_hasCur = false;
    for (const auto& l : m_letters)
        if (l.uid == uid) {
            m_cur = l;
            m_hasCur = true;
        }
    FillLetterList();
    ShowLetter();
}

void CLettersView::OnNew()
{
    if (!SaveLetterIfDirty())
        return;
    m_cur = Letter{};
    m_hasCur = true;
    m_selfBusy = true;
    m_lList.SetItemState(-1, 0, LVIS_SELECTED);
    m_selfBusy = false;
    ShowLetter();
    m_lTitle.SetFocus();
}

void CLettersView::OnSaveDraft()
{
    m_letterDirty = m_hasCur;
    if (SaveLetterIfDirty()) {
        FillLetterList();
        ShowLetter();
        m_repo.Core().Ui().SetStatusText(L"Đã lưu bản nháp.");
    }
}

void CLettersView::OnSeal()
{
    if (!m_hasCur || m_cur.State(one::Date::Today()) != LetterState::Draft)
        return;
    SYSTEMTIME s{};
    if (m_lDate.GetTime(&s) != GDT_VALID)
        return;
    const one::Date openDate(s.wYear, s.wMonth, s.wDay);
    if (openDate <= one::Date::Today()) {
        AfxMessageBox(L"Ngày mở thư chưa hợp lệ\n\nHãy chọn một ngày sau hôm nay để bạn của tương lai nhận thư.", MB_ICONWARNING);
        return;
    }
    if (Trim(GetText(m_lBody)).empty()) {
        AfxMessageBox(L"Thư còn trống\n\nHãy viết vài dòng cho chính mình trước khi niêm phong.", MB_ICONWARNING);
        return;
    }
    const std::wstring msg = L"Niêm phong và gửi thư này?\n\nSau khi niêm phong, bạn KHÔNG thể sửa và KHÔNG đọc được thư "
                             L"cho đến ngày " + openDate.ToDisplay() + L" (còn " +
                             std::to_wstring(DaysBetween(one::Date::Today(), openDate)) + L" ngày).\n\nĐến ngày đó OneSelf sẽ nhắc bạn mở thư.";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_letterDirty = true;
    if (!SaveLetterIfDirty())
        return;
    m_selfBusy = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"niêm phong thư", [&] { m_repo.Seal(m_cur.id); });
    m_selfBusy = false;
    if (ok) {
        if (auto l = m_repo.GetLetter(m_cur.id))
            m_cur = *l;
        LoadLetters();
        ShowLetter();
        m_repo.Core().Ui().SetStatusText(L"Đã niêm phong thư — hẹn gặp lại vào ngày " + openDate.ToDisplay() + L".");
    }
}

void CLettersView::OnOpenLetter()
{
    if (!m_hasCur)
        return;
    const one::Date today = one::Date::Today();
    const LetterState st = m_cur.State(today);
    if (st == LetterState::Sealed) {
        auto d = one::Date::Parse(m_cur.openDate);
        const std::wstring msg = L"Mở thư sớm hơn dự định?\n\nThư này hẹn mở vào ngày " + (d ? d->ToDisplay() : L"?") +
                                 L" (còn " + std::to_wstring(d ? DaysBetween(today, *d) : 0) +
                                 L" ngày). Mở sớm sẽ làm mất ý nghĩa của việc chờ đợi, và bạn không niêm phong lại được.";
        if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
    } else if (st != LetterState::Ready) {
        return;
    }
    m_selfBusy = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"mở thư", [&] { m_repo.OpenLetter(m_cur.id); });
    m_selfBusy = false;
    if (ok) {
        if (auto l = m_repo.GetLetter(m_cur.id))
            m_cur = *l;
        LoadLetters();
        ShowLetter();
        m_lReflect.SetFocus();
    }
}

void CLettersView::OnDeleteLetter()
{
    if (!m_hasCur)
        return;
    if (m_cur.id == 0) {
        m_hasCur = false;
        m_cur = Letter{};
        m_letterDirty = false;
        ShowLetter();
        return;
    }
    const std::wstring msg = L"Xóa thư \"" + m_cur.title + L"\"?\n\nThư bị xóa không khôi phục được" +
                             (m_cur.State(one::Date::Today()) == LetterState::Sealed ? L", và bạn sẽ không bao giờ đọc được nội dung đã niêm phong." : L".");
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    const int64_t id = m_cur.id;
    m_selfBusy = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"xóa thư", [&] { m_repo.DeleteLetter(id); });
    m_selfBusy = false;
    if (ok) {
        m_hasCur = false;
        m_cur = Letter{};
        m_letterDirty = false;
        LoadLetters();
        ShowLetter();
    }
}

// ===========================================================================
// Tab Nhìn lại một năm
// ===========================================================================

void CLettersView::FillYears()
{
    const int cur = m_yYear.GetCurSel() >= 0 ? static_cast<int>(m_yYear.GetItemData(m_yYear.GetCurSel())) : 0;
    const int thisYear = one::Date::Today().y;
    int first = thisYear;
    for (const auto& l : m_letters)
        if (l.createdAt.size() >= 4)
            first = (std::min)(first, _wtoi(l.createdAt.substr(0, 4).c_str()));
    const bool was = m_selfBusy;
    m_selfBusy = true;
    m_yYear.ResetContent();
    int sel = 0;
    for (int y = thisYear; y >= first; --y) {
        const int idx = m_yYear.AddString(std::to_wstring(y).c_str());
        m_yYear.SetItemData(idx, static_cast<DWORD_PTR>(y));
        if (y == cur)
            sel = idx;
    }
    m_yYear.SetCurSel(sel);
    m_selfBusy = was;
}

void CLettersView::OnYearChange()
{
    const int s = m_yYear.GetCurSel();
    if (s < 0)
        return;
    const int year = static_cast<int>(m_yYear.GetItemData(s));
    m_yReport.SetWindowTextW(BuildYearReport(year).c_str());
}

void CLettersView::OnYearCopy()
{
    CString text;
    m_yReport.GetWindowTextW(text);
    if (!OpenClipboard())
        return;
    ::EmptyClipboard();
    const size_t bytes = (static_cast<size_t>(text.GetLength()) + 1) * sizeof(wchar_t);
    if (HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(::GlobalLock(h), static_cast<const wchar_t*>(text), bytes);
        ::GlobalUnlock(h);
        if (!::SetClipboardData(CF_UNICODETEXT, h))
            ::GlobalFree(h);
    }
    ::CloseClipboard();
    m_repo.Core().Ui().SetStatusText(L"Đã sao chép báo cáo vào bộ nhớ tạm.");
}

std::wstring CLettersView::BuildYearReport(int year)
{
    const one::Date today = one::Date::Today();
    const std::wstring ys = std::to_wstring(year);
    std::wstring r;
    auto line = [&](const std::wstring& s = L"") { r += s + L"\r\n"; };

    line(L"NHÌN LẠI NĂM " + ys);
    line(L"══════════════════════════════════════════");
    line();

    // ---- Thư
    int written = 0, sealed = 0, openedInYear = 0, waiting = 0;
    for (const auto& l : m_letters) {
        if (l.createdAt.compare(0, 4, ys) == 0) {
            ++written;
            if (l.sealed)
                ++sealed;
        }
        if (!l.openedAt.empty() && l.openedAt.compare(0, 4, ys) == 0)
            ++openedInYear;
        if (l.sealed && l.openedAt.empty() && l.createdAt.compare(0, 4, ys) == 0)
            ++waiting;
    }
    line(L"✉  THƯ GỬI CHÍNH MÌNH");
    line(L"   Đã viết: " + std::to_wstring(written) + L"   ·   Đã niêm phong: " + std::to_wstring(sealed) +
         L"   ·   Đã mở trong năm: " + std::to_wstring(openedInYear) + L"   ·   Đang chờ mở: " + std::to_wstring(waiting));
    line();

    // ---- Câu hỏi mỗi ngày (đọc từ module Câu hỏi mỗi ngày)
    const std::vector<YearAnswer> answers = m_repo.ReadAnswersForYear(year);
    std::set<std::wstring> days;
    std::map<int, int> perMonth;
    for (const auto& a : answers) {
        days.insert(a.day);
        if (auto d = one::Date::Parse(a.day))
            ++perMonth[d->m];
    }
    const one::Date yStart(year, 1, 1);
    const one::Date yEnd = year == today.y ? today : one::Date(year, 12, 31);
    const int64_t span = year > today.y ? 0 : DaysBetween(yStart, yEnd) + 1;
    int longest = 0, run = 0;
    for (int64_t s = yStart.ToSerial(); s <= yEnd.ToSerial() && span > 0; ++s) {
        if (days.count(one::Date::FromSerial(s).ToIsoW())) {
            ++run;
            longest = (std::max)(longest, run);
        } else {
            run = 0;
        }
    }
    line(L"💬  CÂU HỎI MỖI NGÀY");
    if (days.empty()) {
        line(L"   Chưa có câu trả lời nào trong năm " + ys + L".");
    } else {
        const int pct = span > 0 ? static_cast<int>(100.0 * static_cast<double>(days.size()) / static_cast<double>(span) + 0.5) : 0;
        line(L"   Đã trả lời " + std::to_wstring(days.size()) + L" / " + std::to_wstring(span) + L" ngày (" +
             std::to_wstring(pct) + L"%)   ·   Chuỗi dài nhất: " + std::to_wstring(longest) + L" ngày");
        line();
        int maxM = 1, bestMonth = 0;
        for (const auto& kv : perMonth)
            if (kv.second > maxM || bestMonth == 0) {
                maxM = (std::max)(maxM, kv.second);
                if (kv.second == maxM)
                    bestMonth = kv.first;
            }
        for (int m = 1; m <= 12; ++m) {
            const int n = perMonth.count(m) ? perMonth[m] : 0;
            const int filled = n * 24 / maxM;
            std::wstring bar;
            for (int i = 0; i < 24; ++i)
                bar += i < filled ? L'█' : L'░';
            wchar_t head[16];
            swprintf_s(head, L"   Th%02d ", m);
            line(std::wstring(head) + bar + L" " + std::to_wstring(n));
        }
        if (bestMonth)
            line(L"\r\n   Tháng kiên trì nhất: tháng " + std::to_wstring(bestMonth) + L" (" + std::to_wstring(perMonth[bestMonth]) +
                 L" ngày).");
    }
    line();

    // ---- Câu trả lời đáng nhớ
    std::vector<const YearAnswer*> stars;
    for (const auto& a : answers)
        if (a.starred)
            stars.push_back(&a);
    line(L"⭐  CÂU TRẢ LỜI ĐÁNG NHỚ");
    if (stars.empty())
        line(L"   Chưa đánh dấu câu nào. Tick \"Đáng nhớ\" trong module Câu hỏi mỗi ngày để lưu lại những câu trả lời tâm đắc.");
    for (size_t i = 0; i < stars.size() && i < 12; ++i) {
        line(L"   • " + Display(stars[i]->day) + L" — " + stars[i]->question);
        line(L"       " + Flatten(stars[i]->answer, 220));
    }
    line();

    // ---- Thư đã mở trong năm
    line(L"📬  THƯ BẠN ĐÃ MỞ TRONG NĂM");
    bool any = false;
    for (const auto& l : m_letters) {
        if (l.openedAt.empty() || l.openedAt.compare(0, 4, ys) != 0)
            continue;
        any = true;
        line(L"   • \"" + l.title + L"\" — viết " + Display(l.createdAt.substr(0, 10)) + L", mở " + Display(l.openedAt.substr(0, 10)));
        if (!l.reflection.empty())
            line(L"       Hồi âm: " + Flatten(l.reflection, 200));
    }
    if (!any)
        line(L"   Chưa mở lá thư nào trong năm này.");
    line();

    // ---- Thư đang chờ
    line(L"🔒  THƯ ĐANG CHỜ ĐẾN NGÀY MỞ");
    any = false;
    for (const auto& l : m_letters) {
        if (!l.sealed || !l.openedAt.empty())
            continue;
        any = true;
        line(L"   • \"" + l.title + L"\" — mở ngày " + Display(l.openDate));
    }
    if (!any)
        line(L"   Chưa có thư nào đang chờ. Hãy viết một lá cho bạn của năm sau.");
    line();
    line(L"──────────────────────────────────────────");
    line(L"Gợi ý: đọc lại báo cáo này vào cuối năm, rồi viết một lá thư mới cho chính mình của năm " + std::to_wstring(year + 1) + L".");
    return r;
}

} // namespace letters
