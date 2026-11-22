#include "pch.h"
#include "Modules/Planner/Views/PlanListView.h"
#include "Modules/Planner/Views/PlannerDialogs.h"
#include "Modules/Planner/Views/PlannerControls.h"
#include "Modules/Planner/PlannerRes.h"
#include "Core/Sdk/Text.h"

namespace planner {

namespace {
const int kPad = 8;
enum { ColTitle, ColPeriod, ColVersion, ColState, ColProgress, ColOverdue, ColItems };
}

BEGIN_MESSAGE_MAP(CPlanListView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SETFOCUS()
    ON_COMMAND(ID_PLANS_OPEN, &CPlanListView::OnOpen)
    ON_COMMAND(ID_PLANS_NEW, &CPlanListView::OnNew)
    ON_COMMAND(ID_PLANS_EDIT, &CPlanListView::OnEdit)
    ON_COMMAND(ID_PLANS_ARCHIVE, &CPlanListView::OnArchive)
    ON_COMMAND(ID_PLANS_DELETE, &CPlanListView::OnDelete)
    ON_COMMAND(ID_PLANS_STATUSES, &CPlanListView::OnStatuses)
    ON_COMMAND(ID_PLANS_PRIORITIES, &CPlanListView::OnPriorities)
    ON_COMMAND(ID_PLANS_TAGS, &CPlanListView::OnTags)
    ON_COMMAND(ID_PLANS_KINDS, &CPlanListView::OnKinds)
    ON_COMMAND(ID_PLANS_HISTORY, &CPlanListView::OnHistory)
    ON_NOTIFY(NM_DBLCLK, IDC_PL_LIST, &CPlanListView::OnListDblClk)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_PL_LIST, &CPlanListView::OnListItemChanged)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_PL_LIST, &CPlanListView::OnListCustomDraw)
    ON_NOTIFY(LVN_KEYDOWN, IDC_PL_LIST, &CPlanListView::OnListKeyDown)
END_MESSAGE_MAP()

CPlanListView::CPlanListView(PlannerService& service) : m_svc(service)
{
}

CPlanListView::~CPlanListView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CPlanListView::AddButton(UINT id, const wchar_t* text)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&UiFont());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

BOOL CPlanListView::CreateView(CWnd* parent)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    AddButton(ID_PLANS_OPEN, L"Mở");
    AddButton(ID_PLANS_NEW, L"+ Tạo kế hoạch...");
    AddButton(ID_PLANS_EDIT, L"Sửa...");
    AddButton(ID_PLANS_ARCHIVE, L"Lưu trữ && tạo phiên bản mới...");
    AddButton(ID_PLANS_DELETE, L"Xóa...");
    AddButton(ID_PLANS_STATUSES, L"Trạng thái...");
    AddButton(ID_PLANS_PRIORITIES, L"Ưu tiên...");
    AddButton(ID_PLANS_TAGS, L"Nhãn...");
    AddButton(ID_PLANS_KINDS, L"Loại mục...");
    AddButton(ID_PLANS_HISTORY, L"Lịch sử");

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                  CRect(), this, IDC_PL_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&UiFont());
    m_list.InsertColumn(ColTitle, L"Kế hoạch", LVCFMT_LEFT, 280);
    m_list.InsertColumn(ColPeriod, L"Thời gian", LVCFMT_LEFT, 170);
    m_list.InsertColumn(ColVersion, L"Phiên bản", LVCFMT_RIGHT, 70);
    m_list.InsertColumn(ColState, L"Trạng thái", LVCFMT_LEFT, 110);
    m_list.InsertColumn(ColProgress, L"Hoàn thành", LVCFMT_RIGHT, 85);
    m_list.InsertColumn(ColOverdue, L"Quá hạn", LVCFMT_RIGHT, 70);
    m_list.InsertColumn(ColItems, L"Số mục", LVCFMT_RIGHT, 65);

    m_sub = m_svc.Core().Events().Subscribe("planner.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    Reload();
    return TRUE;
}

void CPlanListView::Reload()
{
    m_svc.Core().Ui().RunGuarded(L"tải danh sách kế hoạch", [&] {
        m_rows.clear();
        for (const auto& p : m_svc.ListPlans()) {
            const PlanData d = m_svc.LoadPlan(p.id);
            m_rows.push_back({ p, d.progress, d.overdueCount, static_cast<int>(d.items.size()) });
        }
    });
    Fill();
}

