#pragma once
// Màn hình Câu hỏi mỗi ngày: câu hỏi to, ô trả lời, chuỗi ngày, danh sách câu trả lời cũ.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/DailyQuestion/DailyQRepository.h"

namespace dailyq {

class CDailyQView : public CWnd, public one::IModuleView {
public:
    explicit CDailyQView(DailyQRepository& repo);
    ~CDailyQView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Câu hỏi mỗi ngày"; }
    void         Reload() override;
    bool         CanClose() override { return SaveIfDirty(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"cau-hoi-moi-ngay");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnSave();
    afx_msg void OnSkip();
    afx_msg void OnToday();
    afx_msg void OnEdit();
    afx_msg void OnStar();
    afx_msg void OnRemind();
    afx_msg void OnListChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListKey(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void LoadAnswers();
    void ShowQuestion();
    bool SaveIfDirty();
    void UpdateStreak();

    DailyQRepository&   m_repo;
    one::Date           m_day;
    std::vector<Answer> m_answers;
    std::wstring        m_question;
    bool                m_dirty = false;
    bool                m_busy = false;
    one::Subscription   m_sub;

    CStatic             m_head, m_text, m_streak;
    CEdit               m_answer;
    CButton             m_star, m_remind;
    CListCtrl           m_list;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont               m_font, m_read, m_big, m_title;
    one::ListCtrlTable  m_exportTable;
    int                 m_headerH = 0;
};

} // namespace dailyq
