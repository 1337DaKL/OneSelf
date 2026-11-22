#include "pch.h"
#include "Modules/Study/Views/StudyDialogs.h"
#include "Core/Sdk/Errors.h"

namespace study {

namespace {

std::wstring Text(CWnd* dlg, UINT id)
{
    CString s;
    dlg->GetDlgItemTextW(id, s);
    s.Trim();
    return s.GetString();
}

bool TrySave(const wchar_t* action, const std::function<void()>& fn)
{
    try {
        fn();
        return true;
    } catch (const std::exception& e) {
        AfxMessageBox((std::wstring(L"Không thể ") + action + L".\n\n" + one::WhatW(e)).c_str(), MB_ICONWARNING);
    }
    return false;
}

// Đọc số thực từ ô; required=false và rỗng -> nullopt, trả true.
bool ReadNumber(CWnd* dlg, UINT id, const wchar_t* label, bool required, std::optional<double>& out)
{
    const std::wstring t = Text(dlg, id);
    out.reset();
    if (t.empty()) {
        if (!required)
            return true;
        AfxMessageBox((std::wstring(L"Vui lòng nhập ") + label + L".").c_str(), MB_ICONWARNING);
        dlg->GetDlgItem(id)->SetFocus();
        return false;
    }
    out = ParseScore(t);
    if (!out) {
        AfxMessageBox((std::wstring(label) + L": cần một số (ví dụ 6.5 hoặc 6,5).").c_str(), MB_ICONWARNING);
        dlg->GetDlgItem(id)->SetFocus();
        return false;
    }
    return true;
}

} // namespace

void SetDtpDate(CWnd* dtp, const Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    static_cast<CDateTimeCtrl*>(dtp)->SetFormat(L"dd/MM/yyyy");
    static_cast<CDateTimeCtrl*>(dtp)->SetTime(&st);
}

Date GetDtpDate(CWnd* dtp)
{
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(dtp)->GetTime(&st);
    return Date(st.wYear, st.wMonth, st.wDay);
}

void FillSubjectCombo(CComboBox& c, const std::vector<Subject>& subjects, std::optional<int64_t> select,
                      const wchar_t* noneText)
{
    c.ResetContent();
    int sel = -1;
    if (noneText) {
        c.SetItemData(c.AddString(noneText), 0);
        sel = 0;
    }
    for (const auto& s : subjects) {
        if (s.archived && select != s.id)
            continue;
        const int i = c.AddString(s.name.c_str());
        c.SetItemData(i, static_cast<DWORD_PTR>(s.id));
        if (select == s.id)
            sel = i;
    }
    if (sel < 0 && c.GetCount() > 0)
        sel = 0;
    c.SetCurSel(sel);
}

std::optional<int64_t> SubjectComboId(const CComboBox& c)
{
    const int s = c.GetCurSel();
    if (s < 0)
        return std::nullopt;
    const auto v = static_cast<int64_t>(c.GetItemData(s));
    return v ? std::optional<int64_t>(v) : std::nullopt;
}

// ===========================================================================
// CSessionDlg
// ===========================================================================

CSessionDlg::CSessionDlg(StudyService& svc, Session& s, CWnd* parent)
    : CDialogEx(IDD_ST_SESSION, parent), m_svc(svc), m_s(s)
{
}

BOOL CSessionDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_s.id ? L"Sửa buổi học" : L"Thêm buổi học");
    m_subject.SubclassDlgItem(IDC_SS_SUBJECT, this);
    FillSubjectCombo(m_subject, m_svc.Subjects(), m_s.subjectId ? std::optional<int64_t>(m_s.subjectId) : std::nullopt);
    SetDtpDate(GetDlgItem(IDC_SS_DATE), m_s.date.IsValid() ? m_s.date : Date::Today());
    if (m_s.seconds)
        SetDlgItemTextW(IDC_SS_MINUTES, FormatDuration(m_s.seconds).c_str());
    SetDlgItemTextW(IDC_SS_NOTE, m_s.note.c_str());
    GetDlgItem(IDC_SS_MINUTES)->SetFocus();
    return FALSE;
}

void CSessionDlg::OnOK()
{
    auto seconds = ParseDuration(Text(this, IDC_SS_MINUTES));
    if (!seconds) {
        AfxMessageBox(L"Thời gian không hợp lệ. Ví dụ: 45 (phút), 30s, 1p30s, 1h30, 1:30:15.", MB_ICONWARNING);
        GetDlgItem(IDC_SS_MINUTES)->SetFocus();
        return;
    }
    Session s = m_s;
    s.seconds = *seconds;
    s.date = GetDtpDate(GetDlgItem(IDC_SS_DATE));
    s.subjectId = SubjectComboId(m_subject).value_or(0);
    s.note = Text(this, IDC_SS_NOTE);
    if (!TrySave(L"lưu buổi học", [&] { s.id = m_svc.SaveSession(s); }))
        return;
    m_s = s;
    CDialogEx::OnOK();
}

