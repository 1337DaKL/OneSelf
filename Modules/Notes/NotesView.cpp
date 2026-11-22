#include "pch.h"
#include "Modules/Notes/NotesView.h"
#include "Modules/Notes/NotesRes.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"

namespace notes {

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const int kPad = 8;
const int kListW = 320;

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
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }

std::wstring ShortTime(const std::wstring& iso)
{
    // "2026-11-20T18:30:00" -> "20/11 18:30"
    if (iso.size() < 16)
        return iso;
    return iso.substr(8, 2) + L"/" + iso.substr(5, 2) + L" " + iso.substr(11, 5);
}
} // namespace

BEGIN_MESSAGE_MAP(CNotesView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_NOTES_NEW, ID_NOTES_HISTORY, &CNotesView::OnCommandRange)
    ON_EN_CHANGE(IDC_NV_SEARCH, &CNotesView::OnSearchChange)
    ON_EN_CHANGE(IDC_NV_TITLE, &CNotesView::OnEditChange)
    ON_EN_CHANGE(IDC_NV_BODY, &CNotesView::OnEditChange)
    ON_BN_CLICKED(IDC_NV_PINNED, &CNotesView::OnPinnedClick)
    ON_CBN_SELCHANGE(IDC_NV_COLOR, &CNotesView::OnColorChange)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_NV_LIST, &CNotesView::OnListItemChanged)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_NV_LIST, &CNotesView::OnListCustomDraw)
END_MESSAGE_MAP()

CNotesView::CNotesView(NotesRepository& repo) : m_repo(repo)
{
}

CNotesView::~CNotesView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CNotesView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

BOOL CNotesView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    AddButton(ID_NOTES_NEW, L"+ Ghi chú mới");
    AddButton(ID_NOTES_SAVE, L"Lưu (Ctrl+S)");
    AddButton(ID_NOTES_DELETE, L"Xóa");
    AddButton(ID_NOTES_HISTORY, L"Lịch sử");

    m_search.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this,
                      IDC_NV_SEARCH);
    m_search.SetFont(&Font());
    m_search.SetCueBanner(L"Tìm trong tiêu đề và nội dung...");

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                      LVS_NOSORTHEADER,
                  CRect(), this, IDC_NV_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&Font());
    m_list.InsertColumn(0, L"Tiêu đề", LVCFMT_LEFT, 200);
    m_list.InsertColumn(1, L"Sửa lúc", LVCFMT_LEFT, 90);
    m_list.InsertColumn(2, L"Nội dung", LVCFMT_LEFT, 0);   // ẩn trên màn hình, dùng khi xuất CSV

    MakeFont(m_titleFont, FW_SEMIBOLD, 130);
    m_title.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this,
                     IDC_NV_TITLE);
    m_title.SetFont(&m_titleFont);
    m_title.SetCueBanner(L"Tiêu đề");
    m_title.SetLimitText(300);
    m_pinned.Create(L"Ghim lên Tổng quan", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(), this,
                    IDC_NV_PINNED);
    m_pinned.SetFont(&Font());
    m_color.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this,
                   IDC_NV_COLOR);
    m_color.SetFont(&Font());
    m_color.AddString(L"Màu: mặc định");
    for (const auto& c : kNoteColors)
        m_color.AddString((std::wstring(L"Màu: ") + c.name).c_str());
    m_body.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
                    CRect(), this, IDC_NV_BODY);
    m_body.SetFont(&Font());
    m_body.SetLimitText(0);
    m_status.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, CRect(), this, IDC_NV_STATUS);
    m_status.SetFont(&Font());

    m_sub = m_repo.Core().Events().Subscribe("notes.*", [this](const one::Event&) {
        if (GetSafeHwnd() && !m_filling)
            FillList(m_hasCurrent ? m_current.id : 0);
    });
    Reload();
    Navigate(request);
    return TRUE;
}

void CNotesView::Navigate(const one::ViewRequest& request)
{
    if (!request.args.is_object() || !request.args.contains("select") || !request.args["select"].is_string())
        return;
    if (!SaveIfDirty())
        return;
    if (auto n = m_repo.FindByUid(one::FromUtf8(request.args["select"].get<std::string>()))) {
        m_search.SetWindowTextW(L"");
        FillList(n->id);
    }
}

void CNotesView::Reload()
{
    FillList(m_hasCurrent ? m_current.id : 0);
    Layout();
}

