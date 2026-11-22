#pragma once
// Màn hình module Thư gửi chính mình, ba tab:
//   Thư – viết, niêm phong, mở thư vào đúng ngày; Nhìn lại một năm – báo cáo, chỉ hiện vào đêm 29-30/12.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Letters/LettersRepository.h"

namespace letters {

class CLettersView : public CWnd, public one::IModuleView {
public:
    explicit CLettersView(LettersRepository& repo);
    ~CLettersView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Thư gửi chính mình"; }
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    bool         CanClose() override { return SaveAll(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override;

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnTabLetters() { SetTab(0); }
    afx_msg void OnTabYear() { SetTab(1); }
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg void OnNew();
    afx_msg void OnSaveDraft();
    afx_msg void OnSeal();
    afx_msg void OnOpenLetter();
    afx_msg void OnDeleteLetter();
    afx_msg void OnLetterEdit();
    afx_msg void OnLetterDate(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLetterChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLetterCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnYearChange();
    afx_msg void OnYearCopy();
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    CStatic* AddLabel(CStatic& s, UINT id, const wchar_t* text);
    void CreateChildren();
    void Layout();
    void SetTab(int tab);
    bool SaveAll();

    // ---- Thư
    void LoadLetters(const std::wstring& selectUid = {});
    void FillLetterList();
    void ShowLetter();
    bool SaveLetterIfDirty();
    void UpdateLetterButtons();
    const Letter* SelectedLetterInList() const;

    // ---- Năm
    void FillYears();
    void UpdateYearTab();     // chỉ hiện tab vào đêm 29-30/12
    std::wstring BuildYearReport(int year);

    LettersRepository&  m_repo;
    int                 m_tab = 0;
    bool                m_selfBusy = false;     // đang tự cập nhật control: bỏ qua thông báo thay đổi
    one::Subscription   m_sub;

    // Tab Thư
    std::vector<Letter> m_letters;
    Letter              m_cur;                  // thư đang hiển thị (id == 0: thư mới chưa lưu)
    bool                m_hasCur = false;
    bool                m_letterDirty = false;
    CListCtrl           m_lList;
    CStatic             m_lInfo, m_lblTitle, m_lblDate, m_lblBody, m_lblReflect;
    CEdit               m_lTitle, m_lBody, m_lReflect;
    CDateTimeCtrl       m_lDate;

    // Tab Năm
    CStatic             m_yLabel;
    CComboBox           m_yYear;
    CEdit               m_yReport;

    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<CWnd*>  m_tabWnds[2];
    CFont               m_font, m_read, m_big, m_title, m_mono;   // m_read: cỡ chữ đọc thư
    one::ListCtrlTable  m_exportTable;
    int                 m_headerH = 0;
};

} // namespace letters
