#include "pch.h"
#include "Modules/Checklist/Views/ChecklistView.h"
#include "Modules/Checklist/Views/ChecklistDialogs.h"
#include "Modules/Checklist/ChecklistRes.h"
#include "Core/Sdk/Errors.h"

namespace checklist {

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kDone = RGB(128, 134, 139);
const COLORREF kOff = RGB(170, 174, 179);
const COLORREF kRed = RGB(197, 34, 31);
const COLORREF kGreen = RGB(24, 128, 56);
const COLORREF kAccent = RGB(18, 133, 120);
const int kPad = 8;

enum Col { ColTitle, ColDue, ColRepeat, ColNote, ColDoneAt };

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
CFont& Bold() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 100); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }

std::wstring VietnameseDay(const Date& d)
{
    static const wchar_t* const days[] = { L"Chủ nhật", L"Thứ Hai", L"Thứ Ba", L"Thứ Tư",
                                           L"Thứ Năm", L"Thứ Sáu", L"Thứ Bảy" };
    return std::wstring(days[d.DayOfWeek()]) + L", " + d.ToDisplay();
}

int NowMinute()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
}
} // namespace

BEGIN_MESSAGE_MAP(CChecklistView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_CL_PREV, ID_CL_TOGGLE, &CChecklistView::OnCommandRange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_CV_DATE, &CChecklistView::OnDateChange)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_CV_LIST, &CChecklistView::OnListItemChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_CV_LIST, &CChecklistView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_CV_LIST, &CChecklistView::OnListCustomDraw)
    ON_NOTIFY(LVN_KEYDOWN, IDC_CV_LIST, &CChecklistView::OnListKeyDown)
    ON_CBN_SELCHANGE(IDC_CV_PERIOD, &CChecklistView::OnPeriodChange)
END_MESSAGE_MAP()

CChecklistView::CChecklistView(ChecklistService& svc) : m_svc(svc), m_date(Date::Today())
{
}

CChecklistView::~CChecklistView()
{
    m_sub.Reset();
    m_subDay.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CChecklistView::AddButton(UINT id, const wchar_t* text)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

BOOL CChecklistView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    AddButton(ID_CL_PREV, L"◀");
    m_dateCtrl.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(), this, IDC_CV_DATE);
    m_dateCtrl.SetFont(&Font());
    m_dateCtrl.SetFormat(L"dd/MM/yyyy");
    AddButton(ID_CL_NEXT, L"▶");
    AddButton(ID_CL_TODAY, L"Hôm nay");
    AddButton(ID_CL_TOGGLE, L"Xong / chưa xong");
    AddButton(ID_CL_ADD, L"+ Thêm việc");
    AddButton(ID_CL_EDIT, L"Sửa...");
    AddButton(ID_CL_DELETE, L"Xóa");
    AddButton(ID_CL_UP, L"Lên");
    AddButton(ID_CL_DOWN, L"Xuống");

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                      LVS_NOSORTHEADER,
                  CRect(), this, IDC_CV_LIST);
    m_list.SetExtendedStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&Font());
    m_list.InsertColumn(ColTitle, L"Việc", LVCFMT_LEFT, 260);
    m_list.InsertColumn(ColDue, L"Hạn", LVCFMT_LEFT, 60);
    m_list.InsertColumn(ColRepeat, L"Lặp lại", LVCFMT_LEFT, 150);
    m_list.InsertColumn(ColNote, L"Ghi chú", LVCFMT_LEFT, 200);
    m_list.InsertColumn(ColDoneAt, L"Xong lúc", LVCFMT_LEFT, 70);

    m_chart = m_svc.Core().Ui().CreateChart(this, IDC_CV_CHART);
    m_chart->SetEmptyText(L"Chưa đánh dấu xong việc nào trong khoảng này.");
    m_chart->GetWnd()->ShowWindow(SW_SHOW);
    m_period.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this,
                    IDC_CV_PERIOD);
    m_period.SetFont(&Font());
    for (auto k : { one::PeriodKind::Day, one::PeriodKind::Week, one::PeriodKind::Month, one::PeriodKind::Year })
        m_period.AddString((std::wstring(L"Tiến độ ") + one::PeriodKindName(k)).c_str());
    m_period.SetCurSel(0);
    m_itemStats.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER,
                       CRect(), this, IDC_CV_ITEMSTATS);
    m_itemStats.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_itemStats.SetFont(&Font());
    m_itemStats.InsertColumn(0, L"Việc", LVCFMT_LEFT, 200);
    m_itemStats.InsertColumn(1, L"Đã xong", LVCFMT_RIGHT, 80);
    m_itemStats.InsertColumn(2, L"Tỉ lệ", LVCFMT_RIGHT, 60);

    m_sub = m_svc.Core().Events().Subscribe("checklist.*", [this](const one::Event&) {
        if (GetSafeHwnd() && !m_filling)
            Reload();
    });
    m_subDay = m_svc.Core().Events().Subscribe("core.day.changed", [this](const one::Event&) {
        if (!GetSafeHwnd())
            return;
        if (m_followToday)
            SetDate(Date::Today());
        else
            Reload();
    });
    SetDate(Date::Today());
    Navigate(request);
    return TRUE;
}