void CNotesView::FillList(int64_t selectId)
{
    CString filter;
    m_search.GetWindowTextW(filter);
    m_repo.Core().Ui().RunGuarded(L"tải ghi chú", [&] { m_notes = m_repo.List(filter.GetString()); });
    m_filling = true;
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    int sel = -1;
    for (int i = 0; i < static_cast<int>(m_notes.size()); ++i) {
        const Note& n = m_notes[static_cast<size_t>(i)];
        m_list.InsertItem(i, ((n.pinned ? L"📌 " : L"") + n.title).c_str());
        m_list.SetItemData(i, static_cast<DWORD_PTR>(n.id));
        m_list.SetItemText(i, 1, ShortTime(n.updatedAt).c_str());
        m_list.SetItemText(i, 2, n.body.c_str());
        if (n.id == selectId)
            sel = i;
    }
    if (sel < 0 && !m_dirty && !m_notes.empty() && !(m_hasCurrent && m_current.id == 0))
        sel = 0;
    if (sel >= 0) {
        m_list.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(sel, FALSE);
    }
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();
    m_filling = false;
    // Đang soạn dở thì giữ nguyên ô soạn thảo; ngược lại hiện ghi chú được chọn.
    if (!m_dirty)
        ShowNote(sel >= 0 ? &m_notes[static_cast<size_t>(sel)] : nullptr);
}

void CNotesView::ShowNote(const Note* n)
{
    m_filling = true;
    m_hasCurrent = n != nullptr;
    m_current = n ? *n : Note{};
    m_title.SetWindowTextW(m_current.title.c_str());
    m_body.SetWindowTextW(m_current.body.c_str());
    m_pinned.SetCheck(m_current.pinned ? BST_CHECKED : BST_UNCHECKED);
    int colorIdx = 0;
    if (m_current.color)
        for (size_t i = 0; i < std::size(kNoteColors); ++i)
            if (kNoteColors[i].rgb == *m_current.color)
                colorIdx = static_cast<int>(i) + 1;
    m_color.SetCurSel(colorIdx);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_title, &m_body, &m_pinned, &m_color })
        w->EnableWindow(m_hasCurrent);
    m_filling = false;
    SetDirty(false);
    if (!m_hasCurrent)
        m_status.SetWindowTextW(m_notes.empty() ? L"Chưa có ghi chú nào. Bấm \"+ Ghi chú mới\"." : L"");
    else
        m_status.SetWindowTextW((L"Tạo " + ShortTime(m_current.createdAt) + L" · sửa " + ShortTime(m_current.updatedAt)).c_str());
    Invalidate(FALSE);
}

void CNotesView::SetDirty(bool dirty)
{
    m_dirty = dirty;
    GetDlgItem(ID_NOTES_SAVE)->EnableWindow(dirty);
    GetDlgItem(ID_NOTES_DELETE)->EnableWindow(m_hasCurrent);
    GetDlgItem(ID_NOTES_HISTORY)->EnableWindow(m_hasCurrent && m_current.id != 0);
    if (dirty)
        m_status.SetWindowTextW(L"Chưa lưu — tự lưu khi chuyển ghi chú hoặc đóng tab.");
}

void CNotesView::SaveCurrent()
{
    if (!m_hasCurrent)
        return;
    Note n = m_current;
    CString s;
    m_title.GetWindowTextW(s);
    n.title = s.Trim().GetString();
    m_body.GetWindowTextW(s);
    n.body = s.GetString();
    n.pinned = m_pinned.GetCheck() == BST_CHECKED;
    const int c = m_color.GetCurSel();
    n.color = c > 0 ? std::optional<int64_t>(kNoteColors[c - 1].rgb) : std::nullopt;
    m_filling = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"lưu ghi chú", [&] { n.id = m_repo.Save(n); });
    m_filling = false;
    if (!ok)
        return;
    m_dirty = false;
    FillList(n.id);
    m_repo.Core().Ui().SetStatusText(L"Đã lưu ghi chú \"" + n.title + L"\"");
}

bool CNotesView::SaveIfDirty()
{
    if (m_dirty)
        SaveCurrent();
    return !m_dirty;
}

void CNotesView::NewNote()
{
    if (!SaveIfDirty())
        return;
    m_list.SetItemState(-1, 0, LVIS_SELECTED);
    Note n;
    ShowNote(&n);
    m_status.SetWindowTextW(L"Ghi chú mới — nhập tiêu đề rồi nội dung.");
    m_title.SetFocus();
}

