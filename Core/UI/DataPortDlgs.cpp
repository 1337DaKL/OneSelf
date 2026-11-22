#include "pch.h"
#include "Core/UI/DataPortDlgs.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"

namespace {

void SetupCheckList(CListCtrl& list, std::initializer_list<std::pair<const wchar_t*, int>> cols)
{
    list.SetExtendedStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    CRect rc;
    list.GetClientRect(&rc);
    const int w = rc.Width() - ::GetSystemMetrics(SM_CXVSCROLL);
    int i = 0;
    for (const auto& c : cols)
        list.InsertColumn(i++, c.first, LVCFMT_LEFT, w * c.second / 100);
}

std::wstring Join(const std::vector<std::wstring>& v, const wchar_t* sep)
{
    std::wstring s;
    for (const auto& x : v)
        s += (s.empty() ? L"" : sep) + x;
    return s;
}

} // namespace

// ===========================================================================
// CImportDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CImportDlg, CDialogEx)
    ON_BN_CLICKED(IDC_IMP_PREVIEW, &CImportDlg::OnPreview)
END_MESSAGE_MAP()

CImportDlg::CImportDlg(one::CoreHost& core, one::ImportFile file, CWnd* parent)
    : CDialogEx(IDD_IMPORT, parent), m_core(core), m_file(std::move(file))
{
}

BOOL CImportDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    std::wstring info = L"File: " + m_file.path;
    if (!m_file.exportedAt.empty())
        info += L"\r\nXuất lúc: " + m_file.exportedAt + (m_file.app.empty() ? L"" : L"  (" + m_file.app + L")");
    SetDlgItemTextW(IDC_IMP_INFO, info.c_str());

    m_list.SubclassDlgItem(IDC_IMP_MODULES, this);
    SetupCheckList(m_list, { { L"Module", 40 }, { L"Trạng thái", 60 } });
    one::JsonPortService port(m_core);
    for (int i = 0; i < static_cast<int>(m_file.moduleIds.size()); ++i) {
        const std::wstring& id = m_file.moduleIds[static_cast<size_t>(i)];
        const bool ok = port.IsAvailable(id);
        m_list.InsertItem(i, port.ModuleName(id).c_str());
        m_list.SetItemText(i, 1, ok ? L"Sẵn sàng" : L"Chưa có / đang tắt — sẽ bỏ qua");
        m_list.SetCheck(i, ok);
    }
    CheckRadioButton(IDC_IMP_MERGE, IDC_IMP_REPLACE, IDC_IMP_MERGE);
    SetDlgItemTextW(IDC_IMP_REPORT, L"Bấm \"Xem trước\" để kiểm tra file mà chưa ghi gì vào CSDL.");
    return TRUE;
}

std::vector<std::wstring> CImportDlg::SelectedModules() const
{
    std::vector<std::wstring> out;
    for (int i = 0; i < m_list.GetItemCount(); ++i)
        if (m_list.GetCheck(i))
            out.push_back(m_file.moduleIds[static_cast<size_t>(i)]);
    return out;
}

one::ImportMode CImportDlg::Mode() const
{
    return IsDlgButtonChecked(IDC_IMP_REPLACE) == BST_CHECKED ? one::ImportMode::Replace : one::ImportMode::Merge;
}

void CImportDlg::Run(bool dryRun)
{
    const auto modules = SelectedModules();
    if (modules.empty()) {
        AfxMessageBox(L"Chọn ít nhất một module để nhập.", MB_ICONINFORMATION);
        return;
    }
    CWaitCursor wait;
    one::JsonPortService port(m_core);
    const one::ImportResult r = port.Import(m_file, modules, Mode(), dryRun);
    SetDlgItemTextW(IDC_IMP_REPORT, r.Text().c_str());
    if (r.committed) {
        m_imported = true;
        GetDlgItem(IDOK)->EnableWindow(FALSE);
        GetDlgItem(IDC_IMP_PREVIEW)->EnableWindow(FALSE);
        SetDlgItemTextW(IDCANCEL, L"Xong");
    }
}

void CImportDlg::OnPreview()
{
    Run(true);
}

void CImportDlg::OnOK()
{
    if (Mode() == one::ImportMode::Replace) {
        std::vector<std::wstring> names;
        one::JsonPortService port(m_core);
        for (const auto& id : SelectedModules())
            names.push_back(port.ModuleName(id));
        const std::wstring msg = L"Chế độ THAY THẾ sẽ xóa toàn bộ dữ liệu hiện có của: " + Join(names, L", ") +
                                 L" rồi nạp lại từ file.\n\nCSDL được sao lưu tự động trước khi nhập. Tiếp tục?";
        if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
    }
    Run(false);   // không đóng hộp thoại: để người dùng đọc báo cáo
}

// ===========================================================================
// CExportDlg
// ===========================================================================

CExportDlg::CExportDlg(one::CoreHost& core, CWnd* parent) : CDialogEx(IDD_EXPORT, parent), m_core(core)
{
}