void CChecklistView::Navigate(const one::ViewRequest& request)
{
    if (request.args.is_object() && request.args.contains("date") && request.args["date"].is_string())
        if (auto d = Date::Parse(request.args["date"].get<std::string>()))
            SetDate(*d);
}

void CChecklistView::SetDate(const Date& d)
{
    m_date = d;
    m_followToday = d == Date::Today();
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    m_filling = true;
    m_dateCtrl.SetTime(&st);
    m_filling = false;
    Reload();
}

void CChecklistView::Reload()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    const int64_t selId = sel >= 0 ? static_cast<int64_t>(m_list.GetItemData(sel)) : 0;
    m_svc.Core().Ui().RunGuarded(L"tải checklist", [&] {
        m_entries = m_svc.Day(m_date);
        m_streak = m_svc.PerfectStreak();
    });
    m_done = m_total = 0;
    for (const auto& e : m_entries)
        if (e.scheduled) {
            ++m_total;
            if (e.checked)
                ++m_done;
        }
    FillList();
    for (int i = 0; i < m_list.GetItemCount(); ++i)
        if (static_cast<int64_t>(m_list.GetItemData(i)) == selId) {
            m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            break;
        }
    FillChart();
    FillItemStats();
    Layout();
    UpdateButtons();
    Invalidate(FALSE);
}

void CChecklistView::FillList()
{
    m_filling = true;
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        const DayEntry& e = m_entries[static_cast<size_t>(i)];
        std::wstring title = e.item.title;
        if (!e.item.active)
            title += L"  (đã tắt)";
        else if (!e.scheduled)
            title += L"  (không áp dụng ngày này)";
        m_list.InsertItem(i, title.c_str());
        m_list.SetItemData(i, static_cast<DWORD_PTR>(e.item.id));
        m_list.SetItemText(i, ColDue, e.item.dueMinute ? FormatHm(*e.item.dueMinute).c_str() : L"");
        m_list.SetItemText(i, ColRepeat, RepeatText(e.item).c_str());
        m_list.SetItemText(i, ColNote, e.item.note.c_str());
        m_list.SetItemText(i, ColDoneAt, e.checked && e.checkedAt.size() >= 16 ? e.checkedAt.substr(11, 5).c_str() : L"");
        m_list.SetCheck(i, e.checked ? TRUE : FALSE);
    }
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();
    m_filling = false;
}

void CChecklistView::FillChart()
{
    one::ChartModel model;
    model.title = std::wstring(L"Tỉ lệ hoàn thành (") + one::PeriodKindName(m_kind) + L")";
    model.xAxis = one::AxisKind::Category;
    model.yFormat = one::ValueFmt::Percent;
    model.yMin = 0;
    model.yMax = 100;
    one::ChartSeries s;
    s.name = L"% việc đã xong";
    s.kind = one::SeriesKind::Bar;
    s.color = kAccent;
    s.markers = false;
    const Date today = Date::Today();
    bool any = false;
    m_svc.Core().Ui().RunGuarded(L"tính thống kê checklist", [&] {
        const auto periods = one::RecentPeriods(m_kind, today, one::DefaultPeriodCount(m_kind));
        const auto stats = m_svc.Stats(periods.front().from, today);
        for (size_t i = 0; i < periods.size(); ++i) {
            DayStat sum;
            for (int64_t d = periods[i].from.ToSerial(); d <= (std::min)(periods[i].to.ToSerial(), today.ToSerial()); ++d) {
                auto f = stats.find(d);
                if (f != stats.end()) {
                    sum.total += f->second.total;
                    sum.done += f->second.done;
                }
            }
            const double pct = sum.total ? 100.0 * sum.done / sum.total : 0.0;
            any = any || sum.done > 0;
            s.points.push_back({ static_cast<double>(i), pct,
                                 periods[i].label + L": " + std::to_wstring(sum.done) + L"/" + std::to_wstring(sum.total) +
                                     L" lượt việc",
                                 false });
        }
        // Tóm tắt 4 mốc
        m_summary.clear();
        for (auto k : { one::PeriodKind::Day, one::PeriodKind::Week, one::PeriodKind::Month, one::PeriodKind::Year }) {
            const auto r = one::PeriodContaining(k, today);
            const DayStat sum = m_svc.Sum(r.from, r.to);
            static const wchar_t* const names[] = { L"Hôm nay", L"Tuần này", L"Tháng này", L"Năm nay" };
            wchar_t b[128];
            swprintf_s(b, L"%s: %d/%d lượt việc (%d%%)", names[static_cast<int>(k)], sum.done, sum.total,
                       sum.total ? sum.done * 100 / sum.total : 0);
            m_summary.push_back(b);
        }
    });
    // Nhãn trục X: giữ thưa để không chồng chữ (renderer lấy nhãn từ điểm)
    if (any)
        model.series.push_back(std::move(s));
    m_chart->SetModel(model);
}

