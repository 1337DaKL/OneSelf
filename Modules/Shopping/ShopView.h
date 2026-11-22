#pragma once
// Màn hình Mua sắm: ô thêm nhanh, bộ lọc (trạng thái / danh mục / mức cần thiết / tìm), danh sách có tích "đã mua".

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Shopping/ShopRepository.h"

namespace shopping {

class CShopView : public CWnd, public one::IModuleView {
public:
    explicit CShopView(ShopRepository& repo);
    ~CShopView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Mua sắm"; }
    void         Reload() override { LoadCombos(); Refresh(); }
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_list, L"mua-sam");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnAdd();
    afx_msg void OnEdit();
    afx_msg void OnDelete();
    afx_msg void OnToggle();
    afx_msg void OnClearBought();
    afx_msg void OnCategories();
    afx_msg void OnFilterChanged();
    afx_msg void OnQuickCategory();
    afx_msg void OnSearchChanged();
    afx_msg void OnListChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnDeferredRefresh(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void LoadCombos();
    void Refresh();
    void UpdateQuickPriority();
    int64_t SelectedId();
    int64_t QuickCategoryId();
    Filter CurrentFilter();

    ShopRepository&   m_repo;
    one::Subscription m_sub;
    std::vector<Category> m_cats;
    std::vector<ItemRow>  m_rows;
    bool              m_filling = false;

    CEdit      m_name, m_qty, m_price, m_search;
    CComboBox  m_cat, m_prio, m_nec, m_fStatus, m_fCat, m_fNec;
    CStatic    m_l1, m_l2, m_l3, m_summary;
    CListCtrl  m_list;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont      m_font, m_bold, m_title;
    one::ListCtrlTable m_exportTable;
    int        m_headerH = 0;
};

} // namespace shopping
