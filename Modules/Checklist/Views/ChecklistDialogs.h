#pragma once
// Hộp thoại module Checklist: thêm/sửa việc, trang cài đặt nhắc nhở.

#include "Modules/Checklist/ChecklistRes.h"
#include "Modules/Checklist/Service/ChecklistService.h"

namespace checklist {

class CItemDlg : public CDialogEx {
public:
    CItemDlg(ChecklistService& svc, Item& item, CWnd* parent);
    enum { IDD = IDD_CL_ITEM };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnRepeatChange();
    DECLARE_MESSAGE_MAP()

private:
    void UpdateEnable();
    ChecklistService& m_svc;
    Item&             m_item;
};

class CChecklistSettingsPage : public CMFCPropertyPage {
public:
    explicit CChecklistSettingsPage(ChecklistService& svc);
    enum { IDD = IDD_CL_SETTINGS };

protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChange();
    afx_msg void OnTimeChange(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    ChecklistService& m_svc;
};

} // namespace checklist