// ===========================================================================
// CExamDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CExamDlg, CDialogEx)
    ON_BN_CLICKED(IDC_SE_K_ADD, &CExamDlg::OnSkillAdd)
    ON_BN_CLICKED(IDC_SE_K_DEL, &CExamDlg::OnSkillDel)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_SE_SKILLS, &CExamDlg::OnSkillSelect)
    ON_BN_CLICKED(IDC_SE_HAS_DATE, &CExamDlg::OnDateToggle)
END_MESSAGE_MAP()

CExamDlg::CExamDlg(StudyService& svc, Exam& e, CWnd* parent)
    : CDialogEx(IDD_ST_EXAM, parent), m_svc(svc), m_exam(e), m_work(e)
{
}

BOOL CExamDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_work.id ? L"Sửa kỳ thi" : L"Thêm kỳ thi");
    m_subject.SubclassDlgItem(IDC_SE_SUBJECT, this);
    m_mode.SubclassDlgItem(IDC_SE_MODE, this);
    m_skills.SubclassDlgItem(IDC_SE_SKILLS, this);
    m_skills.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    const wchar_t* cols[] = { L"Mã", L"Tên", L"Từ", L"Đến", L"Bước", L"Mục tiêu" };
    const int widths[] = { 70, 120, 45, 45, 45, 60 };
    for (int i = 0; i < 6; ++i)
        m_skills.InsertColumn(i, cols[i], i >= 2 ? LVCFMT_RIGHT : LVCFMT_LEFT, widths[i]);

    SetDlgItemTextW(IDC_SE_NAME, m_work.name.c_str());
    FillSubjectCombo(m_subject, m_svc.Subjects(), m_work.subjectId, L"(không)");
    for (auto m : { TotalMode::Sum, TotalMode::Average, TotalMode::IeltsBand, TotalMode::Manual })
        m_mode.AddString(ModeLabel(m).c_str());
    m_mode.SetCurSel(static_cast<int>(m_work.mode));
    SetDlgItemTextW(IDC_SE_TMIN, FormatScore(m_work.totalMin).c_str());
    SetDlgItemTextW(IDC_SE_TMAX, FormatScore(m_work.totalMax).c_str());
    SetDlgItemTextW(IDC_SE_TSTEP, FormatScore(m_work.totalStep).c_str());
    if (m_work.target)
        SetDlgItemTextW(IDC_SE_TARGET, FormatScore(*m_work.target).c_str());
    CheckDlgButton(IDC_SE_HAS_DATE, m_work.targetDate ? BST_CHECKED : BST_UNCHECKED);
    SetDtpDate(GetDlgItem(IDC_SE_DATE), m_work.targetDate.value_or(Date::Today().AddMonths(6)));
    SetDlgItemTextW(IDC_SE_DESC, m_work.description.c_str());
    CheckDlgButton(IDC_SE_ARCHIVED, m_work.archived ? BST_CHECKED : BST_UNCHECKED);
    OnDateToggle();
    FillSkills();
    GetDlgItem(IDC_SE_NAME)->SetFocus();
    return FALSE;
}

void CExamDlg::OnDateToggle()
{
    GetDlgItem(IDC_SE_DATE)->EnableWindow(IsDlgButtonChecked(IDC_SE_HAS_DATE) == BST_CHECKED);
}

void CExamDlg::FillSkills()
{
    m_skills.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_work.skills.size()); ++i) {
        const auto& k = m_work.skills[static_cast<size_t>(i)];
        m_skills.InsertItem(i, k.key.c_str());
        m_skills.SetItemText(i, 1, k.name.c_str());
        m_skills.SetItemText(i, 2, FormatScore(k.min).c_str());
        m_skills.SetItemText(i, 3, FormatScore(k.max).c_str());
        m_skills.SetItemText(i, 4, FormatScore(k.step).c_str());
        m_skills.SetItemText(i, 5, k.target ? FormatScore(*k.target).c_str() : L"");
    }
}

