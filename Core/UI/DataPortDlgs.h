#pragma once
// Hộp thoại Nhập JSON, Xuất JSON và Nạp dữ liệu mẫu (seed).

#include <string>
#include <vector>
#include "Resource.h"
#include "Core/Services/JsonPortService.h"

namespace one { class CoreHost; }

class CImportDlg : public CDialogEx {
public:
    CImportDlg(one::CoreHost& core, one::ImportFile file, CWnd* parent);
    enum { IDD = IDD_IMPORT };
    bool Imported() const { return m_imported; }

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnPreview();
    DECLARE_MESSAGE_MAP()

private:
    std::vector<std::wstring> SelectedModules() const;
    one::ImportMode           Mode() const;
    void                      Run(bool dryRun);

    one::CoreHost&   m_core;
    one::ImportFile  m_file;
    CListCtrl        m_list;
    bool             m_imported = false;
};

class CExportDlg : public CDialogEx {
public:
    CExportDlg(one::CoreHost& core, CWnd* parent);
    enum { IDD = IDD_EXPORT };

    std::vector<std::wstring> modules;
    one::ExportOptions        options;

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;

private:
    one::CoreHost&            m_core;
    CListCtrl                 m_list;
    std::vector<std::wstring> m_ids;
};

class CSeedDlg : public CDialogEx {
public:
    CSeedDlg(one::CoreHost& core, bool firstRun, CWnd* parent);
    enum { IDD = IDD_SEED };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;

private:
    one::CoreHost&             m_core;
    bool                       m_firstRun;
    CListCtrl                  m_list;
    std::vector<one::SeedFile> m_seeds;
};
