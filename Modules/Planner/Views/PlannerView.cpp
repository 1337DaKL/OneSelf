#include "pch.h"
#include "Modules/Planner/Views/PlannerView.h"
#include "Modules/Planner/Views/PlannerDialogs.h"
#include "Modules/Planner/PlannerRes.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace planner {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kRed = RGB(217, 48, 37);
const COLORREF kGray = RGB(128, 134, 139);
const COLORREF kLightGray = RGB(170, 175, 180);
const COLORREF kBlue = RGB(26, 115, 232);
const COLORREF kOrange = RGB(227, 116, 0);
const int kPad = 8;

std::wstring Percent(double v)
{
    wchar_t buf[16];
    swprintf_s(buf, L"%.0f%%", v);
    return buf;
}

int CompareText(const std::wstring& a, const std::wstring& b)
{
    const int r = ::CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(),
                                    static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), nullptr,
                                    nullptr, 0);
    return r - 2;   // CSTR_LESS_THAN=1, EQUAL=2, GREATER=3
}

enum ListCol { ColTitle, ColKind, ColStatus, ColStart, ColDue, ColPriority, ColTags, ColProgress, ColPath, ColCount };

} // namespace

BEGIN_MESSAGE_MAP(CPlannerView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_SETFOCUS()
    ON_WM_LBUTTONUP()
    ON_WM_SETCURSOR()
    ON_COMMAND_RANGE(ID_PL_PROGRESS_FIRST, ID_PL_PROGRESS_LAST, &CPlannerView::OnProgressCommand)
    ON_COMMAND(ID_PL_ADD_ROOT, &CPlannerView::OnAddRoot)
    ON_COMMAND(ID_PL_ADD_CHILD, &CPlannerView::OnAddChild)
    ON_COMMAND(ID_PL_ADD_SIBLING, &CPlannerView::OnAddSibling)
    ON_COMMAND(ID_PL_EDIT, &CPlannerView::OnEdit)
    ON_COMMAND(ID_PL_DELETE, &CPlannerView::OnDelete)
    ON_COMMAND(ID_PL_MOVE_UP, &CPlannerView::OnMoveUp)
    ON_COMMAND(ID_PL_MOVE_DOWN, &CPlannerView::OnMoveDown)
    ON_COMMAND(ID_PL_SHIFT, &CPlannerView::OnShift)
    ON_COMMAND(ID_PL_HISTORY, &CPlannerView::OnHistory)
    ON_COMMAND(ID_PL_EDIT_PLAN, &CPlannerView::OnEditPlan)
    ON_COMMAND(ID_PL_TOGGLE_DONE, &CPlannerView::OnToggleDone)
    ON_EN_CHANGE(IDC_PV_SEARCH, &CPlannerView::OnSearchChange)
    ON_BN_CLICKED(IDC_PV_HIDE_DONE, &CPlannerView::OnHideDoneClick)
    ON_COMMAND(ID_PL_EXPAND_ALL, &CPlannerView::OnExpandAll)
    ON_COMMAND(ID_PL_COLLAPSE_ALL, &CPlannerView::OnCollapseAll)
    ON_COMMAND_RANGE(ID_PL_STATUS_FIRST, ID_PL_STATUS_LAST, &CPlannerView::OnStatusCommand)
    ON_BN_CLICKED(IDC_PV_MODE_TREE, &CPlannerView::OnModeTree)
    ON_BN_CLICKED(IDC_PV_MODE_LIST, &CPlannerView::OnModeList)
    ON_BN_CLICKED(IDC_PV_MODE_TIMELINE, &CPlannerView::OnModeTimeline)
    ON_CBN_SELCHANGE(IDC_PV_TL_SCALE, &CPlannerView::OnScaleChange)
    ON_CBN_SELCHANGE(IDC_PV_F_MONTH, &CPlannerView::OnFilterChange)
    ON_CBN_SELCHANGE(IDC_PV_F_KIND, &CPlannerView::OnFilterChange)
    ON_CBN_SELCHANGE(IDC_PV_F_STATUS, &CPlannerView::OnFilterChange)
    ON_CBN_SELCHANGE(IDC_PV_F_TAG, &CPlannerView::OnFilterChange)
    ON_CONTROL(0x100, IDC_PV_DETAIL, &CPlannerView::OnDetailDblClk)
    ON_NOTIFY(TVN_SELCHANGED, IDC_PV_TREE, &CPlannerView::OnTreeSelChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_PV_TREE, &CPlannerView::OnTreeDblClk)
    ON_NOTIFY(NM_RCLICK, IDC_PV_TREE, &CPlannerView::OnTreeRClick)
    ON_NOTIFY(TVN_KEYDOWN, IDC_PV_TREE, &CPlannerView::OnTreeKeyDown)
    ON_NOTIFY(NM_CLICK, IDC_PV_TREE, &CPlannerView::OnTreeClick)
    ON_NOTIFY(NM_CLICK, IDC_PV_LIST, &CPlannerView::OnListClick)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_PV_LIST, &CPlannerView::OnListItemChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_PV_LIST, &CPlannerView::OnListDblClk)
    ON_NOTIFY(NM_RCLICK, IDC_PV_LIST, &CPlannerView::OnListRClick)
    ON_NOTIFY(LVN_COLUMNCLICK, IDC_PV_LIST, &CPlannerView::OnListColumnClick)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_PV_LIST, &CPlannerView::OnListCustomDraw)
    ON_NOTIFY(LVN_KEYDOWN, IDC_PV_LIST, &CPlannerView::OnListKeyDown)
END_MESSAGE_MAP()

CPlannerView::CPlannerView(PlannerService& service, int64_t planId) : m_svc(service), m_planId(planId)
{
}

CPlannerView::~CPlannerView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

bool CPlannerView::Guard(const wchar_t* action, const std::function<void()>& fn)
{
    return m_svc.Core().Ui().RunGuarded(action, fn);
}

// ===========================================================================
// Tạo giao diện
// ===========================================================================

BOOL CPlannerView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    LoadData();   // ném lỗi nếu kế hoạch không tồn tại -> lõi báo lỗi, không mở tab
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    CreateChildren();
    FillFilters();
    FillTree();
    SetMode(ModeTree);

    m_sub = m_svc.Core().Events().Subscribe("planner.*", [this](const one::Event& e) {
        if (!GetSafeHwnd())
            return;
        const int64_t planId = e.payload.value("planId", int64_t{ 0 });
        if (e.topic == "planner.plan.deleted" && planId == m_planId) {
            if (CFrameWnd* frame = GetParentFrame())
                frame->PostMessage(WM_CLOSE);
            return;
        }
        if (planId == m_planId || e.topic == "planner.catalog.changed")
            Reload();
    });

    Navigate(request);
    return TRUE;
}

CButton* CPlannerView::AddButton(UINT id, const wchar_t* text, DWORD extraStyle)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | extraStyle, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&UiFont());
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

