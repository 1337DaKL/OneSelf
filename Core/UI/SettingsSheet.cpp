#include "pch.h"
#include "Core/UI/SettingsSheet.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"
#include "Core/Services/UserProfile.h"

// ===========================================================================
// CModulesPage
// ===========================================================================

BEGIN_MESSAGE_MAP(CModulesPage, CMFCPropertyPage)
    ON_BN_CLICKED(IDC_MODULE_UP, &CModulesPage::OnMoveUp)
    ON_BN_CLICKED(IDC_MODULE_DOWN, &CModulesPage::OnMoveDown)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_MODULE_LIST, &CModulesPage::OnItemChanged)
END_MESSAGE_MAP()

CModulesPage::CModulesPage(one::CoreHost& core)
    : CMFCPropertyPage(IDD_SETTINGS_MODULES), m_core(core)
{
}

void CModulesPage::DoDataExchange(CDataExchange* pDX)
{
    CMFCPropertyPage::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_MODULE_LIST, m_list);
}

BOOL CModulesPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();

    m_list.SetExtendedStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    CRect rc;
    m_list.GetClientRect(&rc);
    const int w = rc.Width() - ::GetSystemMetrics(SM_CXVSCROLL);
    m_list.InsertColumn(0, L"Module", LVCFMT_LEFT, w * 45 / 100);
    m_list.InsertColumn(1, L"Trạng thái", LVCFMT_LEFT, w * 35 / 100);
    m_list.InsertColumn(2, L"Nguồn", LVCFMT_LEFT, w * 20 / 100);

    LoadRows();
    FillList(m_rows.empty() ? -1 : 0);
    return TRUE;
}

void CModulesPage::LoadRows()
{
    m_rows.clear();
    for (one::ModuleEntry* e : m_core.Modules().All()) {
        Row r;
        r.id = e->id;
        r.name = e->displayName.empty() ? e->id : e->displayName;
        r.source = e->source == L"builtin" ? L"Tích hợp" : e->source;
        r.enabled = r.originalEnabled = e->enabled;
        m_rows.push_back(std::move(r));
    }
}

std::wstring CModulesPage::StatusText(const std::wstring& id) const
{
    one::ModuleEntry* e = m_core.Modules().Find(id);
    if (!e)
        return L"";
    if (e->failed)
        return L"Lỗi: " + e->error;
    if (e->active)
        return L"Đang chạy";
    return e->enabled ? L"Chưa chạy" : L"Đã tắt";
}

void CModulesPage::FillList(int select)
{
    m_filling = true;
    m_list.DeleteAllItems();
    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i) {
        const Row& r = m_rows[static_cast<size_t>(i)];
        m_list.InsertItem(i, r.name.c_str());
        m_list.SetItemText(i, 1, StatusText(r.id).c_str());
        m_list.SetItemText(i, 2, r.source.c_str());
        m_list.SetCheck(i, r.enabled ? TRUE : FALSE);
    }
    if (select >= 0 && select < m_list.GetItemCount()) {
        m_list.SetItemState(select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(select, FALSE);
    }
    m_filling = false;
}

void CModulesPage::ReadChecks()
{
    for (int i = 0; i < m_list.GetItemCount() && i < static_cast<int>(m_rows.size()); ++i)
        m_rows[static_cast<size_t>(i)].enabled = m_list.GetCheck(i) != FALSE;
}

void CModulesPage::Move(int delta)
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    const int target = sel + delta;
    if (sel < 0 || target < 0 || target >= static_cast<int>(m_rows.size()))
        return;
    ReadChecks();
    std::swap(m_rows[static_cast<size_t>(sel)], m_rows[static_cast<size_t>(target)]);
    FillList(target);
    m_list.SetFocus();
    SetModified(TRUE);
}

void CModulesPage::OnMoveUp() { Move(-1); }
void CModulesPage::OnMoveDown() { Move(+1); }

void CModulesPage::OnItemChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (!m_filling && (nm->uChanged & LVIF_STATE) &&
        ((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK)) {
        SetModified(TRUE);
    }
    *pResult = 0;
}

BOOL CModulesPage::OnApply()
{
    ReadChecks();
    std::vector<std::wstring> failed;
    m_core.Ui().RunGuarded(L"lưu cài đặt module", [&] {
        std::vector<std::wstring> order;
        for (const Row& r : m_rows)
            order.push_back(r.id);
        m_core.SetModuleOrder(order);

        for (Row& r : m_rows) {
            if (r.enabled == r.originalEnabled)
                continue;
            if (!m_core.SetModuleEnabled(r.id, r.enabled))
                failed.push_back(r.name);
            r.originalEnabled = r.enabled;
        }
    });

    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    FillList(sel);
    if (!failed.empty()) {
        std::wstring msg = L"Không bật được module sau (xem cột Trạng thái và file log):\n";
        for (auto& n : failed)
            msg += L"  • " + n + L"\n";
        AfxMessageBox(msg.c_str(), MB_OK | MB_ICONWARNING);
    }
    return CMFCPropertyPage::OnApply();
}

