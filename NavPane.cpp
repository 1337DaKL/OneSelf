#include "pch.h"
#include "NavPane.h"
#include "Resource.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

BEGIN_MESSAGE_MAP(CNavPane, CDockablePane)
    ON_WM_CREATE()
    ON_WM_SIZE()
    ON_WM_SETFOCUS()
    ON_NOTIFY(NM_CLICK, IDC_NAV_TREE, &CNavPane::OnTreeClick)
    ON_NOTIFY(TVN_KEYDOWN, IDC_NAV_TREE, &CNavPane::OnTreeKeyDown)
    ON_NOTIFY(TVN_ITEMEXPANDED, IDC_NAV_TREE, &CNavPane::OnItemExpanded)
END_MESSAGE_MAP()

int CNavPane::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CDockablePane::OnCreate(lpCreateStruct) == -1)
        return -1;

    const DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_SHOWSELALWAYS |
                        TVS_FULLROWSELECT | TVS_TRACKSELECT | TVS_LINESATROOT;
    if (!m_tree.Create(style, CRect(0, 0, 0, 0), this, IDC_NAV_TREE))
        return -1;
    {
        LOGFONTW lf{};
        ::SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(lf), &lf, 0);   // font giao diện chuẩn của Windows, hỗ trợ tiếng Việt
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        m_font.CreateFontIndirectW(&lf);
        m_tree.SetFont(&m_font);
    }
    m_tree.SetItemHeight(static_cast<SHORT>(m_tree.GetItemHeight() + 6));
    return 0;
}

void CNavPane::OnSize(UINT nType, int cx, int cy)
{
    CDockablePane::OnSize(nType, cx, cy);
    if (m_tree.GetSafeHwnd())
        m_tree.SetWindowPos(nullptr, 0, 0, cx, cy, SWP_NOACTIVATE | SWP_NOZORDER);
}

void CNavPane::OnSetFocus(CWnd* pOldWnd)
{
    CDockablePane::OnSetFocus(pOldWnd);
    if (m_tree.GetSafeHwnd())
        m_tree.SetFocus();
}

HTREEITEM CNavPane::AddNode(HTREEITEM parent, const std::wstring& text, int image,
                            const std::wstring& moduleId, const std::wstring& navKey)
{
    HTREEITEM item = m_tree.InsertItem(text.c_str(), image, image, parent);
    auto data = std::make_unique<NodeData>(NodeData{ moduleId, navKey });
    m_tree.SetItemData(item, reinterpret_cast<DWORD_PTR>(data.get()));
    m_nodes.push_back(std::move(data));
    return item;
}

void CNavPane::AddChildren(HTREEITEM parent, const std::vector<one::NavNode>& nodes, int image,
                           const std::wstring& moduleId)
{
    for (const auto& n : nodes) {
        HTREEITEM item = AddNode(parent, n.text, image, moduleId, n.key);
        AddChildren(item, n.children, image, moduleId);
    }
}