void CPlannerView::CreateChildren()
{
    m_modeTree = AddButton(IDC_PV_MODE_TREE, L"Cây", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    m_modeList = AddButton(IDC_PV_MODE_LIST, L"Danh sách", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    m_modeTimeline = AddButton(IDC_PV_MODE_TIMELINE, L"Timeline", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_PL_ADD_SIBLING, L"+ Thêm chi tiết...", BS_PUSHBUTTON | WS_GROUP);
    AddButton(ID_PL_EDIT, L"Sửa...");
    AddButton(ID_PL_DELETE, L"Xóa");
    AddButton(ID_PL_SHIFT, L"Dời hạn...");
    AddButton(ID_PL_HISTORY, L"Lịch sử");
    AddButton(ID_PL_EDIT_PLAN, L"Sửa kế hoạch...");

    m_quick.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, CRect(0, 0, 10, 10), this,
                   IDC_PV_QUICK);
    m_quick.SetFont(&UiFont());
    m_quick.SetCueBanner(L"+ Thêm nhanh: gõ tên rồi Enter (cùng cấp) · Ctrl+Enter (mục con)", TRUE);
    m_search.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, CRect(0, 0, 10, 10), this,
                    IDC_PV_SEARCH);
    m_search.SetFont(&UiFont());
    m_search.SetCueBanner(L"🔍 Tìm kiếm (Ctrl+F)", TRUE);
    m_hideDone.Create(L"Ẩn mục đã xong", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(0, 0, 10, 10), this,
                      IDC_PV_HIDE_DONE);
    m_hideDone.SetFont(&UiFont());

    m_fLabel.Create(L"Lọc:", WS_CHILD | SS_LEFT | SS_CENTERIMAGE, CRect(), this);
    m_fLabel.SetFont(&UiFont());
    auto combo = [&](CComboBox& c, UINT id) {
        c.Create(WS_CHILD | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this, id);
        c.SetFont(&UiFont());
    };
    combo(m_fMonth, IDC_PV_F_MONTH);
    combo(m_fKind, IDC_PV_F_KIND);
    combo(m_fStatus, IDC_PV_F_STATUS);
    combo(m_fTag, IDC_PV_F_TAG);
    m_monthInfo.Create(L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, CRect(), this);
    m_monthInfo.SetFont(&UiFont());

    m_tree.Create(WS_CHILD | WS_TABSTOP | WS_BORDER | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS |
                      TVS_FULLROWSELECT | TVS_NOHSCROLL | TVS_INFOTIP,
                  CRect(), this, IDC_PV_TREE);
    m_tree.SetFont(&UiFont());
    m_tree.SetExtendedStyle(TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    m_tree.SetItemHeight(static_cast<SHORT>(m_tree.GetItemHeight() + 10));
    m_tree.rowPaint = [this](CDC& dc, const CRect& row, int64_t id, bool selected) {
        PaintTreeRow(dc, row, id, selected);
    };
    m_tree.textColor = [this](int64_t id) { return ItemColor(id); };
    m_tree.canHaveChildren = [this](int64_t id) {
        const PlanItem* it = m_data.Find(id);
        const ItemKind* k = it ? m_data.catalog.KindById(it->kindId) : nullptr;
        return !k || k->allowChildren;
    };
    m_tree.onDrop = [this](int64_t dragId, int64_t targetId, CPlanTreeCtrl::DropPos pos) {
        HandleDrop(dragId, targetId, pos);
    };

    m_list.Create(WS_CHILD | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, CRect(), this,
                  IDC_PV_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
    m_list.SetFont(&UiFont());
    const struct { const wchar_t* name; int width; int fmt; } cols[ColCount] = {
        { L"Tiêu đề", 240, LVCFMT_LEFT }, { L"Loại", 90, LVCFMT_LEFT }, { L"Trạng thái", 90, LVCFMT_LEFT },
        { L"Bắt đầu", 85, LVCFMT_LEFT }, { L"Hạn", 85, LVCFMT_LEFT }, { L"Ưu tiên", 80, LVCFMT_LEFT },
        { L"Nhãn", 140, LVCFMT_LEFT }, { L"%", 50, LVCFMT_RIGHT }, { L"Thuộc", 220, LVCFMT_LEFT },
    };
    for (int i = 0; i < ColCount; ++i)
        m_list.InsertColumn(i, cols[i].name, cols[i].fmt, cols[i].width);

    m_detail.Create(this, IDC_PV_DETAIL);

    m_timeline.Create(this, IDC_PV_TIMELINE);
    m_timeline.onSelect = [this](int64_t id) {
        SelectId(id);
        UpdateButtons();
        UpdateDetail();
    };
    m_timeline.onActivate = [this](int64_t id) {
        SelectId(id);
        SendMessage(WM_COMMAND, ID_PL_EDIT);
    };
    m_tlScale.Create(WS_CHILD | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 200), this, IDC_PV_TL_SCALE);
    m_tlScale.SetFont(&UiFont());
    m_tlScale.AddString(L"Theo tháng");
    m_tlScale.AddString(L"Theo quý");
    m_tlScale.SetCurSel(0);
}

void CPlannerView::SetMode(Mode mode)
{
    const bool listMode = mode == ModeList;
    const bool tl = mode == ModeTimeline;
    m_listMode = listMode;
    m_timelineMode = tl;
    m_modeTree->SetCheck(mode == ModeTree ? BST_CHECKED : BST_UNCHECKED);
    m_modeList->SetCheck(listMode ? BST_CHECKED : BST_UNCHECKED);
    m_modeTimeline->SetCheck(tl ? BST_CHECKED : BST_UNCHECKED);
    const int showList = listMode ? SW_SHOW : SW_HIDE;
    m_list.ShowWindow(showList);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_fLabel, &m_fMonth, &m_fKind, &m_fStatus, &m_fTag, &m_monthInfo })
        w->ShowWindow(showList);
    m_tree.ShowWindow(mode == ModeTree ? SW_SHOW : SW_HIDE);
    m_detail.ShowWindow(listMode ? SW_HIDE : SW_SHOW);
    m_timeline.ShowWindow(tl ? SW_SHOW : SW_HIDE);
    m_tlScale.ShowWindow(tl ? SW_SHOW : SW_HIDE);
    m_search.ShowWindow(tl ? SW_HIDE : SW_SHOW);
    m_hideDone.ShowWindow(tl ? SW_HIDE : SW_SHOW);
    if (listMode)
        FillList();
    if (tl)
        FillTimeline();
    Layout();
    UpdateButtons();
    if (listMode)
        m_list.SetFocus();
    else if (tl)
        m_timeline.SetFocus();
    else
        m_tree.SetFocus();
}

void CPlannerView::FillTimeline()
{
    std::map<int64_t, int> depth;
    std::vector<CTimelineCtrl::Row> rows;
    for (const auto& it : m_data.items) {
        const int d = it.parentId && depth.count(*it.parentId) ? depth[*it.parentId] + 1 : 0;
        depth[it.id] = d;
        // Ẩn con của mục đang thu gọn trong cây.
        bool hidden = false;
        for (std::optional<int64_t> p = it.parentId; p;) {
            if (m_collapsed.count(*p)) {
                hidden = true;
                break;
            }
            const PlanItem* pi = m_data.Find(*p);
            p = pi ? pi->parentId : std::nullopt;
        }
        if (hidden)
            continue;
        CTimelineCtrl::Row r;
        r.id = it.id;
        r.depth = d;
        r.title = it.title;
        r.start = it.start.date;
        r.due = it.due.date;
        const ItemKind* kind = m_data.catalog.KindById(it.kindId);
        r.point = kind && kind->isPoint;
        const Status* st = m_data.catalog.StatusById(it.statusId);
        r.color = st ? one::RgbIntToColorRef(st->color) : RGB(26, 115, 232);
        r.textColor = ItemColor(it.id);
        auto s = m_data.stats.find(it.id);
        r.progress = s != m_data.stats.end() ? s->second.progress : 0.0;
        rows.push_back(std::move(r));
    }
    m_timeline.SetRows(std::move(rows), m_data.plan.start.date, m_data.plan.end.date);
    m_timeline.Select(m_selected);
}

void CPlannerView::Layout()
{
    if (!m_tree.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&UiFont());
    TEXTMETRICW tm{};
    dc.GetTextMetrics(&tm);
    const int lineH = tm.tmHeight;
    const int btnH = lineH + 10;
    dc.SelectObject(&UiTitleFont());
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&UiFont());
    // Khớp với OnPaint: lề 10 + tiêu đề + 2 + dòng thông tin + 6 + dòng tiến độ + khoảng trống.
    m_headerH = 10 + titleH + 2 + lineH + 6 + lineH + 16;
    m_toolbarH = btnH + kPad;
    m_filterH = (m_listMode || m_timelineMode) ? btnH + kPad : 0;

    // ---- thanh nút
    int x = kPad;
    const int y = m_headerH;
    for (auto& b : m_buttons) {
        CString text;
        b->GetWindowTextW(text);
        const int w = dc.GetTextExtent(text).cx + 22;
        const UINT id = static_cast<UINT>(b->GetDlgCtrlID());
        if (id == ID_PL_ADD_SIBLING || id == ID_PL_HISTORY)
            x += 10;   // khoảng cách giữa các nhóm nút
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }

    // ---- dòng thêm nhanh + tìm kiếm
    m_quickH = btnH + kPad;
    {
        const int qy = y + m_toolbarH;
        const bool showSearch = !m_timelineMode;
        const int hideW = dc.GetTextExtent(L"Ẩn mục đã xong").cx + 30;
        const int searchW = 220;
        int right = rc.right - kPad;
        if (showSearch) {
            right -= hideW;
            m_hideDone.MoveWindow(right, qy, hideW, btnH);
            right -= 6 + searchW;
            m_search.MoveWindow(right, qy, searchW, btnH);
            right -= 10;
        }
        m_quick.MoveWindow(kPad, qy, (std::max)(120, right - kPad), btnH);
    }

    // ---- thanh lọc (chế độ danh sách)
    int bodyTop = y + m_toolbarH + m_quickH;
    if (m_listMode) {
        const int fy = bodyTop;
        x = kPad;
        m_fLabel.MoveWindow(x, fy, 36, btnH);
        x += 40;
        const int widths[] = { 120, 120, 140, 140 };
        CComboBox* combos[] = { &m_fMonth, &m_fKind, &m_fStatus, &m_fTag };
        for (int i = 0; i < 4; ++i) {
            combos[i]->MoveWindow(x, fy, widths[i], 300);
            x += widths[i] + 6;
        }
        m_monthInfo.MoveWindow(x + 6, fy, (std::max)(10, static_cast<int>(rc.right) - x - 6 - kPad), btnH);
        bodyTop += m_filterH;
    } else if (m_timelineMode) {
        m_tlScale.MoveWindow(kPad, bodyTop, 140, 200);
        bodyTop += m_filterH;
    }

    const CRect body(kPad, bodyTop, rc.right - kPad, rc.bottom - kPad);
    if (m_listMode) {
        m_list.MoveWindow(body);
    } else if (m_timelineMode) {
        const int tlH = body.Height() * 68 / 100;
        m_timeline.MoveWindow(body.left, body.top, body.Width(), tlH);
        m_detail.MoveWindow(body.left, body.top + tlH + kPad, body.Width(), body.Height() - tlH - kPad);
    } else {
        const int detailW = (std::max)(260, (std::min)(400, body.Width() * 32 / 100));
        const int treeW = body.Width() - detailW - kPad;
        m_tree.MoveWindow(body.left, body.top, treeW, body.Height());
        m_detail.MoveWindow(body.left + treeW + kPad, body.top, detailW, body.Height());
    }
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CPlannerView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

BOOL CPlannerView::OnEraseBkgnd(CDC*)
{
    return TRUE;
}

