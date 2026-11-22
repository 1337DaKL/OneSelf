#include "pch.h"
#include "Modules/Calendar/CalendarView.h"
#include "Modules/Calendar/LunarCalendar.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"

namespace calendar {

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(128, 134, 139);
const COLORREF kGrid = RGB(218, 220, 224);
const COLORREF kToday = RGB(217, 48, 37);
const COLORREF kSel = RGB(232, 240, 254);
const int kPad = 8;

CFont& MakeFont(CFont& f, int weight, int pct)
{
    if (!f.GetSafeHandle()) {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = weight;
        lf.lfHeight = lf.lfHeight * pct / 100;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}
CFont& Font() { static CFont f; return MakeFont(f, FW_NORMAL, 100); }
CFont& Small() { static CFont f; return MakeFont(f, FW_NORMAL, 85); }
CFont& Bold() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 115); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }

const wchar_t* const kDow[] = { L"Thứ Hai", L"Thứ Ba", L"Thứ Tư", L"Thứ Năm", L"Thứ Sáu", L"Thứ Bảy", L"Chủ nhật" };

std::wstring OccText(const Occurrence& o)
{
    std::wstring t = o.ev.title;
    if (o.years > 0 && (o.ev.category == L"Sinh nhật" || o.ev.category == L"Kỷ niệm"))
        t += L" (" + std::to_wstring(o.years) + (o.ev.category == L"Sinh nhật" ? L" tuổi)" : L" năm)");
    return t;
}
} // namespace

// ===========================================================================
// CMonthGrid
// ===========================================================================

BEGIN_MESSAGE_MAP(CMonthGrid, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_SIZE()
END_MESSAGE_MAP()

BOOL CMonthGrid::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_BORDER, CRect(), parent, id);
}

void CMonthGrid::SetMonth(int year, int month, std::map<int64_t, std::vector<Occurrence>> events, const Date& selected)
{
    m_year = year;
    m_month = month;
    m_events = std::move(events);
    m_selected = selected;
    Invalidate();
}

Date CMonthGrid::FirstCell() const
{
    const Date first(m_year, m_month, 1);
    return first.AddDays(-((first.DayOfWeek() + 6) % 7));
}

bool CMonthGrid::HitDay(CPoint pt, Date& out) const
{
    CRect rc;
    GetClientRect(&rc);
    const int headH = 24;
    if (pt.y < headH)
        return false;
    const int cw = rc.Width() / 7, ch = (rc.Height() - headH) / 6;
    if (cw <= 0 || ch <= 0)
        return false;
    const int col = (std::min)(6, static_cast<int>(pt.x) / cw), row = (std::min)(5, (static_cast<int>(pt.y) - headH) / ch);
    out = FirstCell().AddDays(row * 7 + col);
    return true;
}

void CMonthGrid::OnLButtonDown(UINT, CPoint pt)
{
    Date d;
    if (HitDay(pt, d)) {
        m_selected = d;
        Invalidate();
        if (onSelect)
            onSelect(d);
    }
}

void CMonthGrid::OnLButtonDblClk(UINT, CPoint pt)
{
    Date d;
    if (HitDay(pt, d) && onActivate)
        onActivate(d);
}

