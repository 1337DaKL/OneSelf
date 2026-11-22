#pragma once
// Tab Lịch: lưới tháng (dương + âm lịch, đánh dấu ngày đặc biệt), danh sách sắp tới, thêm/sửa ngày đặc biệt.

#include <functional>
#include <map>
#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Modules/Calendar/CalendarRes.h"
#include "Modules/Calendar/CalendarService.h"

namespace calendar {

class CMonthGrid : public CWnd {
public:
    std::function<void(const Date&)> onSelect, onActivate;
    BOOL Create(CWnd* parent, UINT id);
    void SetMonth(int year, int month, std::map<int64_t, std::vector<Occurrence>> events, const Date& selected);
    Date Selected() const { return m_selected; }

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnLButtonDown(UINT, CPoint pt);
    afx_msg void OnLButtonDblClk(UINT, CPoint pt);
    afx_msg void OnSize(UINT, int, int) { Invalidate(); }
    DECLARE_MESSAGE_MAP()

private:
    Date  FirstCell() const;
    bool  HitDay(CPoint pt, Date& out) const;
    int   m_year = 2026, m_month = 1;
    Date  m_selected;
    std::map<int64_t, std::vector<Occurrence>> m_events;
};

class CEventDlg : public CDialogEx {
public:
    CEventDlg(CalendarService& svc, SpecialDay& e, CWnd* parent);
    enum { IDD = IDD_CAL_EVENT };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnKind();
    afx_msg void OnDateChange(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    void FillLunarFromDate();
    CalendarService& m_svc;
    SpecialDay&      m_e;
};

class CCalendarView : public CWnd, public one::IModuleView {
public:
    explicit CCalendarView(CalendarService& svc);
    ~CCalendarView() override;
    BOOL CreateView(CWnd* parent);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Lịch"; }
    void         Reload() override;

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnUpcomingDblClk(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    void Layout();
    void ShowDay(const Date& d);
    void Edit(int64_t id, const Date& on);
    int64_t SelectedEvent() const;

    CalendarService&                      m_svc;
    int                                   m_year, m_month;
    Date                                  m_selected;
    CMonthGrid                            m_grid;
    CListCtrl                             m_upcoming;
    CStatic                               m_dayInfo;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<Occurrence>               m_upcomingRows;
    std::vector<Occurrence>               m_dayRows;
    int                                   m_headerH = 0;
    one::Subscription                     m_sub;
};

} // namespace calendar