HBRUSH CPlannerView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    // Nhãn tĩnh (Lọc:, thống kê tháng) dùng nền trắng như phần còn lại của view.
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(nCtlColor == CTLCOLOR_STATIC && pWnd == &m_monthInfo ? kMuted : kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

void CPlannerView::OnLButtonUp(UINT nFlags, CPoint point)
{
    CWnd::OnLButtonUp(nFlags, point);
    if (!m_warnRect.IsRectEmpty() && m_warnRect.PtInRect(point)) {
        m_filterStatus = -2;   // quá hạn
        m_filterMonth = 0;
        m_filterKind = 0;
        m_filterTag = 0;
        m_searchText.clear();
        m_search.SetWindowTextW(L"");
        FillFilters();
        SetMode(ModeList);
    }
}

BOOL CPlannerView::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (pWnd == this && !m_warnRect.IsRectEmpty()) {
        CPoint pt;
        ::GetCursorPos(&pt);
        ScreenToClient(&pt);
        if (m_warnRect.PtInRect(pt)) {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}

void CPlannerView::OnProgressCommand(UINT id)
{
    const PlanItem* sel = Selected();
    if (!sel || ReadOnly())
        return;
    PlanItem item = *sel;
    item.progressManual = static_cast<int>((id - ID_PL_PROGRESS_FIRST) * 25);
    Guard(L"đặt tiến độ", [&] { m_svc.UpdateItem(item); });
}

void CPlannerView::OnSetFocus(CWnd* pOldWnd)
{
    CWnd::OnSetFocus(pOldWnd);
    if (m_listMode && m_list.GetSafeHwnd())
        m_list.SetFocus();
    else if (m_tree.GetSafeHwnd())
        m_tree.SetFocus();
}

// Phần đầu: tên kế hoạch, thời gian, thanh % hoàn thành, số mục quá hạn.
void CPlannerView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    if (!m_loaded)
        return;
    dc.SetBkMode(TRANSPARENT);

    const Plan& p = m_data.plan;
    int y = 10;
    CFont* old = dc.SelectObject(&UiTitleFont());
    dc.SetTextColor(kText);
    std::wstring title = p.title;
    dc.TextOutW(kPad + 4, y, title.c_str(), static_cast<int>(title.size()));
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    y += titleH + 2;

    dc.SelectObject(&UiFont());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    std::wstring info = L"Phiên bản " + std::to_wstring(p.version);
    const std::wstring range = FormatRange(p.start, p.end);
    if (!range.empty())
        info += L"  ·  " + range;
    info += L"  ·  " + std::to_wstring(m_data.items.size()) + L" mục";
    dc.SetTextColor(kMuted);
    dc.TextOutW(kPad + 4, y, info.c_str(), static_cast<int>(info.size()));
    y += lineH + 6;

    // thanh tiến độ
    const int barW = 260, barH = 8;
    const int bx = kPad + 4, by = y + (lineH - barH) / 2;
    dc.FillSolidRect(bx, by, barW, barH, RGB(232, 234, 237));
    dc.FillSolidRect(bx, by, static_cast<int>(barW * (std::min)(100.0, m_data.progress) / 100.0), barH,
                     ReadOnly() ? kGray : kBlue);
    std::wstring pct = Percent(m_data.progress) + L" hoàn thành";
    dc.SetTextColor(kText);
    dc.TextOutW(bx + barW + 10, y, pct.c_str(), static_cast<int>(pct.size()));
    int x = bx + barW + 10 + dc.GetTextExtent(pct.c_str()).cx + 24;

    {
        int cnt[5] = {};
        for (const auto& it : m_data.items)
            ++cnt[static_cast<int>(m_data.catalog.CategoryOf(it.statusId))];
        std::wstring c = std::to_wstring(cnt[0]) + L" chưa làm  ·  " + std::to_wstring(cnt[1]) + L" đang làm  ·  " +
                         std::to_wstring(cnt[2]) + L" xong";
        if (cnt[3])
            c += L"  ·  " + std::to_wstring(cnt[3]) + L" hoãn";
        dc.SetTextColor(kMuted);
        dc.TextOutW(x, y, c.c_str(), static_cast<int>(c.size()));
        x += dc.GetTextExtent(c.c_str()).cx + 24;
    }

    m_warnRect.SetRectEmpty();
    // Huy hiệu: nền nhạt + viền + chữ đậm, cao hơn dòng chữ một chút.
    auto badge = [&](const std::wstring& text, COLORREF fill, COLORREF border, COLORREF fg) {
        dc.SelectObject(&UiBoldFont());
        const CSize sz = dc.GetTextExtent(text.c_str(), static_cast<int>(text.size()));
        CRect r(x, y - 3, x + sz.cx + 24, y + sz.cy + 3);
        CBrush br(fill);
        CPen pen(PS_SOLID, 1, border);
        CBrush* ob = dc.SelectObject(&br);
        CPen* op = dc.SelectObject(&pen);
        dc.RoundRect(r, CPoint(r.Height(), r.Height()));
        dc.SelectObject(ob);
        dc.SelectObject(op);
        dc.SetTextColor(fg);
        dc.TextOutW(r.left + 12, y, text.c_str(), static_cast<int>(text.size()));
        x = r.right + 12;
        return r;
    };
    if (m_data.overdueCount > 0)
        m_warnRect = badge(L"⚠  " + std::to_wstring(m_data.overdueCount) + L" mục quá hạn — bấm để xem",
                           RGB(252, 232, 230), RGB(217, 48, 37), RGB(165, 14, 14));
    if (ReadOnly()) {
        std::wstring ro = L"🔒  Đã lưu trữ — chỉ xem";
        if (!p.archivedAt.empty())
            ro += L" (" + p.archivedAt.substr(8, 2) + L"/" + p.archivedAt.substr(5, 2) + L"/" + p.archivedAt.substr(0, 4) + L")";
        badge(ro, RGB(254, 243, 224), RGB(227, 116, 0), RGB(150, 70, 0));
    }
    dc.SelectObject(old);

    // đường kẻ dưới phần đầu
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
}

// ===========================================================================
// Dữ liệu
// ===========================================================================

void CPlannerView::LoadData()
{
    m_data = m_svc.LoadPlan(m_planId);
    m_loaded = true;
    m_tree.readOnly = ReadOnly();
}

void CPlannerView::Reload()
{
    if (m_filling)
        return;
    // Kế hoạch có thể vừa bị xóa hoặc tạo lại (nhập JSON chế độ Thay thế; SQLite có thể dùng lại id cũ).
    // Tab được định danh bằng uid -> tìm lại theo uid; không còn thì đóng tab thay vì báo lỗi.
    bool exists = true;
    try {
        auto byId = m_svc.GetPlan(m_planId);
        if (!byId || byId->uid != m_data.plan.uid) {
            auto byUid = m_svc.FindPlanByUid(m_data.plan.uid);
            exists = byUid.has_value();
            if (byUid)
                m_planId = byUid->id;
        }
    } catch (...) {
    }
    if (!exists) {
        if (CFrameWnd* frame = GetParentFrame())
            frame->PostMessage(WM_CLOSE);
        return;
    }
    const bool ok = Guard(L"tải lại kế hoạch", [&] { LoadData(); });
    if (!ok)
        return;
    FillFilters();
    FillTree();
    if (m_listMode)
        FillList();
    if (m_timelineMode)
        FillTimeline();
    UpdateFrameTitle();
    UpdateButtons();
    Invalidate(FALSE);
}

one::ITableSource* CPlannerView::GetExportTable()
{
    if (!m_loaded)
        return nullptr;
    // Ở chế độ cây/timeline vẫn xuất bảng danh sách (theo bộ lọc hiện tại).
    m_exportTable.Set(&m_list, m_data.plan.title);
    m_exportTable.prepare = [this] {
        if (!m_listMode)
            FillList();
    };
    return &m_exportTable;
}

std::wstring CPlannerView::GetTitle() const
{
    if (!m_loaded)
        return L"Kế hoạch";
    return m_data.plan.title + (m_data.plan.archived ? L" (lưu trữ v" + std::to_wstring(m_data.plan.version) + L")" : L"");
}

void CPlannerView::UpdateFrameTitle()
{
    if (CFrameWnd* frame = GetParentFrame()) {
        const std::wstring t = GetTitle();
        CString current;
        frame->GetWindowTextW(current);
        if (current != t.c_str()) {
            frame->SetTitle(t.c_str());
            frame->SetWindowTextW(t.c_str());
        }
    }
}

void CPlannerView::Navigate(const one::ViewRequest& request)
{
    if (!request.args.is_object())
        return;
    const std::wstring uid = one::JsonGetWString(request.args, "select");
    if (uid.empty())
        return;
    for (const auto& it : m_data.items) {
        if (it.uid == uid) {
            SelectId(it.id);
            return;
        }
    }
}

COLORREF CPlannerView::ItemColor(int64_t id) const
{
    auto s = m_data.stats.find(id);
    const PlanItem* it = m_data.Find(id);
    if (!it)
        return CLR_NONE;
    if (s != m_data.stats.end() && s->second.overdue)
        return kRed;
    switch (m_data.catalog.CategoryOf(it->statusId)) {
    case StatusCategory::Done:      return kGray;
    case StatusCategory::Cancelled: return kLightGray;
    case StatusCategory::Deferred:  return kOrange;
    default:                        return CLR_NONE;
    }
}

std::wstring CPlannerView::TreeText(const PlanItem& it) const
{
    // Chỉ tiêu đề: trạng thái, hạn, tiến độ được vẽ thành cột bên phải (PaintTreeRow).
    const ItemKind* kind = m_data.catalog.KindById(it.kindId);
    return (kind && kind->isPoint ? L"◆ " : L"") + it.title;
}

std::wstring CPlannerView::PathOf(const PlanItem& it) const
{
    std::wstring path;
    std::optional<int64_t> cur = it.parentId;
    int guard = 0;
    while (cur && guard++ < 50) {
        const PlanItem* p = m_data.Find(*cur);
        if (!p)
            break;
        path = path.empty() ? p->title : p->title + L" › " + path;
        cur = p->parentId;
    }
    return path;
}

void CPlannerView::FillTree()
{
    m_filling = true;
    // Nhớ mục đã thu gọn để giữ nguyên trạng thái sau khi nạp lại.
    if (m_tree.GetCount() > 0 && !m_treeWasSearching) {
        std::function<void(HTREEITEM)> walk = [&](HTREEITEM h) {
            for (; h; h = m_tree.GetNextSiblingItem(h)) {
                if (m_tree.ItemHasChildren(h)) {
                    const int64_t id = static_cast<int64_t>(m_tree.GetItemData(h));
                    if (m_tree.GetItemState(h, TVIS_EXPANDED) & TVIS_EXPANDED)
                        m_collapsed.erase(id);
                    else
                        m_collapsed.insert(id);
                }
                walk(m_tree.GetChildItem(h));
            }
        };
        walk(m_tree.GetRootItem());
    }
    const bool searching = !m_searchText.empty();
    m_treeWasSearching = searching;
    const bool filtered = searching || m_hideDoneOn;
    const std::set<int64_t> visible = filtered ? VisibleTreeIds() : std::set<int64_t>{};

    m_tree.SetRedraw(FALSE);
    m_tree.DeleteAllItems();
    std::map<int64_t, HTREEITEM> handles;
    for (const auto& it : m_data.items) {
        if (filtered && !visible.count(it.id))
            continue;
        HTREEITEM parent = TVI_ROOT;
        if (it.parentId) {
            auto f = handles.find(*it.parentId);
            if (f != handles.end())
                parent = f->second;
        }
        HTREEITEM h = m_tree.InsertItem(TreeText(it).c_str(), parent, TVI_LAST);
        m_tree.SetItemData(h, static_cast<DWORD_PTR>(it.id));
        if (parent == TVI_ROOT)
            m_tree.SetItemState(h, TVIS_BOLD, TVIS_BOLD);   // giai đoạn/nhóm cấp gốc in đậm
        handles[it.id] = h;
    }
    for (const auto& kv : handles)
        if (searching || !m_collapsed.count(kv.first))
            m_tree.Expand(kv.second, TVE_EXPAND);

    auto sel = handles.find(m_selected);
    if (sel != handles.end()) {
        m_tree.SelectItem(sel->second);
        m_tree.EnsureVisible(sel->second);
    } else {
        m_selected = 0;
    }
    m_tree.SetRedraw(TRUE);
    m_tree.Invalidate();
    m_filling = false;
    UpdateDetail();
}

void CPlannerView::FillFilters()
{
    m_filling = true;
    // Tháng: từ ngày sớm nhất tới muộn nhất (của kế hoạch hoặc của các mục).
    std::optional<Date> lo = m_data.plan.start.date, hi = m_data.plan.end.date;
    for (const auto& it : m_data.items) {
        for (const auto& d : { it.start.date, it.due.date }) {
            if (!d)
                continue;
            if (!lo || *d < *lo) lo = *d;
            if (!hi || *hi < *d) hi = *d;
        }
    }
    m_fMonth.ResetContent();
    m_monthValues.clear();
    m_fMonth.AddString(L"Mọi tháng");
    m_monthValues.push_back(0);
    if (lo && hi) {
        Date d = lo->FirstOfMonth();
        for (int guard = 0; !(hi->FirstOfMonth() < d) && guard < 240; ++guard, d = d.AddMonths(1)) {
            wchar_t buf[16];
            swprintf_s(buf, L"Tháng %02d/%04d", d.m, d.y);
            m_fMonth.AddString(buf);
            m_monthValues.push_back(d.y * 100 + d.m);
        }
    }
    int sel = 0;
    for (size_t i = 0; i < m_monthValues.size(); ++i)
        if (m_monthValues[i] == m_filterMonth)
            sel = static_cast<int>(i);
    m_fMonth.SetCurSel(sel);
    m_filterMonth = m_monthValues[static_cast<size_t>(sel)];

    auto fill = [](CComboBox& c, const wchar_t* all, const auto& items, int64_t& current,
                   std::vector<std::pair<std::wstring, int64_t>> extra = {}) {
        c.ResetContent();
        int idx = c.AddString(all);
        c.SetItemData(idx, 0);
        for (auto& e : extra) {
            idx = c.AddString(e.first.c_str());
            c.SetItemData(idx, static_cast<DWORD_PTR>(e.second));
        }
        for (const auto& x : items) {
            idx = c.AddString(x.name.c_str());
            c.SetItemData(idx, static_cast<DWORD_PTR>(x.id));
        }
        int s = 0;
        for (int i = 0; i < c.GetCount(); ++i)
            if (static_cast<int64_t>(c.GetItemData(i)) == current)
                s = i;
        c.SetCurSel(s);
        current = static_cast<int64_t>(c.GetItemData(s));
    };
    fill(m_fKind, L"Mọi loại", m_data.catalog.kinds, m_filterKind);
    fill(m_fStatus, L"Mọi trạng thái", m_data.catalog.statuses, m_filterStatus,
         { { L"Chưa xong", -1 }, { L"Quá hạn", -2 }, { L"Sắp đến hạn (14 ngày)", -3 } });
    fill(m_fTag, L"Mọi nhãn", m_data.catalog.tags, m_filterTag);
    m_filling = false;
}

bool CPlannerView::PassSearch(const PlanItem& it) const
{
    if (m_hideDoneOn) {
        const StatusCategory cat = m_data.catalog.CategoryOf(it.statusId);
        if (cat == StatusCategory::Done || cat == StatusCategory::Cancelled)
            return false;
    }
    if (m_searchText.empty())
        return true;
    auto contains = [&](const std::wstring& hay) {
        if (hay.empty())
            return false;
        return ::FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
                                 hay.c_str(), static_cast<int>(hay.size()), m_searchText.c_str(),
                                 static_cast<int>(m_searchText.size()), nullptr, nullptr, nullptr, 0) >= 0;
    };
    if (contains(it.title) || contains(it.description) || contains(it.criteria))
        return true;
    for (int64_t t : it.tagIds)
        if (const Tag* tag = m_data.catalog.TagById(t))
            if (contains(tag->name))
                return true;
    return false;
}

