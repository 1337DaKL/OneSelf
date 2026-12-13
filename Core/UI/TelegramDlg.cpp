#include "pch.h"
#include "TelegramDlg.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
constexpr UINT kIdToken = 1101, kIdChat = 1102, kIdEnable = 1103, kIdTest = 1104, kIdDaily = 1105, kIdTime = 1106, kIdSendReminder = 1107;
}

BEGIN_MESSAGE_MAP(CTelegramDlg, CDialog)
    ON_BN_CLICKED(kIdTest, &CTelegramDlg::OnTest)
    ON_BN_CLICKED(kIdSendReminder, &CTelegramDlg::OnSendReminder)
END_MESSAGE_MAP()

CTelegramDlg::CTelegramDlg(CWnd* owner, one::CoreHost& core) : CFormDlg(owner), m_core(core) {}

INT_PTR CTelegramDlg::Run()
{
    return one::RunTemplate(*this, L"Bot Telegram", m_owner);
}

BOOL CTelegramDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    BeginForm();
    m_lw = S(140);
    m_ex = m_lx + m_lw + S(8);
    m_ew = S(360);

    const one::TelegramConfig cfg = m_core.Telegram().LoadConfig();

    Label(L"Token bot:");
    Edit(m_token, kIdToken);
    m_token.SendMessage(EM_SETPASSWORDCHAR, L'*', 0);   // token là bí mật: không hiện rõ
    m_token.SetWindowTextW(cfg.token.c_str());
    m_token.SetCueBanner(L"dán token lấy từ @BotFather", FALSE);
    Next();
    Label(L"Chat ID của bạn:");
    Edit(m_chat, kIdChat);
    m_chat.SetWindowTextW(cfg.chatId.c_str());
    m_chat.SetCueBanner(L"nhắn /start cho bot để biết số này", FALSE);
    Next();

    m_enable.Create(L"Bật: nhận tin Thu / Chi từ Telegram khi có mạng", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(m_ex, m_y, m_ex + m_ew, m_y + m_rowH), this, kIdEnable);
    m_enable.SetFont(&m_font);
    m_enable.SetCheck(cfg.enabled ? BST_CHECKED : BST_UNCHECKED);
    Next();

    m_daily.Create(L"Mỗi sáng nhắc nhập thu chi lúc:", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(m_ex, m_y, m_ex + S(250), m_y + m_rowH), this, kIdDaily);
    m_daily.SetFont(&m_font);
    m_daily.SetCheck(cfg.daily ? BST_CHECKED : BST_UNCHECKED);
    m_time.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_CENTER, CRect(m_ex + S(258), m_y, m_ex + S(258) + S(70), m_y + m_rowH), this, kIdTime);
    m_time.SetFont(&m_font);
    wchar_t hm[16];
    swprintf_s(hm, L"%02d:%02d", cfg.dailyMinute / 60, cfg.dailyMinute % 60);
    m_time.SetWindowTextW(hm);
    Next();

    auto info = [&](const wchar_t* text, int lines) {
        auto s = std::make_unique<CStatic>();
        s->Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * lines), this);
        s->SetFont(&m_font);
        CStatic* p = s.get();
        m_labels.push_back(std::move(s));
        m_y += m_rowH * lines + S(6);
        return p;
    };
    info(L"Cách làm: (1) Nhắn @BotFather trên Telegram, gõ /newbot để tạo bot và lấy token.\n"
         L"(2) Nhắn /start cho bot của bạn: bot trả lời Chat ID, nhập số đó vào ô trên.\n"
         L"(3) Ghi nhanh: \"T 10000 N nguồn MT mô tả\" (thu) hoặc \"C 50000 Q1 MT mô tả\" (chi, Q1 = quỹ số 1).\n"
         L"Chỉ nhận tin từ đúng Chat ID của bạn. Tin chưa nhận Telegram chỉ giữ khoảng 24 giờ.", 5);

    m_test.Create(L"Kiểm tra kết nối", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(m_ex, m_y, m_ex + S(150), m_y + S(30)), this, kIdTest);
    m_test.SetFont(&m_font);
    m_sendReminder.Create(L"Gửi thử lời nhắc ngay", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(m_ex + S(160), m_y, m_ex + S(160) + S(190), m_y + S(30)), this, kIdSendReminder);
    m_sendReminder.SetFont(&m_font);
    m_y += S(30) + S(8);
    const std::wstring st = m_core.Telegram().Status();
    m_status = info((L"Trạng thái: " + st).c_str(), 2);

    EndForm();
    return TRUE;
}

void CTelegramDlg::OnTest()
{
    one::TelegramConfig cfg;
    cfg.token = one::GetText(m_token);
    CWaitCursor wait;
    std::wstring text;
    try {
        text = L"Kết nối được, bot: " + m_core.Telegram().Test(cfg);
    } catch (const std::exception& ex) {
        text = L"Không kết nối được: " + one::WhatW(ex);
    }
    if (m_status)
        m_status->SetWindowTextW(text.c_str());
}

void CTelegramDlg::OnSendReminder()
{
    // Gửi thử bằng cấu hình ĐÃ LƯU (nhớ bấm Lưu trước): bot đang chạy và đã có Chat ID thì lời nhắc tới Telegram sau vài giây.
    const one::TelegramConfig saved = m_core.Telegram().LoadConfig();
    std::wstring text;
    if (!saved.enabled || saved.token.empty() || saved.chatId.empty())
        text = L"Chưa gửi được: bấm Lưu trước với token, Chat ID và ô Bật.";
    else {
        m_core.Bus().Publish({ "telegram.daily.reminder", L"core", one::Json{ { "date", one::ToUtf8(one::Date::Today().ToIsoW()) } } });
        text = L"Đã đưa lời nhắc vào hàng chờ; vài giây nữa kiểm tra Telegram.";
    }
    if (m_status)
        m_status->SetWindowTextW(text.c_str());
}

void CTelegramDlg::OnOK()
{
    one::TelegramConfig cfg;
    cfg.token = one::GetText(m_token);
    cfg.chatId = one::GetText(m_chat);
    cfg.enabled = m_enable.GetCheck() == BST_CHECKED;
    cfg.daily = m_daily.GetCheck() == BST_CHECKED;
    {
        int h = -1, mi = -1;
        const std::wstring t = one::GetText(m_time);
        if (swscanf_s(t.c_str(), L"%d:%d", &h, &mi) != 2 || h < 0 || h > 23 || mi < 0 || mi > 59) {
            AfxMessageBox(L"Giờ nhắc chưa đúng. Nhập dạng 08:00 (giờ:phút, 24 giờ).", MB_ICONINFORMATION);
            m_time.SetFocus();
            return;
        }
        cfg.dailyMinute = h * 60 + mi;
    }
    if (cfg.enabled && cfg.chatId.find_first_not_of(L" \t") == std::wstring::npos &&
        AfxMessageBox(L"Chưa nhập Chat ID nên bot sẽ không nhận tin của ai.\nBot chỉ trả lời Chat ID khi bạn nhắn /start. Vẫn lưu?", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (!m_core.Ui().RunGuarded(L"lưu cấu hình bot Telegram", [&] {
            m_core.Telegram().SaveConfig(cfg);
            m_core.Telegram().Restart();
        }))
        return;
    CDialog::OnOK();
}
