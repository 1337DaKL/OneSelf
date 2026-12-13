#pragma once
// Bot Telegram: hỏi api.telegram.org (long polling, WinHTTP) ở luồng nền, nhận tin của đúng một Chat ID,
// rồi đưa sang luồng giao diện dưới dạng event "telegram.message.received". Lõi không hiểu nội dung tin nhắn:
// module nào quan tâm thì đăng ký event đó và trả lời bằng event "telegram.send".
//
//   telegram.message.received  payload { "chat": "<id>", "text": "...", "date": "YYYY-MM-DD", "time": "HH:MM", "id": <message_id> }
//   telegram.daily.reminder    payload { "date": "YYYY-MM-DD" } — mỗi sáng 1 lần khi bot đang chạy; module nào muốn nhắn gì thì trả lời bằng telegram.send
//   telegram.send              payload { "chat": "<id>" (bỏ trống = Chat ID đã cấu hình), "text": "..." }
//
// Token được mã hóa bằng DPAPI (khóa "state.telegram.token" -> không bao giờ xuất ra JSON / gửi lên mây).
// Tin chưa nhận Telegram chỉ giữ khoảng 24 giờ: tắt máy lâu hơn thì mất tin trong thời gian đó.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "Core/Sdk/IEventBus.h"

namespace one {

class CoreHost;
struct LocalTime;

struct TelegramConfig {
    bool         enabled = false;
    std::wstring token;     // 123456:ABC...
    std::wstring chatId;    // Chat ID của người dùng (chỉ nhận tin từ đây)
    bool         daily = true;          // mỗi sáng phát event nhắc nhập thu chi
    int          dailyMinute = 8 * 60;  // giờ nhắc (phút trong ngày)
};

class TelegramBot {
public:
    static constexpr UINT kMessage = WM_APP + 151;   // luồng nền -> cửa sổ chính: có tin mới, gọi Drain()

    explicit TelegramBot(CoreHost& core) : core_(core) {}
    ~TelegramBot() { Stop(); }

    TelegramConfig LoadConfig();
    void           SaveConfig(const TelegramConfig& cfg);   // ném Error nếu token / Chat ID sai dạng

    void Start();     // mở luồng nền nếu đã bật và có token (gọi sau khi cửa sổ chính có)
    void Stop();
    void Restart() { Stop(); Start(); }
    void Tick(const LocalTime& now);   // mỗi sáng (1 lần/ngày, sau giờ đã đặt) phát event "telegram.daily.reminder"
    void Drain();     // luồng giao diện: phát các tin đã nhận thành event, ghi mốc đã xử lý
    std::wstring Status();
    std::wstring Test(const TelegramConfig& cfg);   // chặn luồng gọi; trả "@tên_bot"; ném Error khi lỗi

private:
    struct Inbound {
        int64_t      updateId = 0;
        std::wstring chat, text, date, time;
        int64_t      messageId = 0;
    };
    struct Outbound {
        std::wstring chat, text;
    };

    void Worker(std::string token, std::string chat, int64_t offset);
    void Send(const std::wstring& chat, const std::wstring& text);
    void SetStatus(const std::wstring& s);

    CoreHost&               core_;
    std::thread             thread_;
    std::atomic<bool>       stop_{ false };
    std::atomic<bool>       running_{ false };
    HWND                    wnd_ = nullptr;
    std::mutex              mu_;
    std::condition_variable cv_;
    std::deque<Inbound>     inbox_;
    std::deque<Outbound>    outbox_;
    std::wstring            status_ = L"Chưa bật";
    void*                   session_ = nullptr;   // HINTERNET của luồng nền (Stop() đóng để ngắt yêu cầu đang chờ)
    Subscription            sendSub_;
};

} // namespace one
