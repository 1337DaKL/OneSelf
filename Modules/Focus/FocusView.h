#pragma once
// Màn hình Tập trung: mạng xã hội hôm nay so với hạn mức, biểu đồ 14 ngày, danh sách ứng dụng / trang web đã dùng, cài đặt.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Focus/FocusRepository.h"
#include "Modules/Focus/FocusTracker.h"

namespace focus {

class CFocusView : public CWnd, public one::IModuleView {
public:
    CFocusView(FocusRepository& repo, FocusTracker& tracker);
    ~CFocusView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Tập trung"; }
    void         Reload() override;
    one::ITableSource* GetExportTable() override
    {
        m_exportTable.Set(&m_sites, L"trang-web-da-dung");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg void OnSave();
    afx_msg void OnRules();
    afx_msg void OnTest();
    afx_msg void OnClear();
    afx_msg void OnRange();
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void Layout();
    void Refresh();
    void FillLists();
    void LoadSettings();

    FocusRepository& m_repo;
    FocusTracker&    m_tracker;
    one::Subscription m_sub;

    CButton    m_enabled;
    CEdit      m_limit, m_repeat;
    CStatic    m_limitLabel, m_repeatLabel, m_rangeLabel;
    CComboBox  m_range;
    CListCtrl  m_apps, m_sites;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CFont      m_font, m_bold, m_title, m_big;
    one::ListCtrlTable m_exportTable;

    // dữ liệu vẽ tay
    int                    m_social = 0, m_totalToday = 0, m_limitSec = 1800;
    std::map<int64_t, int> m_days;   // 14 ngày gần nhất
    CRect                  m_panelRc;
    int                    m_headerH = 0;
};

} // namespace focus
