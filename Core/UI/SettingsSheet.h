#pragma once
// Hộp thoại Cài đặt: trang "Module" (bật/tắt, thứ tự) + trang cài đặt riêng của từng module.

#include <memory>
#include <string>
#include <vector>
#include "Resource.h"

namespace one { class CoreHost; }

class CModulesPage : public CMFCPropertyPage {
public:
    explicit CModulesPage(one::CoreHost& core);
    enum { IDD = IDD_SETTINGS_MODULES };

protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    void DoDataExchange(CDataExchange* pDX) override;
    afx_msg void OnMoveUp();
    afx_msg void OnMoveDown();
    afx_msg void OnItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    struct Row {
        std::wstring id, name, source;
        bool enabled = true;
        bool originalEnabled = true;
    };
    void LoadRows();
    void FillList(int select);
    void ReadChecks();
    void Move(int delta);
    std::wstring StatusText(const std::wstring& id) const;

    one::CoreHost&   m_core;
    CListCtrl        m_list;
    std::vector<Row> m_rows;
    bool             m_filling = false;
};

// Trang "Chung": chạy ngầm ở khay, khởi động cùng Windows, thông báo, tự sao lưu.
class CGeneralPage : public CMFCPropertyPage {
public:
    explicit CGeneralPage(one::CoreHost& core);
    enum { IDD = IDD_SETTINGS_GENERAL };

    // Khóa HKCU\...\Run của OneSelf (chạy ngầm với tham số /tray).
    static bool IsStartupEnabled();
    static void SetStartupEnabled(bool enabled);

protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChanged();
    DECLARE_MESSAGE_MAP()

private:
    one::CoreHost& m_core;
};

// Trang "Đồng bộ đám mây": MongoDB Atlas, 1 lần/ngày.
class CSyncPage : public CMFCPropertyPage {
public:
    explicit CSyncPage(one::CoreHost& core);
    enum { IDD = IDD_SETTINGS_SYNC };

protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChanged();
    afx_msg void OnLoadEnv();
    afx_msg void OnShow();
    afx_msg void OnTest();
    afx_msg void OnSyncNow();
    DECLARE_MESSAGE_MAP()

private:
    bool Collect(struct OneCloudConfigHolder& out);
    void RefreshStatus();
    one::CoreHost& m_core;
};

// Trang "Hồ sơ cá nhân": tên, biệt danh, ngày sinh, chiều cao, cân nặng -> BMI trên Tổng quan.
class CProfilePage : public CMFCPropertyPage {
public:
    explicit CProfilePage(one::CoreHost& core);
    enum { IDD = IDD_SETTINGS_PROFILE };

protected:
    BOOL OnInitDialog() override;
    BOOL OnApply() override;
    afx_msg void OnChanged();
    afx_msg void OnDateChanged(NMHDR*, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    void Preview();
    one::CoreHost& m_core;
};

class CSettingsSheet : public CMFCPropertySheet {
public:
    CSettingsSheet(one::CoreHost& core, CWnd* parent);

protected:
    BOOL OnInitDialog() override;

private:
    CProfilePage                                m_profilePage;
    CGeneralPage                                m_generalPage;
    CModulesPage                                m_modulesPage;
    CSyncPage                                   m_syncPage;
    std::vector<std::unique_ptr<CPropertyPage>> m_modulePages;
};
