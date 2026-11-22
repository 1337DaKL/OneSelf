#pragma once
// Tab Ghi chú: danh sách (tìm kiếm) bên trái, soạn thảo bên phải. Tự lưu khi chuyển ghi chú / đóng tab.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Notes/NotesRepository.h"

namespace notes {

class CNotesView : public CWnd, public one::IModuleView {
public:
    explicit CNotesView(NotesRepository& repo);
    ~CNotesView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Ghi chú"; }
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    bool         CanClose() override { return SaveIfDirty(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"ghi-chu");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnSearchChange();
    afx_msg void OnEditChange();
    afx_msg void OnPinnedClick();
    afx_msg void OnColorChange();
    afx_msg void OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void FillList(int64_t selectId);
    void ShowNote(const Note* n);
    bool SaveIfDirty();
    void SaveCurrent();
    void NewNote();
    void DeleteCurrent();
    void SetDirty(bool dirty);
    int64_t SelectedId() const;

    NotesRepository&                      m_repo;
    std::vector<Note>                     m_notes;
    Note                                  m_current;    // id == 0 và !m_hasCurrent: chưa chọn gì
    bool                                  m_hasCurrent = false;
    bool                                  m_dirty = false;
    bool                                  m_filling = false;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CEdit                                 m_search, m_title, m_body;
    CButton                               m_pinned;
    CComboBox                             m_color;
    CStatic                               m_status;
    CListCtrl                             m_list;
    CFont                                 m_titleFont;
    one::ListCtrlTable                    m_exportTable;
    int                                   m_headerH = 0;
    one::Subscription                     m_sub;
};

} // namespace notes