void CMonthGrid::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    const int headH = 24;
    const int cw = rc.Width() / 7, ch = (rc.Height() - headH) / 6;
    CFont* old = dc.SelectObject(&Font());
    static const wchar_t* heads[] = { L"T2", L"T3", L"T4", L"T5", L"T6", L"T7", L"CN" };
    dc.FillSolidRect(0, 0, rc.Width(), headH, RGB(248, 249, 250));
    for (int c = 0; c < 7; ++c) {
        CRect r(c * cw, 0, (c + 1) * cw, headH);
        dc.SetTextColor(c >= 5 ? kToday : kMuted);
        dc.DrawTextW(heads[c], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    const Date today = Date::Today();
    const Date first = FirstCell();
    for (int i = 0; i < 42; ++i) {
        const Date d = first.AddDays(i);
        const int row = i / 7, col = i % 7;
        CRect cell(col * cw, headH + row * ch, (col + 1) * cw, headH + (row + 1) * ch);
        if (d == m_selected)
            dc.FillSolidRect(cell, kSel);
        dc.FillSolidRect(cell.left, cell.bottom - 1, cell.Width(), 1, kGrid);
        dc.FillSolidRect(cell.right - 1, cell.top, 1, cell.Height(), kGrid);
        const bool inMonth = d.m == m_month;
        // ngày dương
        dc.SelectObject(&Bold());
        dc.SetTextColor(!inMonth ? RGB(189, 193, 198) : (col == 6 ? kToday : kText));
        const std::wstring dn = std::to_wstring(d.d);
        if (d == today) {
            CBrush b(kToday);
            CBrush* ob = dc.SelectObject(&b);
            CPen* op = static_cast<CPen*>(dc.SelectStockObject(NULL_PEN));
            dc.Ellipse(cell.left + 3, cell.top + 3, cell.left + 29, cell.top + 29);
            dc.SelectObject(ob);
            dc.SelectObject(op);
            dc.SetTextColor(RGB(255, 255, 255));
        }
        CRect dr(cell.left + 3, cell.top + 3, cell.left + 29, cell.top + 29);
        dc.DrawTextW(dn.c_str(), -1, &dr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        // ngày âm (góc phải)
        const LunarDate l = SolarToLunar(d);
        dc.SelectObject(&Small());
        dc.SetTextColor(inMonth ? kMuted : RGB(210, 212, 215));
        const std::wstring ln = l.day == 1 ? std::to_wstring(l.day) + L"/" + std::to_wstring(l.month) + (l.leap ? L"n" : L"")
                                           : std::to_wstring(l.day);
        CRect lr(cell.left, cell.top + 4, cell.right - 5, cell.top + 22);
        if (l.day == 1 || l.day == 15)
            dc.SetTextColor(inMonth ? RGB(179, 38, 30) : RGB(230, 190, 190));
        dc.DrawTextW(ln.c_str(), -1, &lr, DT_RIGHT | DT_SINGLELINE);
        // sự kiện
        auto f = m_events.find(d.ToSerial());
        if (f != m_events.end()) {
            int y = cell.top + 30;
            for (const auto& o : f->second) {
                if (y + 16 > cell.bottom - 2) {
                    dc.SetTextColor(kMuted);
                    dc.TextOutW(cell.left + 4, y - 2, L"…");
                    break;
                }
                const COLORREF c = one::RgbIntToColorRef(o.ev.color);
                dc.FillSolidRect(cell.left + 3, y + 2, 4, 12, c);
                dc.SetTextColor(c);
                CRect tr(cell.left + 10, y, cell.right - 3, y + 16);
                const std::wstring t = OccText(o);
                dc.DrawTextW(t.c_str(), -1, &tr, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                y += 16;
            }
        }
    }
    dc.SelectObject(old);
}

// ===========================================================================
// CEventDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CEventDlg, CDialogEx)
    ON_BN_CLICKED(IDC_CE_ONCE, &CEventDlg::OnKind)
    ON_BN_CLICKED(IDC_CE_YEARLY, &CEventDlg::OnKind)
    ON_BN_CLICKED(IDC_CE_LUNAR, &CEventDlg::OnKind)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_CE_DATE, &CEventDlg::OnDateChange)
END_MESSAGE_MAP()

CEventDlg::CEventDlg(CalendarService& svc, SpecialDay& e, CWnd* parent) : CDialogEx(IDD_CAL_EVENT, parent), m_svc(svc), m_e(e)
{
}

BOOL CEventDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_e.id ? L"Sửa ngày đặc biệt" : L"Thêm ngày đặc biệt");
    SetDlgItemTextW(IDC_CE_TITLE, m_e.title.c_str());
    CheckRadioButton(IDC_CE_ONCE, IDC_CE_LUNAR, m_e.kind == EventKind::Once ? IDC_CE_ONCE
                                               : m_e.kind == EventKind::LunarYearly ? IDC_CE_LUNAR : IDC_CE_YEARLY);
    SYSTEMTIME st{};
    const Date d = m_e.date.IsValid() ? m_e.date : Date::Today();
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    auto* dtp = static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_CE_DATE));
    dtp->SetFormat(L"dd/MM/yyyy");
    dtp->SetTime(&st);
    if (m_e.kind == EventKind::LunarYearly) {
        SetDlgItemInt(IDC_CE_LDAY, static_cast<UINT>(m_e.lunarDay), FALSE);
        SetDlgItemInt(IDC_CE_LMONTH, static_cast<UINT>(m_e.lunarMonth), FALSE);
    } else {
        FillLunarFromDate();
    }
    auto* cat = static_cast<CComboBox*>(GetDlgItem(IDC_CE_CATEGORY));
    for (const wchar_t* c : { L"Sinh nhật", L"Kỷ niệm", L"Giỗ", L"Ngày lễ", L"Hẹn", L"Khác" })
        cat->AddString(c);
    SetDlgItemTextW(IDC_CE_CATEGORY, m_e.category.empty() ? L"Sinh nhật" : m_e.category.c_str());
    SetDlgItemInt(IDC_CE_REMIND, static_cast<UINT>(m_e.remindDays), FALSE);
    SetDlgItemTextW(IDC_CE_NOTE, m_e.note.c_str());
    OnKind();
    return TRUE;
}

