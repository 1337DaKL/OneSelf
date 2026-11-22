#pragma once
// Hộp thoại sửa danh mục dùng chung (IUiServices::EditLookup).

#include <memory>
#include <string>
#include <vector>
#include "Resource.h"
#include "Core/Sdk/Lookup.h"
#include "Core/Sdk/IDatabase.h"

namespace one { class CoreHost; }

// Form một dòng: tạo control động theo LookupDescriptor::columns.
class CLookupItemDlg : public CDialogEx {
public:
    CLookupItemDlg(const one::LookupDescriptor& d, std::vector<std::wstring>& values, bool isNew, CWnd* parent);
    enum { IDD = IDD_LOOKUP_ITEM };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;

private:
    const one::LookupDescriptor&         m_desc;
    std::vector<std::wstring>&           m_values;
    bool                                 m_isNew;
    std::vector<std::unique_ptr<CWnd>>   m_labels;
    std::vector<std::unique_ptr<CWnd>>   m_inputs;
};

class CLookupEditorDlg : public CDialogEx {
public:
    CLookupEditorDlg(one::CoreHost& core, const one::LookupDescriptor& d, CWnd* parent);
    enum { IDD = IDD_LOOKUP_EDITOR };
    bool Changed() const { return m_changed; }

protected:
    BOOL OnInitDialog() override;
    void DoDataExchange(CDataExchange* pDX) override;
    afx_msg void OnAdd();
    afx_msg void OnEdit();
    afx_msg void OnDelete();
    afx_msg void OnUp();
    afx_msg void OnDown();
    afx_msg void OnDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    struct Row {
        int64_t                   id = 0;
        std::wstring              uid;
        std::vector<std::wstring> values;
    };

    void Load();
    void Fill(int select);
    void UpdateButtons();
    int  Selected() const;
    void Move(int delta);
    void BindValues(one::IStatement& st, int firstIndex, const std::vector<std::wstring>& values);
    std::wstring Display(size_t col, const std::wstring& value) const;
    void AfterChange(const std::wstring& actionDesc);

    one::CoreHost&               m_core;
    const one::LookupDescriptor& m_desc;
    CListCtrl                    m_list;
    std::vector<Row>             m_rows;
    std::vector<size_t>          m_listCols;   // cột descriptor hiển thị trong danh sách
    bool                         m_changed = false;
};