void CChecklistView::FillItemStats()
{
    const auto r = one::PeriodContaining(m_kind, Date::Today());
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT;
    std::wstring head = L"Việc — " + r.title;
    col.pszText = head.data();
    m_itemStats.SetColumn(0, &col);
    m_itemStats.SetRedraw(FALSE);
    m_itemStats.DeleteAllItems();
    std::vector<ItemPeriodStat> stats;
    m_svc.Core().Ui().RunGuarded(L"tính thống kê theo việc", [&] { stats = m_svc.ItemStats(r.from, r.to); });
    std::stable_sort(stats.begin(), stats.end(), [](const ItemPeriodStat& a, const ItemPeriodStat& b) {
        const double ra = a.scheduled ? double(a.done) / a.scheduled : -1, rb = b.scheduled ? double(b.done) / b.scheduled : -1;
        return ra > rb;
    });
    int i = 0;
    for (const auto& s : stats) {
        if (!s.scheduled)
            continue;
        m_itemStats.InsertItem(i, s.item.title.c_str());
        m_itemStats.SetItemText(i, 1, (std::to_wstring(s.done) + L"/" + std::to_wstring(s.scheduled)).c_str());
        m_itemStats.SetItemText(i, 2, (std::to_wstring(s.done * 100 / s.scheduled) + L"%").c_str());
        ++i;
    }
    m_itemStats.SetRedraw(TRUE);
}

void CChecklistView::OnPeriodChange()
{
    const int sel = m_period.GetCurSel();
    if (sel < 0)
        return;
    m_kind = static_cast<one::PeriodKind>(sel);
    FillChart();
    FillItemStats();
    Invalidate(FALSE);
}

void CChecklistView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Big());
    const int bigH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    m_headerH = 8 + bigH + 6;
    m_toolbarH = btnH + 8;
    m_summaryH = lineH + 22;

    int x = kPad;
    const int y = m_headerH;
    auto width = [&](CWnd* w) {
        CString t;
        w->GetWindowTextW(t);
        return dc.GetTextExtent(t).cx + 24;
    };
    for (auto& b : m_buttons) {
        const UINT id = static_cast<UINT>(b->GetDlgCtrlID());
        int w = width(b.get());
        if (id == ID_CL_PREV || id == ID_CL_NEXT)
            w = btnH + 6;
        if (id == ID_CL_TOGGLE || id == ID_CL_ADD)
            x += 14;
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
        if (id == ID_CL_PREV) {
            m_dateCtrl.MoveWindow(x, y, 112, btnH);
            x += 116;
        }
    }

    const int top = y + m_toolbarH + m_summaryH;
    const CRect body(kPad, top, rc.right - kPad, rc.bottom - kPad);
    const int listW = (std::max)(300, body.Width() * 58 / 100);
    m_list.MoveWindow(body.left, body.top, listW, body.Height());
    const int rx = body.left + listW + kPad;
    const int rw = (std::max)(10, body.Width() - listW - kPad);
    m_period.MoveWindow(rx, body.top, 200, 300);
    const int chartTop = body.top + btnH + 6;
    const int chartH = (std::max)(120, (std::min)(260, body.Height() * 42 / 100));
    m_chart->GetWnd()->MoveWindow(rx, chartTop, rw, chartH);
    const int sumH = 2 * (lineH + 4) + 8;
    m_summaryRect.SetRect(rx, chartTop + chartH + 6, rx + rw, chartTop + chartH + 6 + sumH);
    const int statsTop = m_summaryRect.bottom + 4;
    m_itemStats.MoveWindow(rx, statsTop, rw, (std::max)(10, static_cast<int>(body.bottom) - statsTop));
    m_itemStats.SetColumnWidth(0, (std::max)(120, rw - 150));
    dc.SelectObject(old);
}

