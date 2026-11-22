#pragma once
// Tab Kho mật khẩu: màn hình khóa (tạo / nhập mật khẩu chủ) và màn hình quản lý mục khi đã mở.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Modules/Vault/VaultStore.h"

namespace vault {

class CVaultView : public CWnd, public one::IModuleView {
public:
    explicit CVaultView(VaultStore& store);
    ~CVaultView() override;

    BOOL CreateView(CWnd* parent);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Kho mật khẩu"; }
    void         Reload() override;
    bool         CanClose() override;
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    // Không cho xuất CSV (dữ liệu nhạy cảm).
    one::ITableSource* GetExportTable() override { return nullptr; }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg void OnUnlock();
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnSearch();
    afx_msg void OnEdit();
    afx_msg void OnShowPass();
    afx_msg void OnListChanged(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text);
    CEdit&   MakeEdit(CEdit& e, UINT id, DWORD style = ES_AUTOHSCROLL);
    void     ShowMode();
    void     Layout();
    void     FillList(int64_t selectId);
    void     ShowEntry(const VaultEntry* e);
    bool     SaveIfDirty(bool ask);
    void     SaveCurrent();
    void     LockNow(const wchar_t* reason);
    void     CopyToClipboard(const std::wstring& text, const wchar_t* what);
    void     UpdateStrength();
    void     WipeEntries();

    VaultStore&                           m_store;
    std::vector<VaultEntry>               m_entries;
    VaultEntry                            m_current;
    bool                                  m_hasCurrent = false, m_dirty = false, m_filling = false;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CEdit                                 m_pw, m_pw2, m_search, m_title, m_user, m_pass, m_url, m_cat, m_note;
    CButton                               m_unlock, m_show;
    CStatic                               m_lockInfo, m_strength;
    std::vector<std::unique_ptr<CStatic>> m_labels;
    CListCtrl                             m_list;
    ULONGLONG                             m_lastActivity = 0;
    DWORD                                 m_clipSeq = 0;
    int                                   m_headerH = 0;
    one::Subscription                     m_sub;
};

} // namespace vault