std::set<int64_t> CPlannerView::VisibleTreeIds() const
{
    std::set<int64_t> out;
    for (const auto& it : m_data.items) {
        if (!PassSearch(it))
            continue;
        out.insert(it.id);
        int guard = 0;
        for (std::optional<int64_t> p = it.parentId; p && guard++ < 50;) {
            out.insert(*p);
            const PlanItem* pi = m_data.Find(*p);
            p = pi ? pi->parentId : std::nullopt;
        }
    }
    return out;
}

bool CPlannerView::PassFilter(const PlanItem& it) const
{
    if (!PassSearch(it))
        return false;
    if (m_filterKind && it.kindId != m_filterKind)
        return false;
    const StatusCategory cat = m_data.catalog.CategoryOf(it.statusId);
    if (m_filterStatus == -1 && (cat == StatusCategory::Done || cat == StatusCategory::Cancelled))
        return false;
    if (m_filterStatus == -2) {
        auto s = m_data.stats.find(it.id);
        if (s == m_data.stats.end() || !s->second.overdue)
            return false;
    }
    if (m_filterStatus == -3) {
        if (!it.due.date || cat == StatusCategory::Done || cat == StatusCategory::Cancelled)
            return false;
        const int64_t d = it.due.date->ToSerial() - Date::Today().ToSerial();
        if (d < 0 || d > 14)
            return false;
    }
    if (m_filterStatus > 0 && it.statusId != m_filterStatus)
        return false;
    if (m_filterTag && std::find(it.tagIds.begin(), it.tagIds.end(), m_filterTag) == it.tagIds.end())
        return false;
    if (m_filterMonth) {
        const Date first(m_filterMonth / 100, m_filterMonth % 100, 1);
        const Date last = first.LastOfMonth();
        std::optional<Date> s = it.start.date ? it.start.date : it.due.date;
        std::optional<Date> e = it.due.date ? it.due.date : it.start.date;
        if (!s || !e)
            return false;
        if (last < *s || *e < first)
            return false;
    }
    return true;
}

void CPlannerView::FillList()
{
    m_filling = true;
    std::vector<const PlanItem*> rows;
    for (const auto& it : m_data.items)
        if (PassFilter(it))
            rows.push_back(&it);

    const Catalog& cat = m_data.catalog;
    auto tagText = [&](const PlanItem& it) {
        std::wstring s;
        for (int64_t t : it.tagIds)
            if (const Tag* tag = cat.TagById(t))
                s += (s.empty() ? L"" : L", ") + tag->name;
        return s;
    };
    auto progressOf = [&](const PlanItem& it) {
        auto s = m_data.stats.find(it.id);
        return s != m_data.stats.end() ? s->second.progress : 0.0;
    };

    if (m_sortCol >= 0) {
        auto dateKey = [](const DateValue& v) { return v.date ? v.date->ToSerial() : INT64_MAX; };
        std::stable_sort(rows.begin(), rows.end(), [&](const PlanItem* a, const PlanItem* b) {
            int r = 0;
            switch (m_sortCol) {
            case ColTitle:    r = CompareText(a->title, b->title); break;
            case ColKind:     r = CompareText(cat.KindById(a->kindId) ? cat.KindById(a->kindId)->name : L"",
                                              cat.KindById(b->kindId) ? cat.KindById(b->kindId)->name : L""); break;
            case ColStatus:   r = static_cast<int>(cat.CategoryOf(a->statusId)) - static_cast<int>(cat.CategoryOf(b->statusId)); break;
            case ColStart:    r = dateKey(a->start) < dateKey(b->start) ? -1 : (dateKey(a->start) > dateKey(b->start) ? 1 : 0); break;
            case ColDue:      r = dateKey(a->due) < dateKey(b->due) ? -1 : (dateKey(a->due) > dateKey(b->due) ? 1 : 0); break;
            case ColPriority: {
                const int la = a->priorityId && cat.PriorityById(*a->priorityId) ? cat.PriorityById(*a->priorityId)->level : -1;
                const int lb = b->priorityId && cat.PriorityById(*b->priorityId) ? cat.PriorityById(*b->priorityId)->level : -1;
                r = lb - la;   // ưu tiên cao trước
                break;
            }
            case ColTags:     r = CompareText(tagText(*a), tagText(*b)); break;
            case ColProgress: r = progressOf(*a) < progressOf(*b) ? -1 : (progressOf(*a) > progressOf(*b) ? 1 : 0); break;
            case ColPath:     r = CompareText(PathOf(*a), PathOf(*b)); break;
            default: break;
            }
            return m_sortAsc ? r < 0 : r > 0;
        });
    }

    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    int selectRow = -1;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const PlanItem& it = *rows[static_cast<size_t>(i)];
        const ItemKind* kind = cat.KindById(it.kindId);
        const Status* st = cat.StatusById(it.statusId);
        m_list.InsertItem(i, ((kind && kind->isPoint ? L"◆ " : L"") + it.title).c_str());
        m_list.SetItemData(i, static_cast<DWORD_PTR>(it.id));
        m_list.SetItemText(i, ColKind, kind ? kind->name.c_str() : L"");
        m_list.SetItemText(i, ColStatus, st ? st->name.c_str() : L"");
        m_list.SetItemText(i, ColStart, FormatDate(it.start).c_str());
        m_list.SetItemText(i, ColDue, FormatDate(it.due).c_str());
        const Priority* pr = it.priorityId ? cat.PriorityById(*it.priorityId) : nullptr;
        m_list.SetItemText(i, ColPriority, pr ? pr->name.c_str() : L"");
        m_list.SetItemText(i, ColTags, tagText(it).c_str());
        m_list.SetItemText(i, ColProgress, Percent(progressOf(it)).c_str());
        m_list.SetItemText(i, ColPath, PathOf(it).c_str());
        if (it.id == m_selected)
            selectRow = i;
    }
    if (selectRow >= 0) {
        m_list.SetItemState(selectRow, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(selectRow, FALSE);
    }
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();

    // Thống kê tháng đang lọc.
    std::wstring info = std::to_wstring(rows.size()) + L" mục";
    if (m_filterMonth) {
        const MonthStats ms = PlannerService::StatsForMonth(m_data, m_filterMonth / 100, m_filterMonth % 100);
        wchar_t buf[160];
        swprintf_s(buf, L"  ·  Tháng %02d/%04d: %d/%d mục đến hạn đã xong (%s)", m_filterMonth % 100,
                   m_filterMonth / 100, ms.done, ms.total,
                   ms.total ? Percent(100.0 * ms.done / ms.total).c_str() : L"—");
        info += buf;
    }
    m_monthInfo.SetWindowTextW(info.c_str());
    m_filling = false;
}

