#include "pch.h"
#include "Modules/Checklist/Views/ChecklistDialogs.h"
#include "Core/Sdk/Errors.h"

namespace checklist {

namespace {
void SetTimeCtrl(CWnd* w, int minute)
{
    auto* t = static_cast<CDateTimeCtrl*>(w);
    t->SetFormat(L"HH:mm");
    SYSTEMTIME st{};
    ::GetLocalTime(&st);
    st.wHour = static_cast<WORD>(minute / 60);
    st.wMinute = static_cast<WORD>(minute % 60);
    st.wSecond = 0;
    t->SetTime(&st);
}

int GetTimeCtrl(CWnd* w)
{
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(w)->GetTime(&st);
    return st.wHour * 60 + st.wMinute;
}

void SetDateCtrl(CWnd* w, const Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    static_cast<CDateTimeCtrl*>(w)->SetFormat(L"dd/MM/yyyy");
    static_cast<CDateTimeCtrl*>(w)->SetTime(&st);
}

Date GetDateCtrl(CWnd* w)
{
    SYSTEMTIME st{};
    static_cast<CDateTimeCtrl*>(w)->GetTime(&st);
    return Date(st.wYear, st.wMonth, st.wDay);
}
} // namespace

// ===========================================================================
// CItemDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CItemDlg, CDialogEx)
    ON_BN_CLICKED(IDC_CI_DAILY, &CItemDlg::OnRepeatChange)
    ON_BN_CLICKED(IDC_CI_WEEKLY, &CItemDlg::OnRepeatChange)
    ON_BN_CLICKED(IDC_CI_ONCE, &CItemDlg::OnRepeatChange)
    ON_BN_CLICKED(IDC_CI_HAS_TIME, &CItemDlg::OnRepeatChange)
END_MESSAGE_MAP()

CItemDlg::CItemDlg(ChecklistService& svc, Item& item, CWnd* parent)
    : CDialogEx(IDD_CL_ITEM, parent), m_svc(svc), m_item(item)
{
}

BOOL CItemDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_item.id ? L"Sửa việc" : L"Thêm việc");
    SetDlgItemTextW(IDC_CI_TITLE, m_item.title.c_str());
    SetDlgItemTextW(IDC_CI_NOTE, m_item.note.c_str());
    const UINT radio = m_item.repeat == Repeat::Weekly ? IDC_CI_WEEKLY
                     : m_item.repeat == Repeat::Once   ? IDC_CI_ONCE
                                                       : IDC_CI_DAILY;
    CheckRadioButton(IDC_CI_DAILY, IDC_CI_ONCE, radio);
    const uint8_t days = m_item.repeat == Repeat::Weekly ? m_item.weekdays : 0x1F;   // mặc định T2–T6
    for (int i = 0; i < 7; ++i)
        CheckDlgButton(IDC_CI_DAY_FIRST + i, (days & (1u << i)) ? BST_CHECKED : BST_UNCHECKED);
    SetDateCtrl(GetDlgItem(IDC_CI_DATE), m_item.onceDate.IsValid() ? m_item.onceDate : Date::Today());
    CheckDlgButton(IDC_CI_HAS_TIME, m_item.dueMinute ? BST_CHECKED : BST_UNCHECKED);
    SetTimeCtrl(GetDlgItem(IDC_CI_TIME), m_item.dueMinute.value_or(21 * 60));
    CheckDlgButton(IDC_CI_ACTIVE, m_item.active ? BST_CHECKED : BST_UNCHECKED);
    UpdateEnable();
    GetDlgItem(IDC_CI_TITLE)->SetFocus();
    return FALSE;
}

void CItemDlg::UpdateEnable()
{
    const bool weekly = IsDlgButtonChecked(IDC_CI_WEEKLY) == BST_CHECKED;
    const bool once = IsDlgButtonChecked(IDC_CI_ONCE) == BST_CHECKED;
    for (int i = 0; i < 7; ++i)
        GetDlgItem(IDC_CI_DAY_FIRST + i)->EnableWindow(weekly);
    GetDlgItem(IDC_CI_DATE)->EnableWindow(once);
    GetDlgItem(IDC_CI_TIME)->EnableWindow(IsDlgButtonChecked(IDC_CI_HAS_TIME) == BST_CHECKED);
}

void CItemDlg::OnRepeatChange()
{
    UpdateEnable();
}