void CPlanListView::Fill()
{
    const int64_t selectedId = Selected() ? Selected()->plan.id : 0;
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    int sel = m_rows.empty() ? -1 : 0;
    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
        const Row& r = m_rows[static_cast<size_t>(i)];
        m_list.InsertItem(i, r.plan.title.c_str());
        m_list.SetItemData(i, static_cast<DWORD_PTR>(i));
        m_list.SetItemText(i, ColPeriod, FormatRange(r.plan.start, r.plan.end).c_str());
        m_list.SetItemText(i, ColVersion, std::to_wstring(r.plan.version).c_str());
        m_list.SetItemText(i, ColState, r.plan.archived ? L"Đã lưu trữ" : L"Đang dùng");
        wchar_t pct[16];
        swprintf_s(pct, L"%.0f%%", r.progress);
        m_list.SetItemText(i, ColProgress, pct);
        m_list.SetItemText(i, ColOverdue, r.overdue ? std::to_wstring(r.overdue).c_str() : L"");
        m_list.SetItemText(i, ColItems, std::to_wstring(r.items).c_str());
        if (r.plan.id == selectedId)
            sel = i;
    }
    if (sel >= 0)
        m_list.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();
    UpdateButtons();
}

const CPlanListView::Row* CPlanListView::Selected() const
{
    if (!m_list.GetSafeHwnd())
        return nullptr;
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (sel < 0)
        return nullptr;
    const size_t idx = static_cast<size_t>(m_list.GetItemData(sel));
    return idx < m_rows.size() ? &m_rows[idx] : nullptr;
}

void CPlanListView::UpdateButtons()
{
    const Row* r = Selected();
    auto enable = [&](UINT id, bool on) {
        if (CWnd* w = GetDlgItem(id))
            w->EnableWindow(on);
    };
    enable(ID_PLANS_OPEN, r != nullptr);
    enable(ID_PLANS_EDIT, r && !r->plan.archived);
    enable(ID_PLANS_ARCHIVE, r && !r->plan.archived);
    enable(ID_PLANS_DELETE, r != nullptr);
}

void CPlanListView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&UiFont());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    m_headerH = lineH * 2 + 26;
    int x = kPad;
    for (auto& b : m_buttons) {
        CString t;
        b->GetWindowTextW(t);
        t.Replace(L"&&", L"&");
        const int w = dc.GetTextExtent(t).cx + 22;
        if (b->GetDlgCtrlID() == ID_PLANS_STATUSES)
            x += 16;
        b->MoveWindow(x, m_headerH, w, btnH);
        x += w + 4;
    }
    dc.SelectObject(old);
    const int top = m_headerH + btnH + kPad;
    m_list.MoveWindow(kPad, top, rc.Width() - 2 * kPad, (std::max)(10, rc.Height() - top - kPad));
    Invalidate(FALSE);
}

void CPlanListView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

BOOL CPlanListView::OnEraseBkgnd(CDC*)
{
    return TRUE;
}

void CPlanListView::OnSetFocus(CWnd* pOldWnd)
{
    CWnd::OnSetFocus(pOldWnd);
    if (m_list.GetSafeHwnd())
        m_list.SetFocus();
}

void CPlanListView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    CFont* old = dc.SelectObject(&UiTitleFont());
    dc.SetTextColor(RGB(32, 33, 36));
    dc.TextOutW(kPad + 4, 10, L"Kế hoạch");
    const int h = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&UiFont());
    dc.SetTextColor(RGB(95, 99, 104));
    int active = 0, archived = 0;
    for (const auto& r : m_rows)
        (r.plan.archived ? archived : active)++;
    const std::wstring info = std::to_wstring(active) + L" kế hoạch đang dùng, " + std::to_wstring(archived) +
                              L" bản đã lưu trữ. Nhấp đúp để mở; danh mục trạng thái/nhãn/loại mục dùng chung cho mọi kế hoạch.";
    dc.TextOutW(kPad + 4, 12 + h, info.c_str(), static_cast<int>(info.size()));
    dc.SelectObject(old);
}