const PlanItem* CPlannerView::Selected() const
{
    return m_selected ? m_data.Find(m_selected) : nullptr;
}

void CPlannerView::SelectId(int64_t id)
{
    m_selected = id;
    if (m_timelineMode)
        m_timeline.Select(id);
    if (m_listMode) {
        for (int i = 0; i < m_list.GetItemCount(); ++i) {
            if (static_cast<int64_t>(m_list.GetItemData(i)) == id) {
                m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                m_list.EnsureVisible(i, FALSE);
                break;
            }
        }
    }
    // Luôn đồng bộ cây để khi chuyển chế độ vẫn đúng mục.
    if (HTREEITEM h = TreeHandle(id)) {
        m_filling = true;
        m_tree.SelectItem(h);
        m_tree.EnsureVisible(h);
        m_filling = false;
    }
    UpdateDetail();
    UpdateButtons();
}

HTREEITEM CPlannerView::TreeHandle(int64_t id) const
{
    std::function<HTREEITEM(HTREEITEM)> find = [&](HTREEITEM h) -> HTREEITEM {
        for (; h; h = m_tree.GetNextSiblingItem(h)) {
            if (static_cast<int64_t>(m_tree.GetItemData(h)) == id)
                return h;
            if (HTREEITEM r = find(m_tree.GetChildItem(h)))
                return r;
        }
        return nullptr;
    };
    return find(m_tree.GetRootItem());
}

void CPlannerView::UpdateDetail()
{
    const PlanItem* it = Selected();
    if (!it) {
        m_detail.SetContent(L"", L"", {}, m_data.items.empty()
                                             ? L"Kế hoạch chưa có mục nào.\nGõ tên vào ô \"Thêm nhanh\" phía trên rồi nhấn Enter để thêm giai đoạn, mục tiêu, mốc..."
                                             : L"Chọn một mục để xem chi tiết.");
        return;
    }
    const Catalog& cat = m_data.catalog;
    const ItemKind* kind = cat.KindById(it->kindId);
    const Status* st = cat.StatusById(it->statusId);
    const ItemStats stats = m_data.stats.count(it->id) ? m_data.stats.at(it->id) : ItemStats{};
    using Row = CItemDetailPanel::Row;
    std::vector<Row> rows;

    std::wstring subtitle = kind ? kind->name : L"";
    const std::wstring path = PathOf(*it);
    if (!path.empty())
        subtitle += L"  ·  thuộc " + path;

    Row status{ L"Trạng thái", st ? st->name : L"" };
    status.chip = true;
    status.color = st ? one::RgbIntToColorRef(st->color) : CLR_NONE;
    rows.push_back(status);
    if (it->priorityId) {
        const Priority* pr = cat.PriorityById(*it->priorityId);
        Row r{ L"Ưu tiên", pr ? pr->name : L"" };
        r.chip = true;
        r.color = pr ? one::RgbIntToColorRef(pr->color) : CLR_NONE;
        rows.push_back(r);
    }
    if (it->start.date)
        rows.push_back({ L"Bắt đầu", FormatDate(it->start) });
    if (it->due.date) {
        Row r{ L"Hạn", FormatDate(it->due) };
        if (stats.overdue) {
            const int64_t days = Date::Today().ToSerial() - it->due.date->ToSerial();
            r.value += L"  (quá hạn " + std::to_wstring(days) + L" ngày)";
            r.color = kRed;
        } else if (m_data.catalog.CategoryOf(it->statusId) != StatusCategory::Done) {
            const int64_t days = it->due.date->ToSerial() - Date::Today().ToSerial();
            r.value += days == 0 ? L"  (hôm nay)" : L"  (còn " + std::to_wstring(days) + L" ngày)";
        }
        rows.push_back(r);
    }
    {
        Row r{ L"Tiến độ", Percent(stats.progress) };
        r.progress = stats.progress;
        const int children = PlannerService::CountDescendants(m_data, it->id);
        if (!stats.counted)
            r.value += L"  (không tính vào % của mục cha)";
        else if (stats.hasProgress)
            r.value += L"  (tổng hợp từ " + std::to_wstring(children) + L" mục con)";
        else if (it->progressManual)
            r.value += L"  (tự nhập)";
        rows.push_back(r);
    }
    if (it->weight != 1.0) {
        wchar_t buf[32];
        swprintf_s(buf, L"%g", it->weight);
        rows.push_back({ L"Trọng số", buf });
    }
    if (!it->tagIds.empty()) {
        std::wstring s;
        for (int64_t t : it->tagIds)
            if (const Tag* tag = cat.TagById(t))
                s += (s.empty() ? L"" : L", ") + tag->name;
        rows.push_back({ L"Nhãn", s });
    }
    if (!it->criteria.empty())
        rows.push_back({ L"Tiêu chí", it->criteria });
    if (!it->links.empty()) {
        std::wstring s;
        for (const auto& l : it->links) {
            std::wstring text = l.ref;
            try {
                if (auto info = m_svc.Core().Entities().Describe(l.ref))
                    text = info->title + (info->statusText.empty() ? L"" : L" [" + info->statusText + L"]");
                else
                    text += L" (không khả dụng)";
            } catch (...) {
                text += L" (lỗi)";
            }
            s += (s.empty() ? L"" : L"\n") + text;
        }
        rows.push_back({ L"Liên kết", s });
    }
    if (!it->description.empty())
        rows.push_back({ L"Mô tả", it->description });
    if (!it->completedAt.empty())
        rows.push_back({ L"Hoàn thành", it->completedAt.substr(8, 2) + L"/" + it->completedAt.substr(5, 2) + L"/" +
                                            it->completedAt.substr(0, 4) });
    m_detail.SetContent(it->title, subtitle, std::move(rows));
}

void CPlannerView::UpdateButtons()
{
    const PlanItem* it = Selected();
    const bool ro = ReadOnly();
    const ItemKind* kind = it ? m_data.catalog.KindById(it->kindId) : nullptr;
    auto enable = [&](UINT id, bool on) {
        if (CWnd* w = GetDlgItem(id))
            w->EnableWindow(on);
    };
    (void)kind;
    enable(ID_PL_ADD_SIBLING, !ro);
    enable(ID_PL_EDIT, !ro && it);
    enable(ID_PL_DELETE, !ro && it);
    m_quick.EnableWindow(!ro);
    enable(ID_PL_SHIFT, !ro && it);
    enable(ID_PL_EDIT_PLAN, !ro);
}

// ===========================================================================
// Thông báo từ cây / danh sách
// ===========================================================================

void CPlannerView::OnTreeSelChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    if (m_filling)
        return;
    auto* nm = reinterpret_cast<NMTREEVIEW*>(pNMHDR);
    m_selected = nm->itemNew.hItem ? static_cast<int64_t>(m_tree.GetItemData(nm->itemNew.hItem)) : 0;
    UpdateDetail();
    UpdateButtons();
}

void CPlannerView::OnTreeDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    CPoint pt;
    ::GetCursorPos(&pt);
    m_tree.ScreenToClient(&pt);
    UINT flags = 0;
    HTREEITEM h = m_tree.HitTest(pt, &flags);
    if (h && (flags & TVHT_ONITEMLABEL) && !ReadOnly()) {
        m_tree.SelectItem(h);
        OnEdit();
        *pResult = 1;   // không đóng/mở nhánh khi nhấp đúp để sửa
    }
}

void CPlannerView::OnTreeRClick(NMHDR*, LRESULT* pResult)
{
    CPoint pt;
    ::GetCursorPos(&pt);
    CPoint client = pt;
    m_tree.ScreenToClient(&client);
    UINT flags = 0;
    if (HTREEITEM h = m_tree.HitTest(client, &flags)) {
        m_tree.SelectItem(h);
        m_selected = static_cast<int64_t>(m_tree.GetItemData(h));
        UpdateDetail();
        UpdateButtons();
    }
    ShowContextMenu(pt);
    *pResult = 1;
}