void CEventDlg::FillLunarFromDate()
{
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_CE_DATE))->GetTime(&st);
    const LunarDate l = SolarToLunar(Date(st.wYear, st.wMonth, st.wDay));
    SetDlgItemInt(IDC_CE_LDAY, static_cast<UINT>(l.day), FALSE);
    SetDlgItemInt(IDC_CE_LMONTH, static_cast<UINT>(l.month), FALSE);
    SetDlgItemTextW(IDC_CE_LINFO, (L"= " + LunarText(l)).c_str());
}

void CEventDlg::OnKind()
{
    const bool lunar = IsDlgButtonChecked(IDC_CE_LUNAR) == BST_CHECKED;
    GetDlgItem(IDC_CE_LDAY)->EnableWindow(lunar);
    GetDlgItem(IDC_CE_LMONTH)->EnableWindow(lunar);
}

void CEventDlg::OnDateChange(NMHDR*, LRESULT* pResult)
{
    FillLunarFromDate();
    *pResult = 0;
}

void CEventDlg::OnOK()
{
    SpecialDay e = m_e;
    CString s;
    GetDlgItemTextW(IDC_CE_TITLE, s);
    e.title = s.Trim().GetString();
    e.kind = IsDlgButtonChecked(IDC_CE_ONCE) == BST_CHECKED   ? EventKind::Once
             : IsDlgButtonChecked(IDC_CE_LUNAR) == BST_CHECKED ? EventKind::LunarYearly
                                                               : EventKind::Yearly;
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_CE_DATE))->GetTime(&st);
    e.date = Date(st.wYear, st.wMonth, st.wDay);
    e.lunarDay = static_cast<int>(GetDlgItemInt(IDC_CE_LDAY, nullptr, FALSE));
    e.lunarMonth = static_cast<int>(GetDlgItemInt(IDC_CE_LMONTH, nullptr, FALSE));
    GetDlgItemTextW(IDC_CE_CATEGORY, s);
    e.category = s.Trim().GetString();
    e.remindDays = static_cast<int>(GetDlgItemInt(IDC_CE_REMIND, nullptr, FALSE));
    GetDlgItemTextW(IDC_CE_NOTE, s);
    e.note = s.Trim().GetString();
    if (e.category == L"Sinh nhật") e.color = 0xD93025;
    else if (e.category == L"Kỷ niệm") e.color = 0xE37400;
    else if (e.category == L"Giỗ") e.color = 0x5F6368;
    else if (e.category == L"Ngày lễ") e.color = 0x188038;
    else if (e.category == L"Hẹn") e.color = 0x1A73E8;
    else e.color = 0x9334E6;
    try {
        e.id = m_svc.Save(e);
    } catch (const std::exception& ex) {
        AfxMessageBox(one::WhatW(ex).c_str(), MB_ICONWARNING);
        return;
    }
    m_e = e;
    CDialogEx::OnOK();
}

// ===========================================================================
// CCalendarView
// ===========================================================================

BEGIN_MESSAGE_MAP(CCalendarView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_CAL_PREV, ID_CAL_DELETE, &CCalendarView::OnCommandRange)
    ON_NOTIFY(NM_DBLCLK, IDC_CV_UPCOMING, &CCalendarView::OnUpcomingDblClk)
END_MESSAGE_MAP()