void CPlanListView::OpenPlan(const Plan& plan)
{
    one::ViewRequest req;
    req.navKey = L"plan:" + plan.uid;
    m_svc.Core().Ui().OpenView(kModuleId, req);
}

void CPlanListView::OnOpen()
{
    if (const Row* r = Selected())
        OpenPlan(r->plan);
}

void CPlanListView::OnNew()
{
    Plan plan;
    CPlanEditDlg dlg(plan, this);
    if (dlg.DoModal() != IDOK)
        return;
    int64_t id = 0;
    if (m_svc.Core().Ui().RunGuarded(L"tạo kế hoạch", [&] { id = m_svc.CreatePlan(plan); })) {
        if (auto p = m_svc.GetPlan(id))
            OpenPlan(*p);
    }
}

void CPlanListView::OnEdit()
{
    const Row* r = Selected();
    if (!r || r->plan.archived)
        return;
    Plan plan = r->plan;
    CPlanEditDlg dlg(plan, this);
    if (dlg.DoModal() != IDOK)
        return;
    m_svc.Core().Ui().RunGuarded(L"lưu kế hoạch", [&] { m_svc.UpdatePlan(plan); });
}

void CPlanListView::OnArchive()
{
    const Row* r = Selected();
    if (!r || r->plan.archived)
        return;
    const Plan plan = r->plan;
    CArchivePlanDlg dlg(plan, this);
    if (dlg.DoModal() != IDOK)
        return;
    int64_t newId = 0;
    if (m_svc.Core().Ui().RunGuarded(L"lưu trữ kế hoạch", [&] {
            newId = m_svc.ArchiveAndCreateVersion(plan.id, dlg.newTitle, dlg.note);
        })) {
        if (auto p = m_svc.GetPlan(newId))
            OpenPlan(*p);
    }
}

void CPlanListView::OnDelete()
{
    const Row* r = Selected();
    if (!r)
        return;
    const Plan plan = r->plan;
    const std::wstring msg = L"Xóa vĩnh viễn kế hoạch \"" + plan.title + L"\" (phiên bản " +
                             std::to_wstring(plan.version) + L") cùng " + std::to_wstring(r->items) +
                             L" mục?\n\nKhông hoàn tác được. Nếu chỉ muốn giữ lại bản cũ, hãy dùng "
                             L"\"Lưu trữ & tạo phiên bản mới\".";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa kế hoạch", [&] { m_svc.DeletePlan(plan.id); });
}

void CPlanListView::OnStatuses() { m_svc.Core().Ui().EditLookup(m_svc.StatusLookup()); }
void CPlanListView::OnPriorities() { m_svc.Core().Ui().EditLookup(m_svc.PriorityLookup()); }
void CPlanListView::OnTags() { m_svc.Core().Ui().EditLookup(m_svc.TagLookup()); }
void CPlanListView::OnKinds() { m_svc.Core().Ui().EditLookup(m_svc.KindLookup()); }

void CPlanListView::OnHistory()
{
    one::ChangeQuery q;
    q.moduleId = kModuleId;
    std::wstring title = L"Lịch sử — module Kế hoạch";
    if (const Row* r = Selected()) {
        q.entityType = L"plan";
        q.entityUid = r->plan.uid;
        title = L"Lịch sử — " + r->plan.title + L" (v" + std::to_wstring(r->plan.version) + L")";
    }
    m_svc.Core().Ui().ShowHistory(title, q, m_svc.HistoryDescriber());
}

void CPlanListView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    OnOpen();
    *pResult = 0;
}

void CPlanListView::OnListItemChanged(NMHDR*, LRESULT* pResult)
{
    UpdateButtons();
    *pResult = 0;
}

void CPlanListView::OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* kd = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);
    if (kd->wVKey == VK_RETURN)
        OnOpen();
    else if (kd->wVKey == VK_DELETE)
        OnDelete();
    *pResult = 0;
}

void CPlanListView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        const size_t idx = static_cast<size_t>(cd->nmcd.lItemlParam);
        if (idx < m_rows.size() && m_rows[idx].plan.archived)
            cd->clrText = RGB(128, 134, 139);
    }
}

} // namespace planner