void CItemDlg::OnOK()
{
    Item it = m_item;
    CString s;
    GetDlgItemTextW(IDC_CI_TITLE, s);
    it.title = s.GetString();
    GetDlgItemTextW(IDC_CI_NOTE, s);
    it.note = s.GetString();
    if (IsDlgButtonChecked(IDC_CI_WEEKLY) == BST_CHECKED) {
        it.repeat = Repeat::Weekly;
        it.weekdays = 0;
        for (int i = 0; i < 7; ++i)
            if (IsDlgButtonChecked(IDC_CI_DAY_FIRST + i) == BST_CHECKED)
                it.weekdays |= static_cast<uint8_t>(1u << i);
    } else if (IsDlgButtonChecked(IDC_CI_ONCE) == BST_CHECKED) {
        it.repeat = Repeat::Once;
        it.onceDate = GetDateCtrl(GetDlgItem(IDC_CI_DATE));
    } else {
        it.repeat = Repeat::Daily;
        it.weekdays = 0x7F;
    }
    if (IsDlgButtonChecked(IDC_CI_HAS_TIME) == BST_CHECKED)
        it.dueMinute = GetTimeCtrl(GetDlgItem(IDC_CI_TIME));
    else
        it.dueMinute.reset();
    it.active = IsDlgButtonChecked(IDC_CI_ACTIVE) == BST_CHECKED;

    if (!m_svc.Core().Ui().RunGuarded(L"lưu việc", [&] { it.id = m_svc.Save(it); }))
        return;
    m_item = it;
    CDialogEx::OnOK();
}

// ===========================================================================
// CChecklistSettingsPage
// ===========================================================================

BEGIN_MESSAGE_MAP(CChecklistSettingsPage, CMFCPropertyPage)
    ON_BN_CLICKED(IDC_CS_MORNING, &CChecklistSettingsPage::OnChange)
    ON_BN_CLICKED(IDC_CS_EVENING, &CChecklistSettingsPage::OnChange)
    ON_BN_CLICKED(IDC_CS_ITEMS, &CChecklistSettingsPage::OnChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_CS_MORNING_TIME, &CChecklistSettingsPage::OnTimeChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_CS_EVENING_TIME, &CChecklistSettingsPage::OnTimeChange)
END_MESSAGE_MAP()

CChecklistSettingsPage::CChecklistSettingsPage(ChecklistService& svc)
    : CMFCPropertyPage(IDD_CL_SETTINGS), m_svc(svc)
{
}

BOOL CChecklistSettingsPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    CheckDlgButton(IDC_CS_MORNING, m_svc.MorningEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_CS_EVENING, m_svc.EveningEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_CS_ITEMS, m_svc.ItemRemindersEnabled() ? BST_CHECKED : BST_UNCHECKED);
    SetTimeCtrl(GetDlgItem(IDC_CS_MORNING_TIME), m_svc.MorningMinute());
    SetTimeCtrl(GetDlgItem(IDC_CS_EVENING_TIME), m_svc.EveningMinute());
    return TRUE;
}

void CChecklistSettingsPage::OnChange()
{
    SetModified(TRUE);
}

void CChecklistSettingsPage::OnTimeChange(NMHDR*, LRESULT* pResult)
{
    SetModified(TRUE);
    *pResult = 0;
}

BOOL CChecklistSettingsPage::OnApply()
{
    const int morning = GetTimeCtrl(GetDlgItem(IDC_CS_MORNING_TIME));
    const int evening = GetTimeCtrl(GetDlgItem(IDC_CS_EVENING_TIME));
    if (IsDlgButtonChecked(IDC_CS_MORNING) == BST_CHECKED && IsDlgButtonChecked(IDC_CS_EVENING) == BST_CHECKED &&
        evening <= morning) {
        AfxMessageBox(L"Giờ cảnh báo buổi tối phải muộn hơn giờ nhắc buổi sáng.", MB_ICONWARNING);
        return FALSE;
    }
    m_svc.Core().Ui().RunGuarded(L"lưu cài đặt Checklist", [&] {
        auto& s = m_svc.Core().Settings();
        s.SetBool("remind.morning.enabled", IsDlgButtonChecked(IDC_CS_MORNING) == BST_CHECKED);
        s.SetBool("remind.evening.enabled", IsDlgButtonChecked(IDC_CS_EVENING) == BST_CHECKED);
        s.SetBool("remind.items.enabled", IsDlgButtonChecked(IDC_CS_ITEMS) == BST_CHECKED);
        s.SetString("remind.morning.time", FormatHm(morning));
        s.SetString("remind.evening.time", FormatHm(evening));
        m_svc.SyncReminders();
        m_svc.Core().Events().Publish({ "checklist.settings.changed", L"", one::Json::object() });
    });
    return CMFCPropertyPage::OnApply();
}

} // namespace checklist
