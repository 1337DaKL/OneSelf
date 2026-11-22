#pragma once
// Các hộp thoại của module Kế hoạch.

#include <memory>
#include <optional>
#include <vector>
#include "Modules/Planner/PlannerRes.h"
#include "Modules/Planner/Model/PlannerTypes.h"
#include "Modules/Planner/Service/PlannerService.h"

namespace planner {

// Bộ ba control: checkbox "có ngày" + chọn ngày + độ chính xác.
class DateField {
public:
    void Attach(CWnd* dlg, UINT checkId, UINT pickerId, UINT precisionId);
    void Load(const DateValue& v);
    DateValue Read() const;
    void UpdateState();            // bật/tắt theo checkbox, đổi định dạng theo độ chính xác
    void Enable(bool enable);      // dùng khi loại mục không cho phép ngày bắt đầu
private:
    CButton*       m_check = nullptr;
    CDateTimeCtrl* m_picker = nullptr;
    CComboBox*     m_prec = nullptr;
    bool           m_enabled = true;
};

class CItemEditDlg : public CDialogEx {
public:
    // Thêm mới: item.id == 0 (planId, parentId đã đặt). Sửa: item lấy từ DB.
    CItemEditDlg(const Catalog& catalog, PlanItem& item, const std::wstring& parentInfo, CWnd* parent);
    enum { IDD = IDD_PLANNER_ITEM };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnDateToggle();
    afx_msg void OnKindChange();
    afx_msg void OnProgressToggle();
    DECLARE_MESSAGE_MAP()

private:
    const Catalog& m_cat;
    PlanItem&      m_item;
    std::wstring   m_parentInfo;
    DateField      m_start, m_due;
    CCheckListBox  m_tags;
};

class CPlanEditDlg : public CDialogEx {
public:
    CPlanEditDlg(Plan& plan, CWnd* parent);
    enum { IDD = IDD_PLANNER_PLAN };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnDateToggle();
    DECLARE_MESSAGE_MAP()
private:
    Plan&     m_plan;
    DateField m_start, m_end;
};

class CArchivePlanDlg : public CDialogEx {
public:
    CArchivePlanDlg(const Plan& plan, CWnd* parent);
    enum { IDD = IDD_PLANNER_ARCHIVE };
    std::wstring newTitle, note;
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
private:
    const Plan& m_plan;
};

class CShiftDatesDlg : public CDialogEx {
public:
    CShiftDatesDlg(PlannerService& service, const PlanItem& root, CWnd* parent);
    enum { IDD = IDD_PLANNER_SHIFT };
    int  months = 1;
    bool shiftStart = true;
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnChange();
    DECLARE_MESSAGE_MAP()
private:
    bool ReadInputs(bool quiet);
    void RefreshPreview();

    PlannerService& m_service;
    const PlanItem& m_root;
    CListCtrl       m_preview;
    bool            m_ready = false;
};

// Chọn một mục trong các kế hoạch đang dùng (IEntityProvider::PickEntity).
class CItemPickerDlg : public CDialogEx {
public:
    CItemPickerDlg(PlannerService& service, CWnd* parent);
    enum { IDD = IDD_PLANNER_PICK };
    std::wstring selectedUid;
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnFilter();
    afx_msg void OnDblClk(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()
private:
    struct Row {
        std::wstring uid, text, plan, due;
    };
    void Fill();
    PlannerService&  m_service;
    CListCtrl        m_list;
    std::vector<Row> m_rows;
};

class CPlannerSettingsPage : public CMFCPropertyPage {
public:
    explicit CPlannerSettingsPage(PlannerService& service);
    enum { IDD = IDD_PLANNER_SETTINGS };
protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChange();
    DECLARE_MESSAGE_MAP()
private:
    PlannerService& m_service;
};

} // namespace planner