CCalendarView::CCalendarView(CalendarService& svc) : m_svc(svc)
{
    const Date t = Date::Today();
    m_year = t.y;
    m_month = t.m;
    m_selected = t;
}

CCalendarView::~CCalendarView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

BOOL CCalendarView::CreateView(CWnd* parent)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    auto add = [&](UINT id, const wchar_t* t) {
        auto b = std::make_unique<CButton>();
        b->Create(t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(), this, id);
        b->SetFont(&Font());
        m_buttons.push_back(std::move(b));
    };
    add(ID_CAL_PREV, L"◀");
    add(ID_CAL_NEXT, L"▶");
    add(ID_CAL_TODAY, L"Hôm nay");
    add(ID_CAL_ADD, L"+ Thêm ngày đặc biệt");
    add(ID_CAL_EDIT, L"Sửa...");
    add(ID_CAL_DELETE, L"Xóa");
    m_grid.Create(this, IDC_CV_GRID);
    m_grid.onSelect = [this](const Date& d) { ShowDay(d); };
    m_grid.onActivate = [this](const Date& d) {
        ShowDay(d);
        Edit(0, d);
    };
    m_upcoming.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                          LVS_NOSORTHEADER,
                      CRect(), this, IDC_CV_UPCOMING);
    m_upcoming.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_upcoming.SetFont(&Font());
    m_upcoming.InsertColumn(0, L"Ngày", LVCFMT_LEFT, 85);
    m_upcoming.InsertColumn(1, L"Còn", LVCFMT_RIGHT, 60);
    m_upcoming.InsertColumn(2, L"Sự kiện", LVCFMT_LEFT, 190);
    m_dayInfo.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_CV_DAYINFO);
    m_dayInfo.SetFont(&Font());
    m_sub = m_svc.Core().Events().Subscribe("calendar.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    Reload();
    return TRUE;
}

void CCalendarView::Reload()
{
    const Date first(m_year, m_month, 1);
    const Date gridFrom = first.AddDays(-7), gridTo = first.AddDays(45);
    std::map<int64_t, std::vector<Occurrence>> map;
    m_svc.Core().Ui().RunGuarded(L"tải lịch", [&] {
        for (auto& o : m_svc.Between(gridFrom, gridTo))
            map[o.date.ToSerial()].push_back(o);
        const Date today = Date::Today();
        m_upcomingRows = m_svc.Between(today, today.AddDays(365));
    });
    m_grid.SetMonth(m_year, m_month, std::move(map), m_selected);
    m_upcoming.SetRedraw(FALSE);
    m_upcoming.DeleteAllItems();
    const Date today = Date::Today();
    for (int i = 0; i < static_cast<int>(m_upcomingRows.size()) && i < 60; ++i) {
        const Occurrence& o = m_upcomingRows[static_cast<size_t>(i)];
        m_upcoming.InsertItem(i, o.date.ToDisplay().c_str());
        m_upcoming.SetItemData(i, static_cast<DWORD_PTR>(o.ev.id));
        const int64_t left = o.date.ToSerial() - today.ToSerial();
        m_upcoming.SetItemText(i, 1, left == 0 ? L"hôm nay" : (std::to_wstring(left) + L" ngày").c_str());
        m_upcoming.SetItemText(i, 2, OccText(o).c_str());
    }
    m_upcoming.SetRedraw(TRUE);
    ShowDay(m_selected);
    Invalidate(FALSE);
}

void CCalendarView::ShowDay(const Date& d)
{
    m_selected = d;
    const LunarDate l = SolarToLunar(d);
    std::wstring t = std::wstring(kDow[(d.DayOfWeek() + 6) % 7]) + L", " + d.ToDisplay() + L"\r\nÂm lịch: ngày " +
                     LunarText(l);
    m_dayRows.clear();
    m_svc.Core().Ui().RunGuarded(L"tải ngày", [&] { m_dayRows = m_svc.Between(d, d); });
    if (m_dayRows.empty())
        t += L"\r\n(Không có ngày đặc biệt. Nhấp đúp vào ô ngày để thêm.)";
    for (const auto& o : m_dayRows)
        t += L"\r\n• " + OccText(o) + (o.ev.note.empty() ? L"" : L" — " + o.ev.note);
    m_dayInfo.SetWindowTextW(t.c_str());
}