void CExamDlg::OnSkillSelect(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    const int s = m_skills.GetNextItem(-1, LVNI_SELECTED);
    if (s < 0)
        return;
    const auto& k = m_work.skills[static_cast<size_t>(s)];
    SetDlgItemTextW(IDC_SE_K_KEY, k.key.c_str());
    SetDlgItemTextW(IDC_SE_K_NAME, k.name.c_str());
    SetDlgItemTextW(IDC_SE_K_MIN, FormatScore(k.min).c_str());
    SetDlgItemTextW(IDC_SE_K_MAX, FormatScore(k.max).c_str());
    SetDlgItemTextW(IDC_SE_K_STEP, FormatScore(k.step).c_str());
    SetDlgItemTextW(IDC_SE_K_TARGET, k.target ? FormatScore(*k.target).c_str() : L"");
}

void CExamDlg::OnSkillAdd()
{
    Skill k;
    k.key = Text(this, IDC_SE_K_KEY);
    k.name = Text(this, IDC_SE_K_NAME);
    if (k.key.empty() || k.name.empty()) {
        AfxMessageBox(L"Kỹ năng cần có mã (ví dụ listening) và tên.", MB_ICONWARNING);
        return;
    }
    std::optional<double> mn, mx, st, tg;
    if (!ReadNumber(this, IDC_SE_K_MIN, L"điểm thấp nhất", true, mn) || !ReadNumber(this, IDC_SE_K_MAX, L"điểm cao nhất", true, mx) ||
        !ReadNumber(this, IDC_SE_K_STEP, L"bước điểm", false, st) || !ReadNumber(this, IDC_SE_K_TARGET, L"mục tiêu", false, tg))
        return;
    k.min = *mn;
    k.max = *mx;
    k.step = st.value_or(1);
    k.target = tg;
    bool replaced = false;
    for (auto& x : m_work.skills)
        if (x.key == k.key) {
            k.id = x.id;
            x = k;
            replaced = true;
        }
    if (!replaced)
        m_work.skills.push_back(k);
    FillSkills();
}

void CExamDlg::OnSkillDel()
{
    const int s = m_skills.GetNextItem(-1, LVNI_SELECTED);
    if (s < 0)
        return;
    if (m_work.skills[static_cast<size_t>(s)].id &&
        AfxMessageBox(L"Xóa kỹ năng này sẽ xóa luôn điểm của kỹ năng đó ở các lần thi đã nhập. Tiếp tục?",
                      MB_YESNO | MB_ICONWARNING) != IDYES)
        return;
    m_work.skills.erase(m_work.skills.begin() + s);
    FillSkills();
}

void CExamDlg::OnOK()
{
    Exam e = m_work;
    e.name = Text(this, IDC_SE_NAME);
    e.subjectId = SubjectComboId(m_subject);
    e.mode = static_cast<TotalMode>((std::max)(0, m_mode.GetCurSel()));
    std::optional<double> mn, mx, st, tg;
    if (!ReadNumber(this, IDC_SE_TMIN, L"thang tổng (từ)", true, mn) || !ReadNumber(this, IDC_SE_TMAX, L"thang tổng (đến)", true, mx) ||
        !ReadNumber(this, IDC_SE_TSTEP, L"bước thang tổng", false, st) || !ReadNumber(this, IDC_SE_TARGET, L"mục tiêu", false, tg))
        return;
    e.totalMin = *mn;
    e.totalMax = *mx;
    e.totalStep = st.value_or(1);
    e.target = tg;
    e.targetDate = IsDlgButtonChecked(IDC_SE_HAS_DATE) == BST_CHECKED ? std::optional<Date>(GetDtpDate(GetDlgItem(IDC_SE_DATE)))
                                                                      : std::nullopt;
    e.description = Text(this, IDC_SE_DESC);
    e.archived = IsDlgButtonChecked(IDC_SE_ARCHIVED) == BST_CHECKED;
    if (!TrySave(L"lưu kỳ thi", [&] { e.id = m_svc.SaveExam(e); }))
        return;
    m_exam = e;
    CDialogEx::OnOK();
}

// ===========================================================================
// CAttemptDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CAttemptDlg, CDialogEx)
    ON_CONTROL_RANGE(EN_CHANGE, IDC_SA_SKILL_FIRST, IDC_SA_SKILL_FIRST + 19, &CAttemptDlg::OnScoreChange)
    ON_CONTROL_RANGE(EN_CHANGE, IDC_SA_TOTAL, IDC_SA_TOTAL, &CAttemptDlg::OnScoreChange)
END_MESSAGE_MAP()