void CPlannerView::OnTreeKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* kd = reinterpret_cast<NMTVKEYDOWN*>(pNMHDR);
    *pResult = 0;
    switch (kd->wVKey) {
    case VK_DELETE: OnDelete(); break;
    case VK_F2:
    case VK_RETURN: OnEdit(); break;
    case VK_INSERT: OnAddChild(); break;
    case VK_SPACE: OnToggleDone(); *pResult = 1; break;
    case VK_APPS: {
        CRect rc;
        if (HTREEITEM h = m_tree.GetSelectedItem()) {
            m_tree.GetItemRect(h, &rc, TRUE);
            m_tree.ClientToScreen(&rc);
            ShowContextMenu(CPoint(rc.left, rc.bottom));
        }
        break;
    }
    default: break;
    }
}

void CPlannerView::OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_filling || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED))
        return;
    m_selected = static_cast<int64_t>(m_list.GetItemData(nm->iItem));
    SelectId(m_selected);
}

void CPlannerView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (m_list.GetNextItem(-1, LVNI_SELECTED) >= 0 && !ReadOnly())
        OnEdit();
}

void CPlannerView::OnListRClick(NMHDR*, LRESULT* pResult)
{
    CPoint pt;
    ::GetCursorPos(&pt);
    ShowContextMenu(pt);
    *pResult = 0;
}

void CPlannerView::OnListColumnClick(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_sortCol == nm->iSubItem)
        m_sortAsc = !m_sortAsc;
    else {
        m_sortCol = nm->iSubItem;
        m_sortAsc = true;
    }
    FillList();
    *pResult = 0;
}

void CPlannerView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    auto darken = [](COLORREF c) { return RGB(GetRValue(c) * 6 / 10, GetGValue(c) * 6 / 10, GetBValue(c) * 6 / 10); };
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT:
        *pResult = CDRF_NOTIFYSUBITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        if (cd->nmcd.uItemState & CDIS_SELECTED)
            break;
        const int64_t id = static_cast<int64_t>(cd->nmcd.lItemlParam);
        const PlanItem* it = m_data.Find(id);
        COLORREF c = ItemColor(id);
        if (it) {
            const Catalog& cat = m_data.catalog;
            switch (cd->iSubItem) {
            case ColStatus:
                if (const Status* st = cat.StatusById(it->statusId))
                    c = darken(one::RgbIntToColorRef(st->color));
                break;
            case ColPriority:
                if (it->priorityId)
                    if (const Priority* pr = cat.PriorityById(*it->priorityId))
                        c = darken(one::RgbIntToColorRef(pr->color));
                break;
            case ColDue: {
                auto s = m_data.stats.find(id);
                if (s != m_data.stats.end() && s->second.overdue)
                    c = kRed;
                break;
            }
            default: break;
            }
        }
        cd->clrText = c != CLR_NONE ? c : kText;
        break;
    }
    default: break;
    }
}

void CPlannerView::OnListClick(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* ia = reinterpret_cast<NMITEMACTIVATE*>(pNMHDR);
    LVHITTESTINFO hit{};
    hit.pt = ia->ptAction;
    m_list.SubItemHitTest(&hit);
    if (hit.iItem < 0 || hit.iSubItem != ColStatus || ReadOnly())
        return;
    SelectId(static_cast<int64_t>(m_list.GetItemData(hit.iItem)));
    CPoint pt = ia->ptAction;
    m_list.ClientToScreen(&pt);
    ShowStatusMenu(pt);
}

void CPlannerView::OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* kd = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);
    *pResult = 0;
    switch (kd->wVKey) {
    case VK_DELETE: OnDelete(); break;
    case VK_F2:
    case VK_RETURN: OnEdit(); break;
    case VK_SPACE: OnToggleDone(); break;
    default: break;
    }
}

BOOL CPlannerView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN) {
        const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const HWND h = pMsg->hwnd;
        auto focusBody = [this] {
            if (m_listMode)
                m_list.SetFocus();
            else if (m_timelineMode)
                m_timeline.SetFocus();
            else
                m_tree.SetFocus();
        };
        if (h == m_quick.GetSafeHwnd()) {
            if (pMsg->wParam == VK_RETURN) {
                QuickAdd(ctrl);
                return TRUE;
            }
            if (pMsg->wParam == VK_ESCAPE) {
                m_quick.SetWindowTextW(L"");
                focusBody();
                return TRUE;
            }
            if (pMsg->wParam == VK_DOWN) {
                focusBody();
                return TRUE;
            }
        } else if (h == m_search.GetSafeHwnd()) {
            if (pMsg->wParam == VK_ESCAPE) {
                m_search.SetWindowTextW(L"");
                focusBody();
                return TRUE;
            }
            if (pMsg->wParam == VK_RETURN || pMsg->wParam == VK_DOWN) {
                focusBody();
                return TRUE;
            }
        }
        const bool mine = h == m_tree.GetSafeHwnd() || h == m_list.GetSafeHwnd() || h == m_timeline.GetSafeHwnd() ||
                          h == m_quick.GetSafeHwnd() || h == m_search.GetSafeHwnd() || h == GetSafeHwnd();
        if (mine && ctrl && pMsg->wParam == 'F' && !m_timelineMode) {
            m_search.SetFocus();
            m_search.SetSel(0, -1);
            return TRUE;
        }
        if (mine && ctrl && pMsg->wParam == 'N') {
            m_quick.SetFocus();
            return TRUE;
        }
    }
    // Alt+Lên / Alt+Xuống: đổi thứ tự mục trong cùng nhóm.
    if (pMsg->message == WM_SYSKEYDOWN && (pMsg->wParam == VK_UP || pMsg->wParam == VK_DOWN) &&
        (pMsg->hwnd == m_tree.GetSafeHwnd() || pMsg->hwnd == m_list.GetSafeHwnd())) {
        pMsg->wParam == VK_UP ? OnMoveUp() : OnMoveDown();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CPlannerView::ShowContextMenu(CPoint screen)
{
    const PlanItem* it = Selected();
    const bool ro = ReadOnly();
    CMenu menu;
    menu.CreatePopupMenu();
    const UINT dis = ro ? MF_GRAYED : 0;
    const ItemKind* kind = it ? m_data.catalog.KindById(it->kindId) : nullptr;
    if (it) {
        menu.AppendMenuW(MF_STRING | dis, ID_PL_TOGGLE_DONE,
                         m_data.catalog.CategoryOf(it->statusId) == StatusCategory::Done ? L"Bỏ đánh dấu xong\tSpace"
                                                                                         : L"Đánh dấu xong\tSpace");
        menu.AppendMenuW(MF_STRING | dis, ID_PL_EDIT, L"Sửa...\tEnter");
        menu.AppendMenuW(MF_STRING | ((ro || (kind && !kind->allowChildren)) ? MF_GRAYED : 0), ID_PL_ADD_CHILD,
                         L"Thêm mục con...\tInsert");
        menu.AppendMenuW(MF_STRING | dis, ID_PL_ADD_SIBLING, L"Thêm mục cùng cấp...");
        CMenu statusMenu;
        statusMenu.CreatePopupMenu();
        for (size_t i = 0; i < m_data.catalog.statuses.size() && i <= ID_PL_STATUS_LAST - ID_PL_STATUS_FIRST; ++i) {
            const Status& s = m_data.catalog.statuses[i];
            statusMenu.AppendMenuW(MF_STRING | dis | (s.id == it->statusId ? MF_CHECKED : 0),
                                   ID_PL_STATUS_FIRST + static_cast<UINT>(i), s.name.c_str());
        }
        menu.AppendMenuW(MF_POPUP | dis, reinterpret_cast<UINT_PTR>(statusMenu.Detach()), L"Đổi trạng thái");
        {
            // Chỉ mục lá mới tự đặt được; mục cha lấy trung bình từ các mục con.
            const bool leaf = !(m_data.stats.count(it->id) && m_data.stats.at(it->id).hasProgress);
            CMenu pm;
            pm.CreatePopupMenu();
            for (int i = 0; i <= 4; ++i) {
                const std::wstring t = std::to_wstring(i * 25) + L"%";
                const bool cur = it->progressManual && *it->progressManual == i * 25;
                pm.AppendMenuW(MF_STRING | (cur ? MF_CHECKED : 0), ID_PL_PROGRESS_FIRST + static_cast<UINT>(i), t.c_str());
            }
            menu.AppendMenuW(MF_POPUP | ((dis || !leaf) ? MF_GRAYED : 0), reinterpret_cast<UINT_PTR>(pm.Detach()),
                             L"Đặt tiến độ");
        }
        menu.AppendMenuW(MF_STRING | dis, ID_PL_SHIFT, L"Dời hạn hàng loạt...");
        menu.AppendMenuW(MF_SEPARATOR);
        menu.AppendMenuW(MF_STRING | dis, ID_PL_MOVE_UP, L"Lên\tAlt+↑");
        menu.AppendMenuW(MF_STRING | dis, ID_PL_MOVE_DOWN, L"Xuống\tAlt+↓");
        menu.AppendMenuW(MF_SEPARATOR);
        menu.AppendMenuW(MF_STRING | dis, ID_PL_DELETE, L"Xóa\tDelete");
        menu.AppendMenuW(MF_STRING, ID_PL_HISTORY, L"Lịch sử của mục...");
        menu.AppendMenuW(MF_SEPARATOR);
    }
    menu.AppendMenuW(MF_STRING | dis, ID_PL_ADD_ROOT, L"Thêm mục gốc...");
    if (!m_listMode && !m_timelineMode) {
        menu.AppendMenuW(MF_STRING, ID_PL_EXPAND_ALL, L"Mở rộng tất cả");
        menu.AppendMenuW(MF_STRING, ID_PL_COLLAPSE_ALL, L"Thu gọn tất cả");
    }
    const UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, screen.x, screen.y, this);
    if (cmd)
        SendMessage(WM_COMMAND, cmd);
}

// ===========================================================================
// Lệnh
// ===========================================================================