int64_t CCalendarView::SelectedEvent() const
{
    const int sel = m_upcoming.GetNextItem(-1, LVNI_SELECTED);
    if (sel >= 0)
        return static_cast<int64_t>(m_upcoming.GetItemData(sel));
    return m_dayRows.empty() ? 0 : m_dayRows.front().ev.id;
}

void CCalendarView::Edit(int64_t id, const Date& on)
{
    SpecialDay e;
    if (id) {
        auto x = m_svc.Get(id);
        if (!x)
            return;
        e = *x;
    } else {
        e.date = on;
    }
    CEventDlg dlg(m_svc, e, this);
    if (dlg.DoModal() == IDOK)
        Reload();
}

void CCalendarView::OnCommandRange(UINT id)
{
    switch (id) {
    case ID_CAL_PREV:
        if (--m_month < 1) {
            m_month = 12;
            --m_year;
        }
        Reload();
        break;
    case ID_CAL_NEXT:
        if (++m_month > 12) {
            m_month = 1;
            ++m_year;
        }
        Reload();
        break;
    case ID_CAL_TODAY: {
        const Date t = Date::Today();
        m_year = t.y;
        m_month = t.m;
        m_selected = t;
        Reload();
        break;
    }
    case ID_CAL_ADD: Edit(0, m_selected); break;
    case ID_CAL_EDIT:
        if (const int64_t e = SelectedEvent())
            Edit(e, m_selected);
        break;
    case ID_CAL_DELETE:
        if (const int64_t e = SelectedEvent()) {
            auto x = m_svc.Get(e);
            if (x && AfxMessageBox((L"Xóa \"" + x->title + L"\"?").c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
                m_svc.Core().Ui().RunGuarded(L"xóa ngày đặc biệt", [&] { m_svc.Delete(e); });
        }
        break;
    default: break;
    }
}

void CCalendarView::OnUpcomingDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (const int64_t e = SelectedEvent())
        Edit(e, m_selected);
}

void CCalendarView::Layout()
{
    if (!m_upcoming.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Big());
    m_headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
    dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    int x = kPad;
    const int y = m_headerH;
    for (auto& b : m_buttons) {
        CString t;
        b->GetWindowTextW(t);
        const UINT id = static_cast<UINT>(b->GetDlgCtrlID());
        int w = dc.GetTextExtent(t).cx + 24;
        if (id == ID_CAL_PREV || id == ID_CAL_NEXT)
            w = btnH + 6;
        if (id == ID_CAL_TODAY)
            x += 160;   // chỗ cho tên tháng (vẽ tay)
        if (id == ID_CAL_ADD)
            x += 14;
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }
    const int top = y + btnH + 8;
    const int rightW = (std::min)(380, rc.Width() / 3);
    const int gridW = (std::max)(200, rc.Width() - 3 * kPad - rightW);
    m_grid.MoveWindow(kPad, top, gridW, (std::max)(100, static_cast<int>(rc.bottom) - kPad - top));
    const int rx = kPad * 2 + gridW;
    const int infoH = 7 * lineH;
    m_dayInfo.MoveWindow(rx, top, rightW, infoH);
    m_upcoming.MoveWindow(rx, top + infoH + 6, rightW, (std::max)(10, static_cast<int>(rc.bottom) - kPad - top - infoH - 6));
    m_upcoming.SetColumnWidth(2, rightW - 150);
    dc.SelectObject(old);
}

void CCalendarView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CCalendarView::OnPaint()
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
    dc.TextOutW(kPad + 4, 6, L"Lịch & ngày đặc biệt");
    // Tên tháng giữa hai nút ◀ ▶ và "Hôm nay"
    CRect next;
    GetDlgItem(ID_CAL_NEXT)->GetWindowRect(&next);
    ScreenToClient(&next);
    dc.SelectObject(&Bold());
    const std::wstring title = L"Tháng " + std::to_wstring(m_month) + L"/" + std::to_wstring(m_year);
    CRect tr(next.right + 8, next.top, next.right + 160, next.bottom);
    dc.DrawTextW(title.c_str(), -1, &tr, DT_VCENTER | DT_SINGLELINE);
    dc.SelectObject(old);
}

HBRUSH CCalendarView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace calendar