CAttemptDlg::CAttemptDlg(StudyService& svc, const Exam& exam, Attempt& a, CWnd* parent)
    : CDialogEx(IDD_ST_ATTEMPT, parent), m_svc(svc), m_exam(exam), m_a(a)
{
}

BOOL CAttemptDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW((std::wstring(m_a.id ? L"Sửa điểm — " : L"Nhập điểm — ") + m_exam.name).c_str());
    m_kind.SubclassDlgItem(IDC_SA_KIND, this);
    m_kind.AddString(KindLabel(AttemptKind::Mock).c_str());
    m_kind.AddString(KindLabel(AttemptKind::Official).c_str());
    m_kind.SetCurSel(m_a.kind == AttemptKind::Official ? 1 : 0);
    SetDtpDate(GetDlgItem(IDC_SA_DATE), m_a.date.IsValid() ? m_a.date : Date::Today());
    SetDlgItemTextW(IDC_SA_SOURCE, m_a.source.c_str());
    SetDlgItemTextW(IDC_SA_NOTE, m_a.note.c_str());
    if (m_a.totalOverride)
        SetDlgItemTextW(IDC_SA_TOTAL, FormatScore(*m_a.totalOverride).c_str());

    // Tạo nhãn + ô điểm cho từng kỹ năng trong khung.
    CRect box;
    GetDlgItem(IDC_SA_SKILLS_BOX)->GetWindowRect(&box);
    ScreenToClient(&box);
    CRect unit(0, 0, 4, 8);
    MapDialogRect(&unit);
    const int rowH = unit.bottom * 18 / 8, editW = unit.right * 50 / 4, labelW = unit.right * 120 / 4;
    int y = box.top + unit.bottom * 14 / 8;
    CFont* font = GetFont();
    for (size_t i = 0; i < m_exam.skills.size() && i < 20; ++i) {
        const auto& k = m_exam.skills[i];
        auto label = std::make_unique<CStatic>();
        const std::wstring text = k.name + L" (" + FormatScore(k.min) + L"–" + FormatScore(k.max) + L")";
        label->Create(text.c_str(), WS_CHILD | WS_VISIBLE, CRect(box.left + 10, y + 3, box.left + 10 + labelW, y + rowH), this);
        label->SetFont(font);
        auto edit = std::make_unique<CEdit>();
        const UINT id = IDC_SA_SKILL_FIRST + static_cast<UINT>(i);
        edit->CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                       CRect(box.left + 14 + labelW, y, box.left + 14 + labelW + editW, y + rowH - 4), this, id);
        edit->SetFont(font);
        auto f = m_a.scores.find(k.id);
        if (f != m_a.scores.end())
            edit->SetWindowTextW(FormatScore(f->second).c_str());
        m_dyn.push_back(std::move(label));
        m_dyn.push_back(std::move(edit));
        y += rowH;
    }
    if (m_exam.skills.empty()) {
        auto label = std::make_unique<CStatic>();
        label->Create(L"Kỳ thi này chỉ nhập điểm tổng.", WS_CHILD | WS_VISIBLE,
                      CRect(box.left + 10, y, box.right - 10, y + rowH), this);
        label->SetFont(font);
        m_dyn.push_back(std::move(label));
    }
    OnScoreChange(0);
    return TRUE;
}

bool CAttemptDlg::Collect(Attempt& out, bool quiet)
{
    out = m_a;
    out.examId = m_exam.id;
    out.kind = m_kind.GetCurSel() == 1 ? AttemptKind::Official : AttemptKind::Mock;
    out.date = GetDtpDate(GetDlgItem(IDC_SA_DATE));
    out.source = Text(this, IDC_SA_SOURCE);
    out.note = Text(this, IDC_SA_NOTE);
    out.scores.clear();
    for (size_t i = 0; i < m_exam.skills.size() && i < 20; ++i) {
        const UINT id = IDC_SA_SKILL_FIRST + static_cast<UINT>(i);
        const std::wstring t = Text(this, id);
        if (t.empty())
            continue;
        auto v = ParseScore(t);
        if (!v) {
            if (!quiet) {
                AfxMessageBox((L"Điểm " + m_exam.skills[i].name + L" không phải số.").c_str(), MB_ICONWARNING);
                GetDlgItem(id)->SetFocus();
            }
            return false;
        }
        out.scores[m_exam.skills[i].id] = *v;
    }
    const std::wstring total = Text(this, IDC_SA_TOTAL);
    out.totalOverride.reset();
    if (!total.empty()) {
        auto v = ParseScore(total);
        if (!v) {
            if (!quiet)
                AfxMessageBox(L"Điểm tổng không phải số.", MB_ICONWARNING);
            return false;
        }
        out.totalOverride = v;
    }
    return true;
}