void CPlannerView::OnModeTree() { SetMode(ModeTree); }
void CPlannerView::OnModeList() { SetMode(ModeList); }
void CPlannerView::OnModeTimeline() { SetMode(ModeTimeline); }

void CPlannerView::OnScaleChange()
{
    m_timeline.SetScale(m_tlScale.GetCurSel() == 1 ? CTimelineCtrl::Scale::Quarter : CTimelineCtrl::Scale::Month);
}

void CPlannerView::OnFilterChange()
{
    if (m_filling)
        return;
    const int m = m_fMonth.GetCurSel();
    m_filterMonth = m >= 0 && m < static_cast<int>(m_monthValues.size()) ? m_monthValues[static_cast<size_t>(m)] : 0;
    auto data = [](CComboBox& c) {
        const int s = c.GetCurSel();
        return s >= 0 ? static_cast<int64_t>(c.GetItemData(s)) : 0;
    };
    m_filterKind = data(m_fKind);
    m_filterStatus = data(m_fStatus);
    m_filterTag = data(m_fTag);
    FillList();
}

void CPlannerView::OnDetailDblClk()
{
    if (!ReadOnly())
        OnEdit();
}

void CPlannerView::CreateItem(std::optional<int64_t> parentId, int64_t kindId)
{
    if (ReadOnly())
        return;
    PlanItem item;
    item.planId = m_planId;
    item.parentId = parentId;
    item.kindId = kindId;
    std::wstring info = L"Kế hoạch: " + m_data.plan.title;
    if (parentId)
        if (const PlanItem* p = m_data.Find(*parentId))
            info += L"  ›  thuộc: " + p->title;
    CItemEditDlg dlg(m_data.catalog, item, info, this);
    if (dlg.DoModal() != IDOK)
        return;
    int64_t newId = 0;
    if (Guard(L"thêm mục", [&] { newId = m_svc.CreateItem(item); }))
        SelectId(newId);
}

void CPlannerView::OnAddRoot()
{
    if (m_data.catalog.kinds.empty())
        return;
    CreateItem(std::nullopt, m_data.catalog.kinds.front().id);
}

int64_t CPlannerView::ChildKindFor(const PlanItem& parent, bool& ok) const
{
    // Mặc định: loại đứng sau loại của mục cha trong danh mục (Giai đoạn -> Mục tiêu -> Task...).
    ok = true;
    const auto& kinds = m_data.catalog.kinds;
    int64_t kindId = kinds.front().id;
    for (size_t i = 0; i < kinds.size(); ++i) {
        if (kinds[i].id == parent.kindId) {
            if (!kinds[i].allowChildren) {
                AfxMessageBox((L"Loại '" + kinds[i].name + L"' không chứa được mục con.").c_str(), MB_ICONINFORMATION);
                ok = false;
                return 0;
            }
            kindId = i + 1 < kinds.size() ? kinds[i + 1].id : kinds[i].id;
            break;
        }
    }
    return kindId;
}

void CPlannerView::OnAddChild()
{
    const PlanItem* parent = Selected();
    if (!parent || ReadOnly() || m_data.catalog.kinds.empty())
        return;
    bool ok = true;
    const int64_t kindId = ChildKindFor(*parent, ok);
    if (ok)
        CreateItem(parent->id, kindId);
}

void CPlannerView::QuickAdd(bool asChild)
{
    if (ReadOnly() || m_data.catalog.kinds.empty())
        return;
    CString raw;
    m_quick.GetWindowTextW(raw);
    raw.Trim();
    if (raw.IsEmpty())
        return;
    const PlanItem* sel = Selected();
    PlanItem item;
    item.planId = m_planId;
    item.title = static_cast<const wchar_t*>(raw);
    if (sel && asChild) {
        bool ok = true;
        item.kindId = ChildKindFor(*sel, ok);
        if (!ok)
            return;
        item.parentId = sel->id;
    } else if (sel) {
        item.parentId = sel->parentId;
        item.kindId = sel->kindId;
    } else {
        item.kindId = m_data.catalog.kinds.front().id;
    }
    if (item.parentId)
        if (HTREEITEM h = TreeHandle(*item.parentId))
            m_tree.Expand(h, TVE_EXPAND);   // nhánh vừa thêm vào không bị thu gọn khi nạp lại
    int64_t newId = 0;
    if (Guard(L"thêm mục", [&] { newId = m_svc.CreateItem(item); })) {
        m_quick.SetWindowTextW(L"");
        if (!m_searchText.empty())
            m_search.SetWindowTextW(L"");   // tránh bộ lọc ẩn mục vừa thêm
        SelectId(newId);
    }
}

void CPlannerView::OnToggleDone()
{
    const PlanItem* it = Selected();
    if (!it || ReadOnly())
        return;
    const Catalog& c = m_data.catalog;
    const Status* target = c.CategoryOf(it->statusId) == StatusCategory::Done ? c.DefaultStatus()
                                                                                : c.FirstWithCategory(StatusCategory::Done);
    if (!target)
        return;
    const int64_t id = it->id, sid = target->id;
    Guard(L"đổi trạng thái", [&] { m_svc.SetStatus(id, sid); });
}

void CPlannerView::OnSearchChange()
{
    CString t;
    m_search.GetWindowTextW(t);
    t.Trim();
    m_searchText = static_cast<const wchar_t*>(t);
    FillTree();
    if (m_listMode)
        FillList();
}

void CPlannerView::OnHideDoneClick()
{
    m_hideDoneOn = m_hideDone.GetCheck() == BST_CHECKED;
    FillTree();
    if (m_listMode)
        FillList();
}

void CPlannerView::ShowStatusMenu(CPoint screen)
{
    const PlanItem* it = Selected();
    if (!it || ReadOnly())
        return;
    CMenu menu;
    menu.CreatePopupMenu();
    for (size_t i = 0; i < m_data.catalog.statuses.size() && i <= ID_PL_STATUS_LAST - ID_PL_STATUS_FIRST; ++i) {
        const Status& s = m_data.catalog.statuses[i];
        menu.AppendMenuW(MF_STRING | (s.id == it->statusId ? MF_CHECKED : 0), ID_PL_STATUS_FIRST + static_cast<UINT>(i),
                         s.name.c_str());
    }
    const UINT cmd = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, screen.x, screen.y, this);
    if (cmd)
        SendMessage(WM_COMMAND, cmd);
}

CPlannerView::RowColumns CPlannerView::ColumnsFor(int w) const
{
    RowColumns c;
    c.status = 112;
    c.due = w >= 520 ? 180 : 120;
    if (w >= 700)
        c.progress = 108;
    if (w >= 940)
        c.priority = 92;
    return c;
}

void CPlannerView::OnTreeClick(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (ReadOnly())
        return;
    CPoint pt;
    ::GetCursorPos(&pt);
    CPoint client = pt;
    m_tree.ScreenToClient(&client);
    UINT flags = 0;
    HTREEITEM h = m_tree.HitTest(client, &flags);
    if (!h)
        return;
    CRect rc;
    m_tree.GetClientRect(&rc);
    const RowColumns cols = ColumnsFor(rc.Width());
    const int left = rc.right - cols.Total();
    if (client.x >= left && client.x < left + cols.status) {
        m_tree.SelectItem(h);
        m_selected = static_cast<int64_t>(m_tree.GetItemData(h));
        UpdateDetail();
        UpdateButtons();
        ShowStatusMenu(pt);
    }
}

