#pragma once
// Hộp thoại cài đặt bot Telegram: token, Chat ID, bật/tắt nhận tin, kiểm tra kết nối.

#include "Core/Sdk/FormDlg.h"

namespace one { class CoreHost; }

class CTelegramDlg : public one::CFormDlg {
public:
    CTelegramDlg(CWnd* owner, one::CoreHost& core);
    INT_PTR Run();

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    afx_msg void OnTest();
    afx_msg void OnSendReminder();
    DECLARE_MESSAGE_MAP()

private:
    one::CoreHost& m_core;
    CEdit          m_token, m_chat, m_time;
    CButton        m_enable, m_daily, m_test, m_sendReminder;
    CStatic*       m_status = nullptr;
};
