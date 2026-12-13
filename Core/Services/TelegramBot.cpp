#include "pch.h"
#include "Core/Services/TelegramBot.h"
#include "Core/Services/CoreHost.h"
#include "Core/Services/CloudSync.h"
#include "Core/Services/IShell.h"
#include "Core/Services/ReminderScheduler.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <winhttp.h>
#include <ctime>

#pragma comment(lib, "winhttp.lib")

namespace one {

namespace {

constexpr int kPollSeconds = 6;          // long polling ngắn để Stop() và tin trả lời không phải chờ lâu
constexpr int kRetryMilliseconds = 30000;

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET v = nullptr) : h(v) {}
    ~Handle() { if (h) ::WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

std::wstring Trim(std::wstring s)
{
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    while (!s.empty() && iswspace(s.front()))
        s.erase(s.begin());
    return s;
}

// Gọi một hàm của Bot API. body != nullptr -> POST JSON. Không bao giờ đưa token vào thông báo lỗi.
std::string Http(HINTERNET session, const std::string& token, const std::string& method, const std::string& query, const std::string* body, int& status)
{
    status = 0;
    Handle conn(::WinHttpConnect(session, L"api.telegram.org", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!conn.h)
        throw Error(L"Không kết nối được tới Telegram");
    const std::wstring path = L"/bot" + FromUtf8(token) + L"/" + FromUtf8(method) + (query.empty() ? L"" : L"?" + FromUtf8(query));
    Handle req(::WinHttpOpenRequest(conn.h, body ? L"POST" : L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!req.h)
        throw Error(L"Không tạo được yêu cầu tới Telegram");
    ::WinHttpSetTimeouts(req.h, 10000, 10000, 15000, (kPollSeconds + 20) * 1000);
    const wchar_t* headers = body ? L"Content-Type: application/json; charset=utf-8" : WINHTTP_NO_ADDITIONAL_HEADERS;
    const DWORD blen = body ? static_cast<DWORD>(body->size()) : 0;
    if (!::WinHttpSendRequest(req.h, headers, body ? static_cast<DWORD>(-1) : 0, body ? const_cast<char*>(body->data()) : WINHTTP_NO_REQUEST_DATA, blen, blen, 0) ||
        !::WinHttpReceiveResponse(req.h, nullptr))
        throw Error(L"Không có kết nối tới Telegram (kiểm tra mạng)");
    DWORD code = 0, len = sizeof(code);
    ::WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
    status = static_cast<int>(code);
    std::string out;
    for (;;) {
        DWORD avail = 0;
        if (!::WinHttpQueryDataAvailable(req.h, &avail) || avail == 0)
            break;
        std::string chunk(avail, '\0');
        DWORD got = 0;
        if (!::WinHttpReadData(req.h, chunk.data(), avail, &got) || got == 0)
            break;
        out.append(chunk, 0, got);
        if (out.size() > 4 * 1024 * 1024)
            break;
    }
    return out;
}

bool ValidToken(const std::wstring& t)
{
    const size_t colon = t.find(L':');
    if (colon == std::wstring::npos || colon < 5 || t.size() < colon + 20)
        return false;
    for (size_t i = 0; i < colon; ++i)
        if (!iswdigit(t[i]))
            return false;
    for (size_t i = colon + 1; i < t.size(); ++i)
        if (!(iswalnum(t[i]) || t[i] == L'_' || t[i] == L'-'))
            return false;
    return true;
}

bool ValidChat(const std::wstring& c)
{
    if (c.empty())
        return true;
    size_t i = c[0] == L'-' ? 1 : 0;
    if (i >= c.size() || c.size() > 20)
        return false;
    for (; i < c.size(); ++i)
        if (!iswdigit(c[i]))
            return false;
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Cấu hình
// ---------------------------------------------------------------------------

TelegramConfig TelegramBot::LoadConfig()
{
    ISettings& s = core_.CoreSettings();
    TelegramConfig c;
    c.enabled = s.GetBool("telegram.enabled", false);
    c.chatId = s.GetString("telegram.chat");
    c.token = CloudSync::Unprotect(s.GetString("state.telegram.token"));
    c.daily = s.GetBool("telegram.daily", true);
    c.dailyMinute = static_cast<int>(s.GetInt("telegram.dailyMinute", 8 * 60));
    return c;
}

void TelegramBot::SaveConfig(const TelegramConfig& cfg)
{
    const std::wstring token = Trim(cfg.token), chat = Trim(cfg.chatId);
    if (!token.empty() && !ValidToken(token))
        throw Error(L"Token chưa đúng dạng. Token có dạng 123456789:AAH... (lấy từ @BotFather).");
    if (!ValidChat(chat))
        throw Error(L"Chat ID chỉ gồm chữ số (có thể có dấu - ở đầu).");
    if (cfg.dailyMinute < 0 || cfg.dailyMinute >= 24 * 60)
        throw Error(L"Giờ nhắc chưa đúng (ví dụ 08:00).");
    ISettings& s = core_.CoreSettings();
    s.SetBool("telegram.daily", cfg.daily);
    s.SetInt("telegram.dailyMinute", cfg.dailyMinute);
    s.SetBool("telegram.enabled", cfg.enabled && !token.empty());
    s.SetString("telegram.chat", chat);
    s.SetString("state.telegram.token", CloudSync::Protect(token));
}

void TelegramBot::SetStatus(const std::wstring& text)
{
    std::lock_guard<std::mutex> lk(mu_);
    status_ = text;
}

std::wstring TelegramBot::Status()
{
    std::lock_guard<std::mutex> lk(mu_);
    return status_;
}

// ---------------------------------------------------------------------------
// Vòng đời
// ---------------------------------------------------------------------------

void TelegramBot::Start()
{
    if (running_)
        return;
    const TelegramConfig cfg = LoadConfig();
    if (!cfg.enabled || cfg.token.empty()) {
        SetStatus(L"Chưa bật");
        return;
    }
    IShell* shell = core_.Shell();
    CWnd* w = shell ? shell->MainWindow() : nullptr;
    wnd_ = w ? w->GetSafeHwnd() : nullptr;
    stop_ = false;
    sendSub_ = core_.Bus().Subscribe("telegram.send", [this](const Event& e) {
        Send(JsonGetWString(e.payload, "chat"), JsonGetWString(e.payload, "text"));
    });
    const int64_t offset = core_.CoreSettings().GetInt("state.telegram.offset", 0);
    SetStatus(L"Đang kết nối...");
    running_ = true;
    thread_ = std::thread([this, tok = ToUtf8(cfg.token), chat = ToUtf8(cfg.chatId), offset] { Worker(tok, chat, offset); });
}

void TelegramBot::Stop()
{
    stop_ = true;
    cv_.notify_all();
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (session_) {
            ::WinHttpCloseHandle(static_cast<HINTERNET>(session_));   // ngắt yêu cầu đang chờ
            session_ = nullptr;
        }
    }
    if (thread_.joinable())
        thread_.join();
    running_ = false;
    sendSub_.Reset();
}

void TelegramBot::Send(const std::wstring& chat, const std::wstring& text)
{
    if (text.empty())
        return;
    std::wstring to = chat;
    if (to.empty())
        to = core_.CoreSettings().GetString("telegram.chat");
    if (to.empty())
        return;
    std::lock_guard<std::mutex> lk(mu_);
    if (outbox_.size() < 50)
        outbox_.push_back({ to, text });
}

void TelegramBot::Tick(const LocalTime& now)
{
    if (!running_)
        return;
    ISettings& s = core_.CoreSettings();
    if (!s.GetBool("telegram.daily", true) || s.GetString("telegram.chat").empty())
        return;
    if (now.minute < s.GetInt("telegram.dailyMinute", 8 * 60))
        return;
    const std::wstring today = now.date.ToIsoW();
    if (s.GetString("state.telegram.lastDaily") == today)
        return;   // hôm nay đã nhắc rồi
    s.SetString("state.telegram.lastDaily", today);
    core_.Bus().Publish({ "telegram.daily.reminder", L"core", Json{ { "date", ToUtf8(today) } } });
}

void TelegramBot::Drain()
{
    for (;;) {
        Inbound m;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (inbox_.empty())
                break;
            m = std::move(inbox_.front());
            inbox_.pop_front();
        }
        core_.CoreSettings().SetString("state.telegram.offset", std::to_wstring(m.updateId + 1));
        Json p{ { "chat", ToUtf8(m.chat) }, { "text", ToUtf8(m.text) }, { "date", ToUtf8(m.date) }, { "time", ToUtf8(m.time) }, { "id", m.messageId } };
        core_.Bus().Publish({ "telegram.message.received", L"core", std::move(p) });
    }
}

// ---------------------------------------------------------------------------
// Luồng nền
// ---------------------------------------------------------------------------

void TelegramBot::Worker(std::string token, std::string chat, int64_t offset)
{
    HINTERNET session = ::WinHttpOpen(L"OneSelf", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    {
        std::lock_guard<std::mutex> lk(mu_);
        session_ = session;
    }
    auto waitFor = [&](int ms) {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait_for(lk, std::chrono::milliseconds(ms), [&] { return stop_.load(); });
    };
    auto sendNow = [&](const std::string& to, const std::wstring& text) {
        Json body{ { "chat_id", to }, { "text", ToUtf8(text) } };
        const std::string b = body.dump();
        int code = 0;
        Http(session, token, "sendMessage", "", &b, code);
    };

    while (!stop_ && session) {
        try {
            for (;;) {
                Outbound o;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    if (outbox_.empty())
                        break;
                    o = std::move(outbox_.front());
                    outbox_.pop_front();
                }
                try {
                    sendNow(ToUtf8(o.chat), o.text);
                } catch (const std::exception&) {
                    // tin trả lời lỗi thì bỏ qua, không chặn việc nhận tin
                }
            }
            if (stop_)
                break;

            int code = 0;
            const std::string resp = Http(session, token, "getUpdates",
                                          "timeout=" + std::to_string(kPollSeconds) + "&offset=" + std::to_string(offset) + "&allowed_updates=%5B%22message%22%5D", nullptr, code);
            if (stop_)
                break;
            if (code == 401 || code == 404) {
                SetStatus(L"Token không đúng — kiểm tra lại với @BotFather");
                waitFor(60000);
                continue;
            }
            if (code == 409) {
                SetStatus(L"Bot đang được dùng ở nơi khác (webhook hoặc một ứng dụng khác đang nhận tin)");
                waitFor(kRetryMilliseconds);
                continue;
            }
            if (code != 200)
                throw Error(L"Telegram trả mã lỗi " + std::to_wstring(code));
            Json j = Json::parse(resp, nullptr, false);
            if (j.is_discarded() || !j.value("ok", false) || !j.contains("result") || !j["result"].is_array())
                throw Error(L"Phản hồi Telegram không hợp lệ");

            bool queued = false;
            for (const auto& u : j["result"]) {
                const int64_t uid = u.value("update_id", static_cast<int64_t>(0));
                if (uid >= offset)
                    offset = uid + 1;
                if (!u.contains("message") || !u["message"].is_object())
                    continue;
                const Json& m = u["message"];
                if (!m.contains("chat") || !m["chat"].is_object() || !m["chat"].contains("id"))
                    continue;
                const std::string from = std::to_string(m["chat"]["id"].get<int64_t>());
                const std::wstring text = m.contains("text") && m["text"].is_string() ? FromUtf8(m["text"].get<std::string>()) : std::wstring();
                if (chat.empty() || from != chat) {
                    // Người lạ (hoặc chưa cấu hình): chỉ trả lời Chat ID khi họ nhắn /start hoặc khi app chưa có Chat ID nào.
                    if (chat.empty() || text.rfind(L"/start", 0) == 0)
                        sendNow(from, L"Chat ID của bạn là: " + FromUtf8(from) + L"\nVào OneSelf > Công cụ > Bot Telegram và nhập số này vào ô Chat ID để cho phép bot nhận tin của bạn.");
                    continue;
                }
                if (text.empty())
                    continue;
                if (text.rfind(L"/start", 0) == 0) {
                    sendNow(from, L"OneSelf đã kết nối ✅\nGhi nhanh: \"T 10000 N nguồn MT mô tả\" (thu) hoặc \"C 50000 Q1 MT mô tả\" (chi, Q1 = quỹ số 1). Mã quỹ có trong tin nhắn nhắc mỗi sáng.");
                    continue;
                }
                Inbound in;
                in.updateId = uid;
                in.chat = FromUtf8(from);
                in.text = text;
                in.messageId = m.value("message_id", static_cast<int64_t>(0));
                const time_t t = static_cast<time_t>(m.value("date", static_cast<int64_t>(0)));
                tm lt{};
                if (t > 0 && localtime_s(&lt, &t) == 0) {
                    wchar_t b[32];
                    swprintf_s(b, L"%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
                    in.date = b;
                    swprintf_s(b, L"%02d:%02d", lt.tm_hour, lt.tm_min);
                    in.time = b;
                }
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    inbox_.push_back(std::move(in));
                }
                queued = true;
            }
            SetStatus(L"Đang chạy");
            if (queued && wnd_ && ::IsWindow(wnd_))
                ::PostMessageW(wnd_, kMessage, 0, 0);
        } catch (const std::exception& ex) {
            if (stop_)
                break;
            SetStatus(L"Chưa kết nối được: " + WhatW(ex));
            waitFor(kRetryMilliseconds);
        }
    }
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (session_ == session && session)
            ::WinHttpCloseHandle(session);
        session_ = nullptr;
    }
}

std::wstring TelegramBot::Test(const TelegramConfig& cfg)
{
    const std::wstring token = Trim(cfg.token);
    if (!ValidToken(token))
        throw Error(L"Token chưa đúng dạng (123456789:AAH...).");
    Handle session(::WinHttpOpen(L"OneSelf", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h)
        throw Error(L"Không khởi tạo được kết nối mạng");
    int code = 0;
    const std::string resp = Http(session.h, ToUtf8(token), "getMe", "", nullptr, code);
    if (code == 401 || code == 404)
        throw Error(L"Token không đúng — kiểm tra lại với @BotFather");
    Json j = Json::parse(resp, nullptr, false);
    if (code != 200 || j.is_discarded() || !j.value("ok", false) || !j.contains("result"))
        throw Error(L"Telegram trả mã lỗi " + std::to_wstring(code));
    return L"@" + FromUtf8(j["result"].value("username", std::string()));
}

} // namespace one