void CNotesView::DeleteCurrent()
{
    if (!m_hasCurrent)
        return;
    if (m_current.id == 0) {   // ghi chú mới chưa lưu
        m_dirty = false;
        FillList(0);
        return;
    }
    const std::wstring msg = L"Xóa ghi chú \"" + m_current.title + L"\"?";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    const int64_t id = m_current.id;
    m_dirty = false;
    m_repo.Core().Ui().RunGuarded(L"xóa ghi chú", [&] { m_repo.Delete(id); });
    m_hasCurrent = false;
    FillList(0);
}

int64_t CNotesView::SelectedId() const
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel >= 0 ? static_cast<int64_t>(m_list.GetItemData(sel)) : 0;
}

void CNotesView::OnCommandRange(UINT id)
{
    switch (id) {
    case ID_NOTES_NEW:    NewNote(); break;
    case ID_NOTES_SAVE:   SaveCurrent(); break;
    case ID_NOTES_DELETE: DeleteCurrent(); break;
    case ID_NOTES_HISTORY:
        if (m_hasCurrent && m_current.id) {
            one::ChangeQuery q;
            q.moduleId = kModuleId;
            q.entityType = L"note";
            q.entityUid = m_current.uid;
            m_repo.Core().Ui().ShowHistory(L"Lịch sử — " + m_current.title, q,
                                           [](const one::ChangeEntry&) { return std::wstring(L"Ghi chú"); });
        }
        break;
    default: break;
    }
}

void CNotesView::OnSearchChange()
{
    if (!SaveIfDirty())
        return;
    FillList(m_hasCurrent ? m_current.id : 0);
}

void CNotesView::OnEditChange()
{
    if (!m_filling && m_hasCurrent && !m_dirty)
        SetDirty(true);
}

void CNotesView::OnPinnedClick()
{
    OnEditChange();
}

void CNotesView::OnColorChange()
{
    OnEditChange();
}

void CNotesView::OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_filling || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED) || (nm->uOldState & LVIS_SELECTED))
        return;
    const int64_t id = static_cast<int64_t>(m_list.GetItemData(nm->iItem));
    if (m_hasCurrent && m_current.id == id)
        return;
    if (m_dirty) {
        SaveCurrent();   // FillList chọn lại đúng dòng vừa bấm ở lần sau
        if (m_dirty)
            return;
        FillList(id);
        return;
    }
    for (const auto& n : m_notes)
        if (n.id == id)
            ShowNote(&n);
}

void CNotesView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        const size_t row = cd->nmcd.dwItemSpec;
        if (row < m_notes.size() && m_notes[row].color && !(m_list.GetItemState(static_cast<int>(row), LVIS_SELECTED)))
            cd->clrTextBk = one::RgbIntToColorRef(*m_notes[row].color);
    }
}

BOOL CNotesView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == 'S' && (::GetKeyState(VK_CONTROL) & 0x8000)) {
        SaveCurrent();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CNotesView::Layout()
{
    if (!m_list.GetSafeHwnd())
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
    int y = m_headerH;
    for (auto& b : m_buttons) {
        CString t;
        b->GetWindowTextW(t);
        const int w = dc.GetTextExtent(t).cx + 24;
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }
    y += btnH + 8;
    const int listW = (std::min)(kListW, rc.Width() / 2);
    m_search.MoveWindow(kPad, y, listW, btnH);
    m_list.MoveWindow(kPad, y + btnH + 6, listW, (std::max)(10, static_cast<int>(rc.bottom) - kPad - (y + btnH + 6)));
    m_list.SetColumnWidth(0, listW - 100);

    const int ex = kPad + listW + kPad;
    const int ew = (std::max)(100, static_cast<int>(rc.right) - kPad - ex);
    const int titleH = btnH + 8;
    m_title.MoveWindow(ex, y, ew, titleH);
    int y2 = y + titleH + 6;
    m_pinned.MoveWindow(ex, y2, 160, btnH);
    m_color.MoveWindow(ex + 170, y2, 150, 300);
    m_status.MoveWindow(ex + 330, y2 + 4, (std::max)(10, ew - 330), btnH);
    y2 += btnH + 6;
    m_body.MoveWindow(ex, y2, ew, (std::max)(10, static_cast<int>(rc.bottom) - kPad - y2));
    dc.SelectObject(old);
}

void CNotesView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CNotesView::OnPaint()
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
    dc.TextOutW(kPad + 4, 6, L"Ghi chú");
    dc.SelectObject(old);
}

HBRUSH CNotesView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(pWnd == &m_status ? kMuted : kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace notes
