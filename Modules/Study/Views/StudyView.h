#pragma once
// Tab Học tập: trang Nhật ký (ghi nhanh, chuỗi ngày, lịch nhiệt, biểu đồ phút) và trang Kỳ thi & điểm.

#include <memory>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/IChartView.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Study/Service/StudyService.h"
#include "Modules/Study/Views/StudyTimer.h"

namespace study {

// Thống kê chuỗi ngày + lịch nhiệt 20 tuần (vẽ tay).
class CStatsPanel : public CWnd {
public:
    struct SubjectRow {
        std::wstring name;
        int64_t      color = 0;
        int          seconds = 0;
    };
    struct Data {
        StreakInfo              streak;
        int                     maxMissed = 1;
        int                     weekSeconds = 0;
        int                     monthSeconds = 0;
        std::map<int64_t, int>  heat;   // serial -> giây (20 tuần gần nhất)
        std::vector<SubjectRow> subjects;
        HourStats               hours;   // 90 ngày gần nhất
    };
    BOOL Create(CWnd* parent, UINT id);
    void SetData(Data d);
protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    DECLARE_MESSAGE_MAP()
private:
    Data m_data;
};

class CStudyView : public CWnd, public one::IModuleView {
public:
    CStudyView(StudyService& svc, StudyTimer& timer);
    ~CStudyView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Học tập"; }
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    BOOL         PreTranslateMessage(MSG* pMsg) override;
    one::ITableSource* GetExportTable() override
    {
        if (m_examsPage)
            m_exportTable.Set(&m_attempts, L"diem-thi");
        else
            m_exportTable.Set(&m_sessions, L"nhat-ky-hoc");
        return &m_exportTable;
    }

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnPageLog();
    afx_msg void OnPageExams();
    afx_msg void OnCommandRange(UINT id);
    afx_msg void OnExamChange();
    afx_msg void OnListDblClk(UINT id, NMHDR*, LRESULT* pResult);
    afx_msg void OnListChanged(UINT id, NMHDR*, LRESULT* pResult);
    afx_msg void OnListCustomDraw(UINT id, NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    CButton* AddButton(UINT id, const wchar_t* text, DWORD style = BS_PUSHBUTTON);
    void SetPage(bool exams);
    void Layout();
    void UpdateButtons();
    void FillLog();
    void FillExams();
    void FillQuickSubjects();
    std::optional<Exam> CurrentExam();
    int64_t SelectedId(CListCtrl& list);

    void QuickLog();
    void StartTimer();
    void EditSession();
    void DeleteSession();
    void EditExam(bool create);
    void DeleteExam();
    void EditAttempt(bool create);
    void DeleteAttempt();

    StudyService&                    m_svc;
    StudyTimer&                      m_timer;
    bool                             m_examsPage = false;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CDateTimeCtrl                    m_qDate;
    CComboBox                        m_qSubject, m_examCombo;
    CEdit                            m_qMinutes, m_qNote, m_tMinutes, m_qTime;
    CStatic                          m_qLabel, m_examInfo, m_tLabel, m_tStatus;
    CStatsPanel                      m_stats;
    std::unique_ptr<one::IChartView> m_logChart, m_examChart;
    CListCtrl                        m_sessions, m_attempts;
    one::ListCtrlTable               m_exportTable;
    std::vector<Exam>                m_exams;
    std::vector<int64_t>             m_lastSubjects;   // id theo thứ tự trong combo
    int                              m_headerH = 0;
    one::Subscription                m_sub;
};

} // namespace study