void CNavPane::Rebuild(one::CoreHost& core)
{
    m_tree.SetRedraw(FALSE);
    m_tree.DeleteAllItems();
    m_nodes.clear();

    if (m_images.GetSafeHandle())
        m_images.DeleteImageList();
    m_images.Create(16, 16, ILC_COLOR32 | ILC_MASK, 8, 8);
    if (HICON app = static_cast<HICON>(::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDR_MAINFRAME),
                                                     IMAGE_ICON, 16, 16, 0))) {
        m_images.Add(app);
        ::DestroyIcon(app);
    }
    m_tree.SetImageList(&m_images, TVSIL_NORMAL);

    // Ghi nhớ nhóm nào đang xổ ra trước khi dựng lại (mặc định thu gọn).
    HTREEITEM home = AddNode(TVI_ROOT, L"Tổng quan", 0, one::kCoreModuleId, L"dashboard");

    // Module đứng riêng ngay dưới "Tổng quan", rồi tới các nhóm (thu gọn). Trong nhóm giữ thứ tự module do người dùng đặt.
    struct Group {
        const wchar_t*               title;
        std::vector<const wchar_t*>  ids;
    };
    static const std::vector<const wchar_t*> kTop = { L"summary" };
    static const std::vector<Group> kGroups = {
        { L"Kế hoạch & công việc", { L"checklist", L"planner", L"calendar" } },
        { L"Tài chính", { L"finance", L"budget", L"savings", L"debts" } },
        { L"Học tập", { L"study" } },
        { L"Ghi chép & nội tâm", { L"journal", L"notes", L"letters", L"dailyq", L"vault" } },
    };
    auto inList = [](const std::vector<const wchar_t*>& v, const std::wstring& id) {
        for (const wchar_t* x : v)
            if (id == x)
                return true;
        return false;
    };
    auto addModule = [&](one::ModuleEntry* e, HTREEITEM parent) {
        const int image = e->icon16 ? m_images.Add(e->icon16) : 0;
        HTREEITEM item = AddNode(parent, e->displayName, image, e->id, L"");
        try {
            AddChildren(item, e->module->GetNavNodes(), image, e->id);
        } catch (const std::exception& ex) {
            core.Log().Error(L"Module '" + e->id + L"' lỗi khi lấy nút điều hướng: " + one::WhatW(ex));
        }
        m_tree.Expand(item, TVE_EXPAND);
    };
    const auto active = core.Modules().Active();
    std::set<one::ModuleEntry*> placed;
    for (one::ModuleEntry* e : active) {
        if (inList(kTop, e->id)) {
            addModule(e, TVI_ROOT);
            placed.insert(e);
        }
    }
    auto addGroup = [&](const std::wstring& title, const std::vector<one::ModuleEntry*>& mods) {
        if (mods.empty())
            return;
        HTREEITEM g = AddNode(TVI_ROOT, title, 0, L"", L"");
        m_tree.SetItemState(g, TVIS_BOLD, TVIS_BOLD);
        for (one::ModuleEntry* e : mods) {
            addModule(e, g);
            placed.insert(e);
        }
        if (m_openGroups.count(title))
            m_tree.Expand(g, TVE_EXPAND);
    };
    for (const auto& g : kGroups) {
        std::vector<one::ModuleEntry*> mods;
        for (const wchar_t* id : g.ids)   // thứ tự trong nhóm theo danh sách này: Thu-Chi, Chia tiêu dùng, Tiết kiệm, Công nợ...
            for (one::ModuleEntry* e : active)
                if (!placed.count(e) && e->id == id)
                    mods.push_back(e);
        addGroup(g.title, mods);
    }
    std::vector<one::ModuleEntry*> rest;
    for (one::ModuleEntry* e : active)
        if (!placed.count(e))
            rest.push_back(e);
    addGroup(L"Khác", rest);

    m_tree.SetFont(&m_font);   // gửi lại font để cây đo lại bề rộng mọi dòng (tránh chữ bị cắt)
    m_tree.SelectItem(home);
    m_tree.SetRedraw(TRUE);
    m_tree.Invalidate();
}

void CNavPane::OpenItem(HTREEITEM item)
{
    if (!item || !m_open)
        return;
    auto* data = reinterpret_cast<NodeData*>(m_tree.GetItemData(item));
    if (!data)
        return;
    if (data->moduleId.empty()) {   // nút nhóm: chỉ xổ ra / thu lại
        m_tree.Expand(item, TVE_TOGGLE);   // TVN_ITEMEXPANDED cập nhật m_openGroups
        return;
    }
    m_open(data->moduleId, data->navKey);
}

void CNavPane::OnTreeClick(NMHDR*, LRESULT* pResult)
{
    CPoint pt;
    ::GetCursorPos(&pt);
    m_tree.ScreenToClient(&pt);
    UINT flags = 0;
    HTREEITEM item = m_tree.HitTest(pt, &flags);
    if (item && (flags & TVHT_ONITEM)) {
        m_tree.SelectItem(item);
        OpenItem(item);
    }
    *pResult = 0;
}

void CNavPane::OnItemExpanded(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMTREEVIEWW*>(pNMHDR);
    auto* data = reinterpret_cast<NodeData*>(m_tree.GetItemData(nm->itemNew.hItem));
    if (!data || !data->moduleId.empty())
        return;   // chỉ quan tâm nút nhóm
    const std::wstring title = static_cast<const wchar_t*>(m_tree.GetItemText(nm->itemNew.hItem));
    if (nm->action == TVE_EXPAND)
        m_openGroups.insert(title);
    else if (nm->action == TVE_COLLAPSE)
        m_openGroups.erase(title);
}

void CNavPane::OnTreeKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* kd = reinterpret_cast<NMTVKEYDOWN*>(pNMHDR);
    if (kd->wVKey == VK_RETURN || kd->wVKey == VK_SPACE)
        OpenItem(m_tree.GetSelectedItem());
    *pResult = 0;
}