// ===========================================================================
// CGeneralPage
// ===========================================================================

namespace {
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"OneSelf";

std::wstring StartupCommand()
{
    wchar_t exe[MAX_PATH] = {};
    ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return L"\"" + std::wstring(exe) + L"\" /tray";
}
} // namespace

BEGIN_MESSAGE_MAP(CGeneralPage, CMFCPropertyPage)
    ON_BN_CLICKED(IDC_GEN_TRAY, &CGeneralPage::OnChanged)
    ON_BN_CLICKED(IDC_GEN_STARTUP, &CGeneralPage::OnChanged)
    ON_BN_CLICKED(IDC_GEN_NOTIFY, &CGeneralPage::OnChanged)
    ON_BN_CLICKED(IDC_GEN_AUTOBACKUP, &CGeneralPage::OnChanged)
    ON_EN_CHANGE(IDC_GEN_KEEP, &CGeneralPage::OnChanged)
END_MESSAGE_MAP()

CGeneralPage::CGeneralPage(one::CoreHost& core) : CMFCPropertyPage(IDD_SETTINGS_GENERAL), m_core(core)
{
}

bool CGeneralPage::IsStartupEnabled()
{
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD size = sizeof(buf);
    if (::RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return false;
    // Chỉ coi là bật nếu trỏ đúng exe hiện tại (bản cũ ở thư mục khác thì cập nhật lại khi lưu).
    return _wcsicmp(buf, StartupCommand().c_str()) == 0;
}

void CGeneralPage::SetStartupEnabled(bool enabled)
{
    if (enabled) {
        const std::wstring cmd = StartupCommand();
        const LSTATUS rc = ::RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(),
                                             static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
        if (rc != ERROR_SUCCESS)
            throw one::Error(L"Không ghi được khóa khởi động cùng Windows (mã " + std::to_wstring(rc) + L").");
    } else {
        const LSTATUS rc = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND)
            throw one::Error(L"Không xóa được khóa khởi động cùng Windows (mã " + std::to_wstring(rc) + L").");
    }
}

