#pragma once
// Event bus: module giao tiếp với nhau mà không biết nhau.
// Topic: "<module>.<thực thể>.<động từ>", ví dụ "planner.item.completed".
// Pattern đăng ký hỗ trợ "*" ở cuối: "planner.*", "*".
//
// Luật:
//  - Publish khi DB đang trong transaction -> event được giữ lại, chỉ phát sau COMMIT ngoài cùng;
//    ROLLBACK thì bỏ.
//  - Handler chạy trên UI thread; ngoại lệ trong handler bị bắt và ghi log.
//  - Subscription là RAII: hủy object = hủy đăng ký.

#include <functional>
#include <string>
#include "Json.h"

namespace one {

struct Event {
    std::string  topic;
    std::wstring source;    // module phát (lõi tự điền nếu để trống)
    Json         payload;   // luôn có "uid" nếu event nói về một thực thể
};

using EventHandler = std::function<void(const Event&)>;

class Subscription {
public:
    Subscription() = default;
    explicit Subscription(std::function<void()> unsubscribe) : unsub_(std::move(unsubscribe)) {}
    Subscription(Subscription&& o) noexcept : unsub_(std::move(o.unsub_)) { o.unsub_ = nullptr; }
    Subscription& operator=(Subscription&& o) noexcept
    {
        if (this != &o) {
            Reset();
            unsub_ = std::move(o.unsub_);
            o.unsub_ = nullptr;
        }
        return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() { Reset(); }

    void Reset()
    {
        if (unsub_) {
            auto f = std::move(unsub_);
            unsub_ = nullptr;
            f();
        }
    }
    explicit operator bool() const { return static_cast<bool>(unsub_); }

private:
    std::function<void()> unsub_;
};

class IEventBus {
public:
    virtual ~IEventBus() = default;
    virtual Subscription Subscribe(std::string pattern, EventHandler handler) = 0;
    virtual void Publish(Event e) = 0;   // đồng bộ
    virtual void Post(Event e) = 0;      // bất đồng bộ: xử lý ở vòng message kế tiếp
};

} // namespace one