// Vẽ phần bên phải mỗi dòng của cây: [trạng thái] [ưu tiên] [hạn + còn/quá ngày] [thanh tiến độ].
void CPlannerView::PaintTreeRow(CDC& dc, const CRect& row, int64_t id, bool selected)
{
    const PlanItem* it = m_data.Find(id);
    if (!it)
        return;
    const Catalog& cat = m_data.catalog;
    const StatusCategory sc = cat.CategoryOf(it->statusId);
    const RowColumns cols = ColumnsFor(row.Width());
    CRect area(row.right - cols.Total(), row.top, row.right, row.bottom);
    COLORREF bg = ::GetSysColor(COLOR_WINDOW);
    if (selected)
        bg = ::GetSysColor(COLOR_HIGHLIGHT);
    else if (id == m_selected)
        bg = ::GetSysColor(COLOR_BTNFACE);
    dc.FillSolidRect(area, bg);
    dc.SetBkMode(TRANSPARENT);
    CFont* oldFont = dc.SelectObject(&UiFont());
    const COLORREF normal = selected ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : kText;
    const COLORREF muted = selected ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : kMuted;
    const int vpad = 4;
    int x = area.left;

    // Trạng thái: viên thuốc màu.
    if (const Status* st = cat.StatusById(it->statusId)) {
        const COLORREF c = one::RgbIntToColorRef(st->color);
        CRect pill(x + 4, row.top + vpad, x + cols.status - 6, row.bottom - vpad);
        CBrush br(c);
        CPen nullPen(PS_NULL, 0, RGB(0, 0, 0));
        CBrush* ob = dc.SelectObject(&br);
        CPen* op = dc.SelectObject(&nullPen);
        dc.RoundRect(pill, CPoint(pill.Height(), pill.Height()));
        dc.SelectObject(ob);
        dc.SelectObject(op);
        const int lum = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
        dc.SetTextColor(lum > 150 ? RGB(32, 33, 36) : RGB(255, 255, 255));
        CRect tr = pill;
        tr.DeflateRect(8, 0);
        dc.DrawTextW(st->name.c_str(), -1, tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    x += cols.status;

    // Ưu tiên: chấm màu + tên.
    if (cols.priority) {
        if (it->priorityId) {
            if (const Priority* pr = cat.PriorityById(*it->priorityId)) {
                const int d = 9;
                const int cy = (row.top + row.bottom) / 2;
                CBrush br(one::RgbIntToColorRef(pr->color));
                CPen nullPen(PS_NULL, 0, RGB(0, 0, 0));
                CBrush* ob = dc.SelectObject(&br);
                CPen* op = dc.SelectObject(&nullPen);
                dc.Ellipse(x + 6, cy - d / 2, x + 6 + d, cy - d / 2 + d);
                dc.SelectObject(ob);
                dc.SelectObject(op);
                dc.SetTextColor(normal);
                CRect tr(x + 6 + d + 6, row.top, x + cols.priority - 2, row.bottom);
                dc.DrawTextW(pr->name.c_str(), -1, tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
        }
        x += cols.priority;
    }

    // Hạn: ngày + còn/quá bao nhiêu ngày.
    {
        auto s = m_data.stats.find(id);
        const bool overdue = s != m_data.stats.end() && s->second.overdue;
        std::wstring text;
        COLORREF c = normal;
        if (it->due.date) {
            text = FormatDate(it->due);
            const int64_t days = it->due.date->ToSerial() - Date::Today().ToSerial();
            if (sc == StatusCategory::Done || sc == StatusCategory::Cancelled) {
                if (!selected)
                    c = kGray;
            } else if (overdue) {
                text += L"  ·  quá " + std::to_wstring(-days) + L" ngày";
                if (!selected)
                    c = kRed;
            } else if (days == 0) {
                text += L"  ·  hôm nay";
                if (!selected)
                    c = kOrange;
            } else if (days > 0 && days <= 7) {
                text += L"  ·  còn " + std::to_wstring(days) + L" ngày";
                if (!selected)
                    c = kOrange;
            }
        } else if (it->start.date) {
            text = L"từ " + FormatDate(it->start);
            c = muted;
        }
        const bool warnSoon = !selected && !overdue && c == kOrange;
        if (overdue)
            dc.SelectObject(&UiBoldFont());
        CRect tr(x + 6, row.top, x + cols.due - 2, row.bottom);
        if ((overdue || warnSoon) && !selected) {
            // Cảnh báo: nền nhạt bo tròn quanh ngày hạn để nổi bật hơn chữ thường.
            CRect meas(0, 0, tr.Width() - 12, 0);
            dc.DrawTextW(text.c_str(), -1, meas, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            CRect pill(tr.left - 4, row.top + 4, tr.left + meas.Width() + 12, row.bottom - 4);
            CBrush br(overdue ? RGB(252, 232, 230) : RGB(254, 243, 224));
            CPen pen(PS_SOLID, 1, overdue ? RGB(240, 150, 145) : RGB(240, 200, 140));
            CBrush* ob = dc.SelectObject(&br);
            CPen* op = dc.SelectObject(&pen);
            dc.RoundRect(pill, CPoint(pill.Height(), pill.Height()));
            dc.SelectObject(ob);
            dc.SelectObject(op);
            tr.left += 4;
            c = overdue ? RGB(165, 14, 14) : RGB(150, 70, 0);
        }
        dc.SetTextColor(c);
        dc.DrawTextW(text.c_str(), -1, tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        dc.SelectObject(&UiFont());
        x += cols.due;
    }

    // Tiến độ: thanh + %.
    if (cols.progress) {
        auto s = m_data.stats.find(id);
        if (s != m_data.stats.end() && s->second.counted && sc != StatusCategory::Cancelled &&
            (s->second.hasProgress || it->progressManual || sc == StatusCategory::Done)) {
            const double p = (std::min)(100.0, s->second.progress);
            const int textW = 38, barH = 6;
            const int bx = x + 4, bw = cols.progress - textW - 12;
            const int by = (row.top + row.bottom - barH) / 2;
            dc.FillSolidRect(bx, by, bw, barH, selected ? RGB(120, 160, 230) : RGB(228, 230, 233));
            const COLORREF fill = p >= 100 ? RGB(52, 168, 83) : kBlue;
            dc.FillSolidRect(bx, by, static_cast<int>(bw * p / 100.0), barH, selected ? RGB(255, 255, 255) : fill);
            dc.SetTextColor(muted);
            CRect tr(bx + bw + 4, row.top, x + cols.progress - 2, row.bottom);
            dc.DrawTextW(Percent(p).c_str(), -1, tr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
    dc.SelectObject(oldFont);
}

void CPlannerView::OnAddSibling()
{
    const PlanItem* it = Selected();
    if (!it)
        return OnAddRoot();
    CreateItem(it->parentId, it->kindId);
}

void CPlannerView::OnEdit()
{
    const PlanItem* sel = Selected();
    if (!sel || ReadOnly())
        return;
    PlanItem item = *sel;
    std::wstring info = L"Kế hoạch: " + m_data.plan.title;
    const std::wstring path = PathOf(item);
    if (!path.empty())
        info += L"  ›  thuộc: " + path;
    CItemEditDlg dlg(m_data.catalog, item, info, this);
    if (dlg.DoModal() != IDOK)
        return;
    Guard(L"lưu mục", [&] { m_svc.UpdateItem(item); });
}

void CPlannerView::OnDelete()
{
    const PlanItem* it = Selected();
    if (!it || ReadOnly())
        return;
    const int children = PlannerService::CountDescendants(m_data, it->id);
    std::wstring msg = L"Xóa \"" + it->title + L"\"";
    if (children > 0)
        msg += L" cùng " + std::to_wstring(children) + L" mục con";
    msg += L"?\n\nThao tác được ghi vào lịch sử nhưng không hoàn tác được.";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    const std::optional<int64_t> parent = it->parentId;
    const int64_t id = it->id;
    if (Guard(L"xóa mục", [&] { m_svc.DeleteItem(id); }))
        SelectId(parent.value_or(0));
}

void CPlannerView::OnMoveUp()
{
    if (const PlanItem* it = Selected(); it && !ReadOnly()) {
        const int64_t id = it->id;
        Guard(L"đổi thứ tự", [&] { m_svc.MoveSibling(id, -1); });
        SelectId(id);
    }
}

void CPlannerView::OnMoveDown()
{
    if (const PlanItem* it = Selected(); it && !ReadOnly()) {
        const int64_t id = it->id;
        Guard(L"đổi thứ tự", [&] { m_svc.MoveSibling(id, +1); });
        SelectId(id);
    }
}

void CPlannerView::HandleDrop(int64_t dragId, int64_t targetId, CPlanTreeCtrl::DropPos pos)
{
    if (ReadOnly())
        return;
    std::optional<int64_t> parent;
    std::optional<int64_t> before;
    if (targetId) {
        const PlanItem* target = m_data.Find(targetId);
        if (!target)
            return;
        switch (pos) {
        case CPlanTreeCtrl::DropPos::Inside:
            parent = target->id;
            break;
        case CPlanTreeCtrl::DropPos::Before:
            parent = target->parentId;
            before = target->id;
            break;
        case CPlanTreeCtrl::DropPos::After: {
            // Đặt ngay sau target = đặt trước anh em kế tiếp của target (bỏ qua chính mục đang kéo).
            parent = target->parentId;
            auto siblings = m_data.ChildrenOf(target->parentId);
            siblings.erase(std::remove_if(siblings.begin(), siblings.end(),
                                          [dragId](const PlanItem* s) { return s->id == dragId; }),
                           siblings.end());
            for (size_t i = 0; i < siblings.size(); ++i)
                if (siblings[i]->id == target->id && i + 1 < siblings.size())
                    before = siblings[i + 1]->id;
            break;
        }
        }
    }
    if (parent)
        m_collapsed.erase(*parent);   // mở nhánh vừa thả vào
    Guard(L"di chuyển mục", [&] { m_svc.MoveItem(dragId, parent, before); });
    SelectId(dragId);
}

void CPlannerView::OnShift()
{
    const PlanItem* it = Selected();
    if (!it || ReadOnly())
        return;
    const PlanItem root = *it;
    CShiftDatesDlg dlg(m_svc, root, this);
    if (dlg.DoModal() != IDOK)
        return;
    Guard(L"dời hạn", [&] { m_svc.ApplyShift(root.id, dlg.months, dlg.shiftStart); });
}

void CPlannerView::OnHistory()
{
    one::ChangeQuery q;
    q.moduleId = kModuleId;
    std::wstring title = L"Lịch sử — module Kế hoạch";
    if (const PlanItem* it = Selected()) {
        q.entityType = L"item";
        q.entityUid = it->uid;
        title = L"Lịch sử — " + it->title;
    }
    m_svc.Core().Ui().ShowHistory(title, q, m_svc.HistoryDescriber());
}

void CPlannerView::OnEditPlan()
{
    if (ReadOnly())
        return;
    Plan plan = m_data.plan;
    CPlanEditDlg dlg(plan, this);
    if (dlg.DoModal() != IDOK)
        return;
    Guard(L"lưu kế hoạch", [&] { m_svc.UpdatePlan(plan); });
}

void CPlannerView::OnExpandAll()
{
    m_collapsed.clear();
    std::function<void(HTREEITEM)> walk = [&](HTREEITEM h) {
        for (; h; h = m_tree.GetNextSiblingItem(h)) {
            m_tree.Expand(h, TVE_EXPAND);
            walk(m_tree.GetChildItem(h));
        }
    };
    walk(m_tree.GetRootItem());
}

void CPlannerView::OnCollapseAll()
{
    std::function<void(HTREEITEM)> walk = [&](HTREEITEM h) {
        for (; h; h = m_tree.GetNextSiblingItem(h)) {
            walk(m_tree.GetChildItem(h));
            m_tree.Expand(h, TVE_COLLAPSE);
        }
    };
    walk(m_tree.GetRootItem());
}

void CPlannerView::OnStatusCommand(UINT id)
{
    const PlanItem* it = Selected();
    const size_t idx = id - ID_PL_STATUS_FIRST;
    if (!it || ReadOnly() || idx >= m_data.catalog.statuses.size())
        return;
    const int64_t itemId = it->id;
    const int64_t statusId = m_data.catalog.statuses[idx].id;
    Guard(L"đổi trạng thái", [&] { m_svc.SetStatus(itemId, statusId); });
}

} // namespace planner