void CChecklistView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CChecklistView::OnPaint()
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
    dc.TextOutW(kPad + 4, 6, L"Checklist");

    // Dòng tóm tắt: ngày + tiến độ + thanh %
    const int y = m_headerH + m_toolbarH;
    dc.SelectObject(&Bold());
    std::wstring head = VietnameseDay(m_date);
    if (m_date == Date::Today())
        head += L" (hôm nay)";
    dc.TextOutW(kPad + 4, y, head.c_str(), static_cast<int>(head.size()));
    const int hx = kPad + 4 + dc.GetTextExtent(head.c_str(), static_cast<int>(head.size())).cx + 16;
    dc.SelectObject(&Font());
    std::wstring prog;
    COLORREF progColor = kMuted;
    if (m_total == 0) {
        prog = L"Không có việc nào cho ngày này.";
    } else {
        prog = L"Đã xong " + std::to_wstring(m_done) + L"/" + std::to_wstring(m_total) + L" việc";
        if (m_done == m_total) {
            prog += L" — tuyệt vời!";
            progColor = kGreen;
        } else if (m_date == Date::Today()) {
            int overdue = 0;
            for (const auto& e : m_entries)
                if (e.scheduled && !e.checked && e.item.dueMinute && *e.item.dueMinute < NowMinute())
                    ++overdue;
            if (overdue) {
                prog += L" · " + std::to_wstring(overdue) + L" việc đã quá giờ";
                progColor = kRed;
            }
        }
    }
    dc.SetTextColor(progColor);
    dc.TextOutW(hx, y, prog.c_str(), static_cast<int>(prog.size()));
    const int barX = hx + dc.GetTextExtent(prog.c_str(), static_cast<int>(prog.size())).cx + 16;
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    if (m_total > 0 && barX + 120 < rc.right) {
        const int barW = 160;
        dc.FillSolidRect(barX, y + lineH / 2 - 3, barW, 7, RGB(232, 234, 237));
        dc.FillSolidRect(barX, y + lineH / 2 - 3, barW * m_done / m_total, 7, m_done == m_total ? kGreen : kAccent);
    }
    std::wstring streak = L"Chuỗi ngày xong 100%: " + std::to_wstring(m_streak) + L" ngày";
    dc.SetTextColor(kMuted);
    CRect sr(rc.right - kPad - 300, y, rc.right - kPad, y + lineH + 2);
    dc.DrawTextW(streak.c_str(), static_cast<int>(streak.size()), &sr, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);

    // Tóm tắt tiến độ: hôm nay / tuần / tháng / năm (2 cột x 2 dòng)
    dc.SelectObject(&Font());
    for (size_t i = 0; i < m_summary.size(); ++i) {
        const int colW = m_summaryRect.Width() / 2;
        CRect cell(m_summaryRect.left + static_cast<int>(i % 2) * colW, m_summaryRect.top + static_cast<int>(i / 2) * (lineH + 4),
                   m_summaryRect.left + static_cast<int>(i % 2 + 1) * colW, m_summaryRect.top + static_cast<int>(i / 2 + 1) * (lineH + 4));
        dc.SetTextColor(i == 0 ? kText : kMuted);
        dc.DrawTextW(m_summary[i].c_str(), static_cast<int>(m_summary[i].size()), &cell,
                     DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    dc.SelectObject(old);
}

HBRUSH CChecklistView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

const DayEntry* CChecklistView::Selected() const
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (sel < 0 || sel >= static_cast<int>(m_entries.size()))
        return nullptr;
    return &m_entries[static_cast<size_t>(sel)];
}

void CChecklistView::UpdateButtons()
{
    const DayEntry* e = Selected();
    for (UINT id : { ID_CL_EDIT, ID_CL_DELETE, ID_CL_UP, ID_CL_DOWN })
        GetDlgItem(id)->EnableWindow(e != nullptr);
    GetDlgItem(ID_CL_TOGGLE)->EnableWindow(e && e->scheduled && m_date.ToSerial() <= Date::Today().ToSerial());
    GetDlgItem(ID_CL_TODAY)->EnableWindow(!(m_date == Date::Today()));
}

