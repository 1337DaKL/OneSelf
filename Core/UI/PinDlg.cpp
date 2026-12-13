#include "pch.h"
#include "PinDlg.h"
#include "Core/Services/PinLock.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

CPinDlg::CPinDlg(CWnd* owner, Mode mode, std::function<bool(const std::wstring&)> verify, std::wstring heading)
    : CFormDlg(owner), m_mode(mode), m_verify(std::move(verify)), m_heading(std::move(heading))
{
}

bool CPinDlg::Gate(one::ISettings& settings)
{
    static bool busy = false;   // tránh mở hai hộp thoại PIN cùng lúc (bấm biểu tượng liên tục)
    if (busy)
        return false;
    busy = true;
    bool ok = false;
    try {
        one::PinLock pin(settings);
        if (!pin.HasPin()) {
            CPinDlg dlg(nullptr, Mode::Create);
            if (dlg.Run() == IDOK) {
                pin.SetPin(dlg.Pin());
                ok = true;
            }
        } else {
            CPinDlg dlg(nullptr, Mode::Enter, [&](const std::wstring& p) { return pin.Verify(p); });
            ok = dlg.Run() == IDOK;
        }
    } catch (const std::exception&) {
        ::MessageBoxW(nullptr, L"Không kiểm tra được mã PIN.", L"OneSelf", MB_OK | MB_ICONWARNING);
    }
    busy = false;
    return ok;
}

INT_PTR CPinDlg::Run()
{
    return one::RunTemplate(*this, m_mode == Mode::Create ? L"OneSelf - Đặt mã PIN" : L"OneSelf - Nhập mã PIN", m_owner);
}

BOOL CPinDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    BeginForm();
    m_lw = S(120);
    m_ex = m_lx + m_lw + S(8);
    m_ew = S(180);
    {
        const std::wstring info = !m_heading.empty() ? m_heading
                                  : (m_mode == Mode::Create ? L"Đặt mã PIN để khóa ứng dụng (chỉ gồm 4 đến 8 chữ số)."
                                                            : L"Nhập mã PIN để mở OneSelf.");
        auto s = std::make_unique<CStatic>();
        s->Create(info.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 2), this);
        s->SetFont(&m_font);
        m_labels.push_back(std::move(s));
        m_y += m_rowH * 2 + S(4);
    }
    auto pinEdit = [&](CEdit& e, UINT id) {
        e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_NUMBER | ES_AUTOHSCROLL,
                   CRect(m_ex, m_y, m_ex + m_ew, m_y + m_rowH), this, id);
        e.SetFont(&m_font);
        e.SetLimitText(8);
    };
    Label(m_mode == Mode::Create ? L"Mã PIN mới:" : L"Mã PIN:");
    pinEdit(m_e1, 1001);
    Next();
    if (m_mode == Mode::Create) {
        Label(L"Nhập lại mã PIN:");
        pinEdit(m_e2, 1002);
        Next();
    }
    {
        auto s = std::make_unique<CStatic>();
        s->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH), this);
        s->SetFont(&m_font);
        m_msg = s.get();
        m_labels.push_back(std::move(s));
        m_y += m_rowH;
    }
    EndForm();
    m_ok.SetWindowTextW(L"Đồng ý");
    // Cửa sổ chính có thể đang ẩn: hộp thoại luôn nổi trên cùng và lấy tiêu điểm.
    SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow();
    m_e1.SetFocus();
    return FALSE;
}

void CPinDlg::OnOK()
{
    CString a, b;
    m_e1.GetWindowTextW(a);
    const std::wstring pin = static_cast<const wchar_t*>(a);
    if (m_mode == Mode::Create) {
        m_e2.GetWindowTextW(b);
        if (!one::PinLock::IsValidFormat(pin)) {
            m_msg->SetWindowTextW(L"Mã PIN phải gồm 4 đến 8 chữ số.");
            m_e1.SetFocus();
            return;
        }
        if (pin != std::wstring(static_cast<const wchar_t*>(b))) {
            m_msg->SetWindowTextW(L"Hai lần nhập chưa giống nhau.");
            m_e2.SetFocus();
            return;
        }
        m_pin = pin;
        CDialog::OnOK();
        return;
    }
    if (m_verify && m_verify(pin)) {
        m_pin = pin;
        CDialog::OnOK();
        return;
    }
    ++m_fails;
    if (m_fails >= 5) {
        AfxMessageBox(L"Sai mã PIN quá nhiều lần. Bấm lại biểu tượng để thử tiếp.", MB_ICONWARNING);
        CDialog::OnCancel();
        return;
    }
    m_msg->SetWindowTextW((L"Sai mã PIN (còn " + std::to_wstring(5 - m_fails) + L" lần thử).").c_str());
    m_e1.SetWindowTextW(L"");
    m_e1.SetFocus();
}
