#pragma once
// Hộp thoại mã PIN: nhập (kiểm tra bằng hàm do bên gọi đưa vào) hoặc đặt mới (nhập hai lần). Luôn nổi trên cùng vì cửa sổ chính có thể đang ẩn.

#include <functional>
#include <string>
#include "Core/Sdk/FormDlg.h"
#include "Core/Sdk/ISettings.h"

class CPinDlg : public one::CFormDlg {
public:
    enum class Mode { Enter, Create };
    // verify: Mode::Enter - trả true nếu PIN đúng. Sai quá 5 lần thì tự đóng (Hủy).
    CPinDlg(CWnd* owner, Mode mode, std::function<bool(const std::wstring&)> verify = {}, std::wstring heading = L"");
    const std::wstring& Pin() const { return m_pin; }
    INT_PTR Run();

    // Cổng PIN dùng khi mở ứng dụng: chưa có PIN thì đặt mới, có rồi thì hỏi. true = được mở. Gọi được trước khi có cửa sổ chính.
    static bool Gate(one::ISettings& settings);

protected:
    BOOL OnInitDialog() override;
    void OnOK() override;

private:
    Mode         m_mode;
    std::function<bool(const std::wstring&)> m_verify;
    std::wstring m_heading, m_pin;
    CEdit        m_e1, m_e2;
    CStatic*     m_msg = nullptr;
    int          m_fails = 0;
};