BOOL CExportDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_list.SubclassDlgItem(IDC_EXP_MODULES, this);
    SetupCheckList(m_list, { { L"Module", 100 } });
    int i = 0;
    for (one::ModuleEntry* e : m_core.Modules().Active()) {
        m_ids.push_back(e->id);
        m_list.InsertItem(i, e->displayName.c_str());
        m_list.SetCheck(i, TRUE);
        ++i;
    }
    CheckDlgButton(IDC_EXP_ARCHIVED, BST_CHECKED);
    CheckDlgButton(IDC_EXP_HISTORY, BST_CHECKED);
    return TRUE;
}

void CExportDlg::OnOK()
{
    modules.clear();
    for (int i = 0; i < m_list.GetItemCount(); ++i)
        if (m_list.GetCheck(i))
            modules.push_back(m_ids[static_cast<size_t>(i)]);
    if (modules.empty()) {
        AfxMessageBox(L"Chọn ít nhất một module để xuất.", MB_ICONINFORMATION);
        return;
    }
    options.includeArchived = IsDlgButtonChecked(IDC_EXP_ARCHIVED) == BST_CHECKED;
    options.includeHistory = IsDlgButtonChecked(IDC_EXP_HISTORY) == BST_CHECKED;
    CDialogEx::OnOK();
}

// ===========================================================================
// CSeedDlg
// ===========================================================================

CSeedDlg::CSeedDlg(one::CoreHost& core, bool firstRun, CWnd* parent)
    : CDialogEx(IDD_SEED, parent), m_core(core), m_firstRun(firstRun)
{
}

BOOL CSeedDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    if (m_firstRun) {
        SetWindowTextW(L"Chào mừng đến với OneSelf");
        SetDlgItemTextW(IDC_SEED_INFO,
                        L"Đây là lần chạy đầu tiên. Bạn có muốn nạp dữ liệu mẫu (kế hoạch, tài chính, học tập) từ "
                        L"thư mục seed không? Sau này có thể nạp lại ở menu Tệp → Nạp dữ liệu mẫu, hoặc sửa file "
                        L"JSON rồi dùng Tệp → Nhập dữ liệu từ JSON.");
        SetDlgItemTextW(IDCANCEL, L"Bỏ qua");
    } else {
        SetDlgItemTextW(IDC_SEED_INFO,
                        L"Chọn file dữ liệu mẫu cần nạp. Dữ liệu được GỘP theo id: mục đã có sẽ được cập nhật theo "
                        L"file, mục khác giữ nguyên. CSDL được sao lưu tự động trước khi nạp.");
    }
    m_list.SubclassDlgItem(IDC_SEED_LIST, this);
    SetupCheckList(m_list, { { L"File", 38 }, { L"Module", 30 }, { L"Ghi chú", 32 } });

    one::JsonPortService port(m_core);
    m_seeds = port.ListSeeds();
    for (int i = 0; i < static_cast<int>(m_seeds.size()); ++i) {
        const auto& s = m_seeds[static_cast<size_t>(i)];
        std::vector<std::wstring> names, missing;
        for (const auto& id : s.moduleIds) {
            names.push_back(port.ModuleName(id));
            if (!port.IsAvailable(id))
                missing.push_back(port.ModuleName(id));
        }
        m_list.InsertItem(i, s.fileName.c_str());
        m_list.SetItemText(i, 1, Join(names, L", ").c_str());
        std::wstring note = L"Sẵn sàng";
        if (!s.error.empty())
            note = L"File lỗi: " + s.error;
        else if (!missing.empty())
            note = L"Chưa có module: " + Join(missing, L", ") + L" (bỏ qua phần đó)";
        m_list.SetItemText(i, 2, note.c_str());
        m_list.SetCheck(i, s.error.empty() && missing.size() < s.moduleIds.size());
    }
    if (m_seeds.empty()) {
        m_list.InsertItem(0, L"(không tìm thấy file nào trong thư mục seed)");
        GetDlgItem(IDOK)->EnableWindow(FALSE);
    }
    return TRUE;
}

void CSeedDlg::OnOK()
{
    one::JsonPortService port(m_core);
    std::wstring report;
    bool anyError = false;
    CWaitCursor wait;
    for (int i = 0; i < static_cast<int>(m_seeds.size()); ++i) {
        if (!m_list.GetCheck(i))
            continue;
        const auto& s = m_seeds[static_cast<size_t>(i)];
        try {
            const one::ImportFile f = port.Load(s.path);
            const one::ImportResult r = port.Import(f, f.moduleIds, one::ImportMode::Merge, false);
            report += L"=== " + s.fileName + L" ===\r\n" + r.Text() + L"\r\n";
            anyError = anyError || r.hasErrors;
        } catch (const std::exception& e) {
            report += L"=== " + s.fileName + L" ===\r\nLỖI: " + one::WhatW(e) + L"\r\n\r\n";
            anyError = true;
        }
    }
    if (!report.empty()) {
        // Báo cáo có thể dài: hiện tóm tắt + ghi log đầy đủ.
        m_core.Log().Info(L"Nạp dữ liệu mẫu:\r\n" + report);
        std::wstring shortText = report.size() > 1800 ? report.substr(0, 1800) + L"\r\n..." : report;
        AfxMessageBox(shortText.c_str(), anyError ? MB_ICONWARNING : MB_ICONINFORMATION);
    }
    CDialogEx::OnOK();
}
