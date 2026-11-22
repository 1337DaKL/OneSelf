#pragma once
// Tab Ăn uống: sinh thực đơn 3 bữa theo ngân sách, đổi món, đánh dấu đã ăn, biểu đồ chi phí theo ngày.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/IChartView.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Meals/MealsService.h"

namespace meals {

class CMealsView : public CWnd, public one::IModuleView {
public:
    explicit CMealsView(MealsService& svc);
    ~CMealsView() override;

    BOOL CreateView(CWnd* parent);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Ăn uống"; }
    void         Reload() override;
    one::ITableSource* GetExportTable() override
    {
        m_export.Set(&m_list, L"thuc-don");
        return &m_export;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnRangeChange(NMHDR*, LRESULT* pResult);
    afx_msg void OnDishPick();
    afx_msg void OnListChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListDblClk(NMHDR*, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void     Layout();
    void     FillDishes();
    void     UpdateButtons();
    int64_t  SelectedMeal() const;
    Date     From() const;
    Date     To() const;

    MealsService&                         m_svc;
    std::vector<PlannedMeal>              m_meals;
    std::vector<Dish>                     m_dishes;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<std::unique_ptr<CStatic>> m_labels;
    CDateTimeCtrl                         m_from, m_to;
    CEdit                                 m_budget;
    CComboBox                             m_dish;
    CListCtrl                             m_list;
    CStatic                               m_info;
    std::unique_ptr<one::IChartView>      m_chart;
    one::ListCtrlTable                    m_export;
    int                                   m_headerH = 0;
    bool                                  m_filling = false;
    one::Subscription                     m_sub;
};

} // namespace meals
