#include "pch.h"
#include "Core/Services/EventBus.h"
#include "Core/Sdk/Text.h"

namespace one {

EventBus::EventBus(ILogger& log)
    : log_(log), alive_(std::make_shared<char>('\0'))
{
}

EventBus::~EventBus()
{
    alive_.reset();   // các Subscription còn lại sẽ không gọi về bus đã hủy
}

bool EventBus::Matches(const std::string& pattern, const std::string& topic)
{
    if (pattern == "*")
        return true;
    if (!pattern.empty() && pattern.back() == '*')
        return topic.compare(0, pattern.size() - 1, pattern, 0, pattern.size() - 1) == 0;
    return pattern == topic;
}

Subscription EventBus::Subscribe(std::string pattern, EventHandler handler)
{
    auto sub = std::make_shared<Sub>();
    sub->pattern = std::move(pattern);
    sub->handler = std::move(handler);
    subs_.push_back(sub);

    std::weak_ptr<char> alive = alive_;
    std::weak_ptr<Sub> weakSub = sub;
    EventBus* self = this;
    return Subscription([alive, weakSub, self]() {
        if (alive.expired())
            return;
        if (auto s = weakSub.lock()) {
            s->active = false;
            self->Remove(s.get());
        }
    });
}

void EventBus::Remove(const Sub* s)
{
    subs_.erase(std::remove_if(subs_.begin(), subs_.end(),
                               [s](const std::shared_ptr<Sub>& p) { return p.get() == s; }),
                subs_.end());
}

void EventBus::Publish(Event e)
{
    if (!marks_.empty()) {
        pending_.push_back(std::move(e));   // đang trong transaction: chờ commit
        return;
    }
    Deliver(e);
}

void EventBus::Post(Event e)
{
    posted_.push_back(std::move(e));
    if (postWnd_ && ::IsWindow(postWnd_))
        ::PostMessageW(postWnd_, WM_ONE_POSTED_EVENT, 0, 0);
}

void EventBus::DispatchPosted()
{
    std::vector<Event> batch;
    batch.swap(posted_);
    for (auto& e : batch)
        Publish(std::move(e));
}

void EventBus::Deliver(const Event& e)
{
    if (depth_ >= kMaxDepth) {
        log_.Error(L"Bỏ event '" + FromUtf8(e.topic) + L"': publish lồng nhau quá sâu (nghi vòng lặp sự kiện)");
        return;
    }
    struct DepthGuard {
        int& d;
        explicit DepthGuard(int& v) : d(v) { ++d; }
        ~DepthGuard() { --d; }
    } guard(depth_);

    const auto snapshot = subs_;   // handler có thể đăng ký/hủy đăng ký trong lúc chạy
    for (const auto& s : snapshot) {
        if (!s->active || !Matches(s->pattern, e.topic))
            continue;
        try {
            s->handler(e);
        } catch (const std::exception& ex) {
            log_.Error(L"Handler của event '" + FromUtf8(e.topic) + L"' lỗi: " + FromUtf8(ex.what()));
        } catch (CException* ex) {
            wchar_t buf[512] = {};
            ex->GetErrorMessage(buf, _countof(buf));
            ex->Delete();
            log_.Error(L"Handler của event '" + FromUtf8(e.topic) + L"' lỗi MFC: " + buf);
        } catch (...) {
            log_.Error(L"Handler của event '" + FromUtf8(e.topic) + L"' ném ngoại lệ không xác định");
        }
    }
}

void EventBus::OnTxBegin()
{
    marks_.push_back(pending_.size());
}

void EventBus::OnTxRelease(bool outermost)
{
    if (!marks_.empty())
        marks_.pop_back();
    if (outermost && marks_.empty() && !pending_.empty()) {
        std::vector<Event> ready;
        ready.swap(pending_);
        for (const auto& e : ready)
            Deliver(e);
    }
}

void EventBus::OnTxRollback(bool /*outermost*/)
{
    if (marks_.empty())
        return;
    const size_t mark = marks_.back();
    marks_.pop_back();
    if (mark < pending_.size())
        pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(mark), pending_.end());
}

} // namespace one