BOOL CGeneralPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    one::ISettings& s = m_core.CoreSettings();
    CheckDlgButton(IDC_GEN_TRAY, s.GetBool("general.closeToTray", true) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_GEN_STARTUP, IsStartupEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_GEN_NOTIFY, s.GetBool("general.notifications", true) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(IDC_GEN_AUTOBACKUP, s.GetBool("backup.auto", true) ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemInt(IDC_GEN_KEEP, static_cast<UINT>(s.GetInt("backup.keep", 7)), FALSE);
    SetDlgItemTextW(IDC_GEN_BACKUPDIR, (L"Thư mục sao lưu: " + m_core.Paths().backupDir).c_str());
    SetDlgItemTextW(IDC_GEN_INFO,
                    L"Sao lưu/khôi phục thủ công: menu Tệp. Nhắc nhở của các module (học tập, checklist, "
                    L"hạn kế hoạch...) chỉ hiện khi OneSelf đang chạy — bật chạy ngầm và khởi động cùng "
                    L"Windows để không bỏ lỡ.");
    return TRUE;
}

void CGeneralPage::OnChanged()
{
    SetModified(TRUE);
}

BOOL CGeneralPage::OnApply()
{
    BOOL ok = FALSE;
    const UINT keep = GetDlgItemInt(IDC_GEN_KEEP, &ok, FALSE);
    if (!ok || keep < 1 || keep > 365) {
        AfxMessageBox(L"Số bản sao lưu giữ lại phải từ 1 đến 365.", MB_ICONWARNING);
        GetDlgItem(IDC_GEN_KEEP)->SetFocus();
        return FALSE;
    }
    const bool success = m_core.Ui().RunGuarded(L"lưu cài đặt chung", [&] {
        one::ISettings& s = m_core.CoreSettings();
        s.SetBool("general.closeToTray", IsDlgButtonChecked(IDC_GEN_TRAY) == BST_CHECKED);
        s.SetBool("general.notifications", IsDlgButtonChecked(IDC_GEN_NOTIFY) == BST_CHECKED);
        s.SetBool("backup.auto", IsDlgButtonChecked(IDC_GEN_AUTOBACKUP) == BST_CHECKED);
        s.SetInt("backup.keep", keep);
        const bool startup = IsDlgButtonChecked(IDC_GEN_STARTUP) == BST_CHECKED;
        if (startup != IsStartupEnabled())
            SetStartupEnabled(startup);
    });
    return success ? CMFCPropertyPage::OnApply() : FALSE;
}

// ===========================================================================
// CSyncPage
// ===========================================================================

struct OneCloudConfigHolder {
    one::CloudConfig cfg;
};

BEGIN_MESSAGE_MAP(CSyncPage, CMFCPropertyPage)
    ON_BN_CLICKED(IDC_SYNC_ENABLE, &CSyncPage::OnChanged)
    ON_EN_CHANGE(IDC_SYNC_URI, &CSyncPage::OnChanged)
    ON_EN_CHANGE(IDC_SYNC_DB, &CSyncPage::OnChanged)
    ON_EN_CHANGE(IDC_SYNC_PROXY, &CSyncPage::OnChanged)
    ON_BN_CLICKED(IDC_SYNC_LOADENV, &CSyncPage::OnLoadEnv)
    ON_BN_CLICKED(IDC_SYNC_SHOW, &CSyncPage::OnShow)
    ON_BN_CLICKED(IDC_SYNC_TEST, &CSyncPage::OnTest)
    ON_BN_CLICKED(IDC_SYNC_NOW, &CSyncPage::OnSyncNow)
END_MESSAGE_MAP()

CSyncPage::CSyncPage(one::CoreHost& core) : CMFCPropertyPage(IDD_SETTINGS_SYNC), m_core(core)
{
}

BOOL CSyncPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    one::CloudConfig c;
    m_core.Ui().RunGuarded(L"đọc cấu hình đồng bộ", [&] { c = m_core.Cloud().LoadConfig(); });
    CheckDlgButton(IDC_SYNC_ENABLE, c.enabled ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(IDC_SYNC_URI, c.uri.c_str());
    SetDlgItemTextW(IDC_SYNC_DB, c.database.c_str());
    SetDlgItemTextW(IDC_SYNC_PROXY, c.proxy.c_str());
    static_cast<CEdit*>(GetDlgItem(IDC_SYNC_PROXY))->SetCueBanner(L"tự phát hiện (none = không dùng)");
    RefreshStatus();
    SetModified(FALSE);
    return TRUE;
}

void CSyncPage::RefreshStatus()
{
    std::wstring t;
    m_core.Ui().RunGuarded(L"đọc trạng thái đồng bộ", [&] { t = m_core.Cloud().StatusText(); });
    SetDlgItemTextW(IDC_SYNC_STATUS, t.c_str());
}

bool CSyncPage::Collect(OneCloudConfigHolder& out)
{
    CString s;
    GetDlgItemTextW(IDC_SYNC_URI, s);
    out.cfg.uri = s.Trim().GetString();
    GetDlgItemTextW(IDC_SYNC_DB, s);
    out.cfg.database = s.Trim().GetString();
    GetDlgItemTextW(IDC_SYNC_PROXY, s);
    out.cfg.proxy = s.Trim().GetString();
    out.cfg.enabled = IsDlgButtonChecked(IDC_SYNC_ENABLE) == BST_CHECKED;
    if (out.cfg.enabled && out.cfg.uri.empty()) {
        AfxMessageBox(L"Cần chuỗi kết nối MongoDB để bật đồng bộ.", MB_ICONWARNING);
        return false;
    }
    return true;
}

void CSyncPage::OnChanged()
{
    SetModified(TRUE);
}

void CSyncPage::OnShow()
{
    auto* e = static_cast<CEdit*>(GetDlgItem(IDC_SYNC_URI));
    e->SetPasswordChar(IsDlgButtonChecked(IDC_SYNC_SHOW) == BST_CHECKED ? 0 : L'\x25CF');
    e->Invalidate();
}

void CSyncPage::OnLoadEnv()
{
    CFileDialog fd(TRUE, nullptr, nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
                   L"File cấu hình (*.env)|*.env|Mọi file (*.*)|*.*||", this);
    if (fd.DoModal() != IDOK)
        return;
    std::wstring uri;
    if (!m_core.Ui().RunGuarded(L"đọc file .env", [&] { uri = one::CloudSync::ReadEnvFile(fd.GetPathName().GetString()); }))
        return;
    SetDlgItemTextW(IDC_SYNC_URI, uri.c_str());
    CheckDlgButton(IDC_SYNC_ENABLE, BST_CHECKED);
    SetModified(TRUE);
    SetDlgItemTextW(IDC_SYNC_STATUS, L"Đã nạp chuỗi kết nối từ file. Bấm \"Kiểm tra kết nối\" rồi Đồng ý / Áp dụng để lưu.\n"
                                     L"Sau khi lưu, có thể xóa file .env để mật khẩu không nằm ở dạng chữ thường.");
}

void CSyncPage::OnTest()
{
    OneCloudConfigHolder h;
    if (!Collect(h))
        return;
    if (h.cfg.uri.empty()) {
        AfxMessageBox(L"Chưa có chuỗi kết nối.", MB_ICONINFORMATION);
        return;
    }
    CWaitCursor wait;
    SetDlgItemTextW(IDC_SYNC_STATUS, L"Đang kết nối...");
    UpdateWindow();
    std::wstring result;
    try {
        result = m_core.Cloud().TestConnection(h.cfg);
    } catch (const std::exception& e) {
        result = L"Lỗi: " + one::WhatW(e);
    }
    SetDlgItemTextW(IDC_SYNC_STATUS, result.c_str());
}

void CSyncPage::OnSyncNow()
{
    if (!OnApply())
        return;
    if (m_core.Cloud().LoadConfig().uri.empty()) {
        AfxMessageBox(L"Chưa có chuỗi kết nối.", MB_ICONINFORMATION);
        return;
    }
    if (!m_core.Ui().RunGuarded(L"đồng bộ đám mây", [&] {
            if (!m_core.Cloud().StartSync(true))
                throw one::Error(L"Đang có một lần đồng bộ chạy dở, đợi xong rồi thử lại.");
        }))
        return;
    SetDlgItemTextW(IDC_SYNC_STATUS, L"Đang đồng bộ ở chế độ nền... Kết quả sẽ hiện ở thông báo góc màn hình và thanh trạng thái.");
}

BOOL CSyncPage::OnApply()
{
    OneCloudConfigHolder h;
    if (!Collect(h))
        return FALSE;
    if (!m_core.Ui().RunGuarded(L"lưu cấu hình đồng bộ", [&] { m_core.Cloud().SaveConfig(h.cfg); }))
        return FALSE;
    RefreshStatus();
    return CMFCPropertyPage::OnApply();
}

// ===========================================================================
// CProfilePage
// ===========================================================================

BEGIN_MESSAGE_MAP(CProfilePage, CMFCPropertyPage)
    ON_EN_CHANGE(IDC_PF_NAME, &CProfilePage::OnChanged)
    ON_EN_CHANGE(IDC_PF_NICK, &CProfilePage::OnChanged)
    ON_EN_CHANGE(IDC_PF_HEIGHT, &CProfilePage::OnChanged)
    ON_EN_CHANGE(IDC_PF_WEIGHT, &CProfilePage::OnChanged)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_PF_BIRTH, &CProfilePage::OnDateChanged)
