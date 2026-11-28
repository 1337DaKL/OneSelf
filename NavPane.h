#pragma once
// Thanh điều hướng bên trái: "Tổng quan" + mỗi module đang bật + nút con của module.

#include <functional>
#include <set>
#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/ViewTypes.h"

namespace one { class CoreHost; }

class CNavPane : public CDockablePane {
public:
    using OpenHandler = std::function<void(const std::wstring& moduleId, const std::wstring& navKey)>;

    void SetOpenHandler(OpenHandler handler) { m_open = std::move(handler); }
    void Rebuild(one::CoreHost& core);

protected:
    afx_msg int  OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnTreeClick(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnTreeKeyDown(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnItemExpanded(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    struct NodeData {
        std::wstring moduleId;
        std::wstring navKey;
    };
    HTREEITEM AddNode(HTREEITEM parent, const std::wstring& text, int image,
                      const std::wstring& moduleId, const std::wstring& navKey);
    void AddChildren(HTREEITEM parent, const std::vector<one::NavNode>& nodes, int image,
                     const std::wstring& moduleId);
    void OpenItem(HTREEITEM item);

    CTreeCtrl                              m_tree;
    CImageList                             m_images;
    CFont                                  m_font;   // bản sao riêng: font toàn cục của MFC có thể bị tạo lại và làm cây vẽ chữ sai
    std::vector<std::unique_ptr<NodeData>> m_nodes;
    OpenHandler                            m_open;
    std::set<std::wstring>                 m_openGroups;   // nhóm đang xổ ra (mặc định thu gọn)
};
