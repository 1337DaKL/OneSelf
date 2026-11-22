#pragma once
// Hộp thoại module Học tập.

#include <memory>
#include <vector>
#include "Modules/Study/StudyRes.h"
#include "Modules/Study/Service/StudyService.h"

namespace study {

void SetDtpDate(CWnd* dtp, const Date& d);
Date GetDtpDate(CWnd* dtp);
void FillSubjectCombo(CComboBox& c, const std::vector<Subject>& subjects, std::optional<int64_t> select,
                      const wchar_t* noneText = nullptr);
std::optional<int64_t> SubjectComboId(const CComboBox& c);

class CSessionDlg : public CDialogEx {
public:
    CSessionDlg(StudyService& svc, Session& s, CWnd* parent);
    enum { IDD = IDD_ST_SESSION };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
private:
    StudyService& m_svc;
    Session&      m_s;
    CComboBox     m_subject;
};

class CExamDlg : public CDialogEx {
public:
    CExamDlg(StudyService& svc, Exam& e, CWnd* parent);
    enum { IDD = IDD_ST_EXAM };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnSkillAdd();
    afx_msg void OnSkillDel();
    afx_msg void OnSkillSelect(NMHDR*, LRESULT* pResult);
    afx_msg void OnDateToggle();
    DECLARE_MESSAGE_MAP()
private:
    void FillSkills();
    StudyService& m_svc;
    Exam&         m_exam;
    Exam          m_work;
    CComboBox     m_subject, m_mode;
    CListCtrl     m_skills;
};

class CAttemptDlg : public CDialogEx {
public:
    CAttemptDlg(StudyService& svc, const Exam& exam, Attempt& a, CWnd* parent);
    enum { IDD = IDD_ST_ATTEMPT };
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnScoreChange(UINT id);
    DECLARE_MESSAGE_MAP()
private:
    bool Collect(Attempt& out, bool quiet);
    StudyService&                       m_svc;
    const Exam&                         m_exam;
    Attempt&                            m_a;
    CComboBox                           m_kind;
    std::vector<std::unique_ptr<CWnd>>  m_dyn;   // nhãn + ô điểm tạo động
};

class CStudySettingsPage : public CMFCPropertyPage {
public:
    explicit CStudySettingsPage(StudyService& svc);
    enum { IDD = IDD_ST_SETTINGS };
protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChange();
    afx_msg void OnTimeChange(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()
private:
    StudyService& m_svc;
};

} // namespace study