END_MESSAGE_MAP()

CProfilePage::CProfilePage(one::CoreHost& core) : CMFCPropertyPage(IDD_SETTINGS_PROFILE), m_core(core)
{
}

namespace {
double ReadNum(CWnd* page, UINT id)
{
    CString s;
    page->GetDlgItemTextW(id, s);
    s.Trim();
    s.Replace(L',', L'.');
    return s.IsEmpty() ? 0 : _wtof(s);
}

one::UserProfile Collect(CWnd* page, const one::UserProfile& base)
{
    one::UserProfile p = base;
    CString s;
    page->GetDlgItemTextW(IDC_PF_NAME, s);
    p.name = s.Trim().GetString();
    page->GetDlgItemTextW(IDC_PF_NICK, s);
    p.nickname = s.Trim().GetString();
    SYSTEMTIME st{};
    if (static_cast<CDateTimeCtrl*>(page->GetDlgItem(IDC_PF_BIRTH))->GetTime(&st) == GDT_VALID)
        p.birthDate = one::Date(st.wYear, st.wMonth, st.wDay);
    else
        p.birthDate = one::Date();
    p.heightCm = ReadNum(page, IDC_PF_HEIGHT);
    p.weightKg = ReadNum(page, IDC_PF_WEIGHT);
    return p;
}
} // namespace