void CAttemptDlg::OnScoreChange(UINT)
{
    Attempt a;
    std::wstring info;
    if (Collect(a, true)) {
        a.totalOverride.reset();   // xem tổng tính từ kỹ năng
        if (auto t = ComputeTotal(m_exam, a))
            info = L"Tổng tính từ kỹ năng: " + FormatScore(*t);
        else if (m_exam.mode != TotalMode::Manual)
            info = L"Nhập đủ các kỹ năng để tự tính tổng";
    }
    SetDlgItemTextW(IDC_SA_COMPUTED, info.c_str());
}

void CAttemptDlg::OnOK()
{
    Attempt a;
    if (!Collect(a, false))
        return;
    if (!TrySave(L"lưu điểm thi", [&] { a.id = m_svc.SaveAttempt(a); }))
        return;
    m_a = a;
    CDialogEx::OnOK();
}

// ===========================================================================
// CStudySettingsPage
// ===========================================================================

BEGIN_MESSAGE_MAP(CStudySettingsPage, CMFCPropertyPage)
    ON_EN_CHANGE(IDC_SST_MISSED, &CStudySettingsPage::OnChange)
    ON_EN_CHANGE(IDC_SST_MINMIN, &CStudySettingsPage::OnChange)
    ON_BN_CLICKED(IDC_SST_REMIND, &CStudySettingsPage::OnChange)
    ON_BN_CLICKED(IDC_SST_SKIP, &CStudySettingsPage::OnChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_SST_TIME, &CStudySettingsPage::OnTimeChange)
END_MESSAGE_MAP()

CStudySettingsPage::CStudySettingsPage(StudyService& svc) : CMFCPropertyPage(IDD_ST_SETTINGS), m_svc(svc)
{
}

BOOL CStudySettingsPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    SetDlgItemInt(IDC_SST_MISSED, static_cast<UINT>((std::max)(0, m_svc.MaxMissedDays())), FALSE);
    SetDlgItemInt(IDC_SST_MINMIN, static_cast<UINT>((std::max)(1, m_svc.MinSeconds())), FALSE);
    CheckDlgButton(IDC_SST_REMIND, m_svc.ReminderEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_SST_SKIP, m_svc.SkipIfStudied() ? BST_CHECKED : BST_UNCHECKED);
    auto* time = static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_SST_TIME));
    time->SetFormat(L"HH:mm");
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    st.wHour = static_cast<WORD>(m_svc.ReminderMinute() / 60);
    st.wMinute = static_cast<WORD>(m_svc.ReminderMinute() % 60);
    st.wSecond = 0;
    time->SetTime(&st);
    return TRUE;
}

void CStudySettingsPage::OnChange()
{
    SetModified(TRUE);
}

void CStudySettingsPage::OnTimeChange(NMHDR*, LRESULT* pResult)
{
    SetModified(TRUE);
    *pResult = 0;
}

BOOL CStudySettingsPage::OnApply()
{
    BOOL ok1 = FALSE, ok2 = FALSE;
    const UINT missed = GetDlgItemInt(IDC_SST_MISSED, &ok1, FALSE);
    const UINT minMin = GetDlgItemInt(IDC_SST_MINMIN, &ok2, FALSE);
    if (!ok1 || missed > 30 || !ok2 || minMin < 1 || minMin > 36000) {
        AfxMessageBox(L"Số ngày được bỏ: 0–30; số giây tối thiểu: 1–36000.", MB_ICONWARNING);
        return FALSE;
    }
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_SST_TIME))->GetTime(&st);
    wchar_t hhmm[8];
    swprintf_s(hhmm, L"%02u:%02u", st.wHour, st.wMinute);
    m_svc.Core().Ui().RunGuarded(L"lưu cài đặt Học tập", [&] {
        auto& s = m_svc.Core().Settings();
        s.SetInt("streak.maxMissedDays", missed);
        s.SetInt("streak.minSeconds", minMin);
        s.SetBool("reminder.enabled", IsDlgButtonChecked(IDC_SST_REMIND) == BST_CHECKED);
        s.SetBool("reminder.skipIfStudied", IsDlgButtonChecked(IDC_SST_SKIP) == BST_CHECKED);
        s.SetString("reminder.time", hhmm);
        m_svc.SyncReminder();
        m_svc.Core().Events().Publish({ "study.settings.changed", L"", one::Json::object() });
    });
    return CMFCPropertyPage::OnApply();
}

} // namespace study
