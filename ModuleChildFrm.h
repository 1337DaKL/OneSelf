#pragma once
// Khung tab MDI dùng chung cho mọi view (của lõi hoặc module). Không dùng Doc/View:
// khung sở hữu một IModuleView và chuyển lệnh menu/phím tắt cho cửa sổ của view.

#include <functional>
#include <memory>
#include <string>
#include "Core/Sdk/IModuleView.h"

class CModuleChildFrame : public CMDIChildWndEx {
    DECLARE_DYNAMIC(CModuleChildFrame)
public:
    CModuleChildFrame(std::wstring moduleId, std::wstring navKey, HICON icon);
    ~CModuleChildFrame() override;

    void AttachView(std::unique_ptr<one::IModuleView> view);
    one::IModuleView* View() const { return m_view.get(); }
    // Đặt lại tiêu đề tab theo view (MFC cập nhật thanh tab khi tiêu đề đổi).
    void RefreshTitle();

    const std::wstring& ModuleId() const { return m_moduleId; }
    const std::wstring& NavKey() const { return m_navKey; }
    std::wstring Key() const { return MakeKey(m_moduleId, m_navKey); }
    static std::wstring MakeKey(const std::wstring& moduleId, const std::wstring& navKey)
    {
        return moduleId + L"|" + navKey;
    }

    bool QueryClose();   // hỏi view (CanClose) trước khi đóng

    std::function<void(CModuleChildFrame*)> onActivated;
    std::function<void(CModuleChildFrame*)> onDestroyed;

    BOOL OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo) override;
    HICON GetFrameIcon() const override { return m_icon; }

protected:
    afx_msg void OnClose();
    afx_msg void OnDestroy();
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnMDIActivate(BOOL bActivate, CWnd* pActivateWnd, CWnd* pDeactivateWnd);
    DECLARE_MESSAGE_MAP()

private:
    std::wstring                      m_moduleId;
    std::wstring                      m_navKey;
    HICON                             m_icon;
    std::unique_ptr<one::IModuleView> m_view;
};