BOOL CProfilePage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    const one::UserProfile p = one::UserProfile::Load(m_core.CoreSettings());
    SetDlgItemTextW(IDC_PF_NAME, p.name.c_str());
    SetDlgItemTextW(IDC_PF_NICK, p.nickname.c_str());
    auto* dtp = static_cast<CDateTimeCtrl*>(GetDlgItem(IDC_PF_BIRTH));
    dtp->SetFormat(L"dd/MM/yyyy");
    if (p.birthDate.IsValid()) {
        SYSTEMTIME st{};
        st.wYear = static_cast<WORD>(p.birthDate.y);
        st.wMonth = static_cast<WORD>(p.birthDate.m);
        st.wDay = static_cast<WORD>(p.birthDate.d);
        dtp->SetTime(&st);
    } else {
        dtp->SetTime(static_cast<SYSTEMTIME*>(nullptr));   // "chưa nhập"
    }
    if (p.heightCm > 0)
        SetDlgItemTextW(IDC_PF_HEIGHT, one::UserProfile::Num(p.heightCm).c_str());
    if (p.weightKg > 0)
        SetDlgItemTextW(IDC_PF_WEIGHT, one::UserProfile::Num(p.weightKg).c_str());
    Preview();
    SetModified(FALSE);
    return TRUE;
}

void CProfilePage::Preview()
{
    const one::UserProfile p = Collect(this, one::UserProfile::Load(m_core.CoreSettings()));
    std::wstring t;
    if (auto age = p.Age())
        t += std::to_wstring(*age) + L" tuổi. ";
    if (auto b = p.Bmi()) {
        t += L"BMI = " + one::UserProfile::NumVi(b->bmi) + L" → " + b->label + L".\r\nCân nặng hợp lý với chiều cao " +
             one::UserProfile::NumVi(p.heightCm, 0) + L" cm: " + one::UserProfile::NumVi(b->minKg) + L" – " +
             one::UserProfile::NumVi(b->maxKg) + L" kg.\r\n" + b->advice;
    } else {
        t += L"Nhập chiều cao (cm) và cân nặng (kg) để tính BMI.";
    }
    SetDlgItemTextW(IDC_PF_RESULT, t.c_str());
}

void CProfilePage::OnChanged()
{
    SetModified(TRUE);
    Preview();
}

void CProfilePage::OnDateChanged(NMHDR*, LRESULT* pResult)
{
    OnChanged();
    *pResult = 0;
}

BOOL CProfilePage::OnApply()
{
    one::UserProfile p = Collect(this, one::UserProfile::Load(m_core.CoreSettings()));
    if ((p.heightCm != 0 && (p.heightCm < 50 || p.heightCm > 260)) || (p.weightKg != 0 && (p.weightKg < 10 || p.weightKg > 400))) {
        AfxMessageBox(L"Chiều cao phải từ 50 đến 260 cm, cân nặng từ 10 đến 400 kg.", MB_ICONWARNING);
        return FALSE;
    }
    if (!m_core.Ui().RunGuarded(L"lưu hồ sơ", [&] {
            p.Save(m_core.CoreSettings());
            m_core.Bus().Publish({ "core.profile.changed", one::kCoreModuleId, one::Json::object() });
        }))
        return FALSE;
    return CMFCPropertyPage::OnApply();
}

// ===========================================================================
// CSettingsSheet
// ===========================================================================

CSettingsSheet::CSettingsSheet(one::CoreHost& core, CWnd* parent)
    : CMFCPropertySheet(L"Cài đặt", parent), m_profilePage(core), m_generalPage(core), m_modulesPage(core), m_syncPage(core)
{
    SetLook(CMFCPropertySheet::PropSheetLook_List, 150);
    AddPage(&m_generalPage);
    AddPage(&m_profilePage);
    AddPage(&m_modulesPage);
    AddPage(&m_syncPage);

    for (one::ModuleEntry* e : core.Modules().Active()) {
        try {
            std::unique_ptr<CPropertyPage> page = e->module->GetSettingsPage();
            if (page) {
                AddPage(page.get());
                m_modulePages.push_back(std::move(page));
            }
        } catch (const std::exception& ex) {
            core.Log().Error(L"Module '" + e->id + L"' lỗi khi tạo trang cài đặt: " + one::WhatW(ex));
        }
    }
}

BOOL CSettingsSheet::OnInitDialog()
{
    const BOOL result = CMFCPropertySheet::OnInitDialog();
    // Nút chuẩn của property sheet lấy chữ theo ngôn ngữ Windows -> đặt lại tiếng Việt.
    constexpr int kApplyNow = 0x3021;   // ID_APPLY_NOW
    if (CWnd* w = GetDlgItem(IDOK)) w->SetWindowTextW(L"Đồng ý");
    if (CWnd* w = GetDlgItem(IDCANCEL)) w->SetWindowTextW(L"Hủy");
    if (CWnd* w = GetDlgItem(kApplyNow)) w->SetWindowTextW(L"Áp dụng");
    return result;
}