void CChecklistView::OnDateChange(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (m_filling)
        return;
    SYSTEMTIME st{};
    m_dateCtrl.GetTime(&st);
    m_date = Date(st.wYear, st.wMonth, st.wDay);
    m_followToday = m_date == Date::Today();
    Reload();
}

void CChecklistView::OnCommandRange(UINT id)
{
    switch (id) {
    case ID_CL_PREV:   SetDate(m_date.AddDays(-1)); break;
    case ID_CL_NEXT:   SetDate(m_date.AddDays(1)); break;
    case ID_CL_TODAY:  SetDate(Date::Today()); break;
    case ID_CL_ADD:    Edit(true); break;
    case ID_CL_EDIT:   Edit(false); break;
    case ID_CL_DELETE: Delete(); break;
    case ID_CL_TOGGLE: Toggle(m_list.GetNextItem(-1, LVNI_SELECTED)); break;
    case ID_CL_UP:
    case ID_CL_DOWN:
        if (const DayEntry* e = Selected()) {
            const int64_t itemId = e->item.id;
            m_svc.Core().Ui().RunGuarded(L"sắp xếp việc", [&] { m_svc.Move(itemId, id == ID_CL_UP ? -1 : 1); });
        }
        break;
    default: break;
    }
}

void CChecklistView::Edit(bool create)
{
    Item it;
    if (!create) {
        const DayEntry* e = Selected();
        if (!e)
            return;
        it = e->item;
    }
    CItemDlg dlg(m_svc, it, this);
    dlg.DoModal();
}

void CChecklistView::Delete()
{
    const DayEntry* e = Selected();
    if (!e)
        return;
    const Item it = e->item;
    const std::wstring msg = L"Xóa việc \"" + it.title +
                             L"\" và toàn bộ lịch sử đánh dấu của nó?\n\n(Muốn tạm dừng thì Sửa > bỏ chọn \"Đang dùng\".)";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa việc", [&] { m_svc.Delete(it.id); });
}

void CChecklistView::Toggle(int row)
{
    if (row < 0 || row >= static_cast<int>(m_entries.size()))
        return;
    const DayEntry e = m_entries[static_cast<size_t>(row)];
    if (!e.scheduled) {
        m_svc.Core().Ui().SetStatusText(L"Việc \"" + e.item.title + L"\" không áp dụng cho ngày này.");
        FillList();
        return;
    }
    const bool ok = m_svc.Core().Ui().RunGuarded(L"đánh dấu việc", [&] {
        m_svc.SetChecked(e.item.id, m_date, !e.checked);
    });
    if (!ok)
        FillList();
    else if (!e.checked)
        m_svc.Core().Ui().SetStatusText(L"Đã xong: " + e.item.title);
}

void CChecklistView::OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_filling)
        return;
    if ((nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK) && nm->iItem >= 0 &&
        (nm->uOldState & LVIS_STATEIMAGEMASK) != 0) {
        // Người dùng tích/bỏ tích ô vuông. Xử lý sau khi ListView cập nhật xong (tránh đệ quy khi nạp lại).
        const int row = nm->iItem;
        const bool nowChecked = ((nm->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
        if (row < static_cast<int>(m_entries.size()) && m_entries[static_cast<size_t>(row)].checked != nowChecked) {
            m_list.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            PostMessage(WM_COMMAND, MAKEWPARAM(ID_CL_TOGGLE, 0), 0);
        }
        return;
    }
    if ((nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_SELECTED))
        UpdateButtons();
}

void CChecklistView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (Selected())
        Edit(false);
}

void CChecklistView::OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    const auto* kd = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);
    if (kd->wVKey == VK_DELETE)
        Delete();
    else if (kd->wVKey == VK_RETURN)
        Edit(false);
}

void CChecklistView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT: {
        const size_t row = cd->nmcd.dwItemSpec;
        if (row >= m_entries.size())
            break;
        const DayEntry& e = m_entries[row];
        if (!e.scheduled)
            cd->clrText = kOff;
        else if (e.checked)
            cd->clrText = kDone;
        else if (m_date.ToSerial() < Date::Today().ToSerial())
            cd->clrText = kRed;   // ngày đã qua mà chưa xong
        else if (m_date == Date::Today() && e.item.dueMinute && *e.item.dueMinute < NowMinute())
            cd->clrText = kRed;   // quá giờ hạn hôm nay
        else
            cd->clrText = kText;
        break;
    }
    default:
        break;
    }
}

} // namespace checklist
