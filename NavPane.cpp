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
END_MESSAGE_MAP()

int CNavPane::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CDockablePane::OnCreate(lpCreateStruct) == -1)
        return -1;

    const DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_SHOWSELALWAYS |
                        TVS_FULLROWSELECT | TVS_TRACKSELECT;
    if (!m_tree.Create(style, CRect(0, 0, 0, 0), this, IDC_NAV_TREE))
        return -1;
    m_tree.SetFont(&GetGlobalData()->fontRegular);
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

    HTREEITEM home = AddNode(TVI_ROOT, L"Tổng quan", 0, one::kCoreModuleId, L"dashboard");

    for (one::ModuleEntry* e : core.Modules().Active()) {
        const int image = e->icon16 ? m_images.Add(e->icon16) : 0;
        HTREEITEM item = AddNode(TVI_ROOT, e->displayName, image, e->id, L"");
        try {
            AddChildren(item, e->module->GetNavNodes(), image, e->id);
        } catch (const std::exception& ex) {
            core.Log().Error(L"Module '" + e->id + L"' lỗi khi lấy nút điều hướng: " + one::WhatW(ex));
        }
        m_tree.Expand(item, TVE_EXPAND);
    }

    m_tree.SelectItem(home);
    m_tree.SetRedraw(TRUE);
    m_tree.Invalidate();
}

void CNavPane::OpenItem(HTREEITEM item)
{
    if (!item || !m_open)
        return;
    auto* data = reinterpret_cast<NodeData*>(m_tree.GetItemData(item));
    if (data)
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

void CNavPane::OnTreeKeyDown(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* kd = reinterpret_cast<NMTVKEYDOWN*>(pNMHDR);
    if (kd->wVKey == VK_RETURN || kd->wVKey == VK_SPACE)
        OpenItem(m_tree.GetSelectedItem());
    *pResult = 0;
}
