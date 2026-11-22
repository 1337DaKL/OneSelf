#pragma once

#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ILogger.h"
#include "Core/Data/SqliteDatabase.h"

namespace one {

// Message main frame nhận để xử lý event gửi bằng Post().
inline constexpr UINT WM_ONE_POSTED_EVENT = WM_APP + 100;

class EventBus final : public IEventBus, public ITransactionListener {
public:
    explicit EventBus(ILogger& log);
    ~EventBus() override;

    void SetPostWindow(HWND hwnd) { postWnd_ = hwnd; }
    void DispatchPosted();     // gọi khi main frame nhận WM_ONE_POSTED_EVENT

    // IEventBus
    Subscription Subscribe(std::string pattern, EventHandler handler) override;
    void Publish(Event e) override;
    void Post(Event e) override;

    // ITransactionListener
    void OnTxBegin() override;
    void OnTxRelease(bool outermost) override;
    void OnTxRollback(bool outermost) override;

    static bool Matches(const std::string& pattern, const std::string& topic);

private:
    struct Sub {
        std::string  pattern;
        EventHandler handler;
        bool         active = true;
    };

    void Deliver(const Event& e);
    void Remove(const Sub* s);

    static constexpr int kMaxDepth = 8;

    ILogger&                          log_;
    std::shared_ptr<char>             alive_;      // Subscription giữ weak_ptr để biết bus còn sống
    std::vector<std::shared_ptr<Sub>> subs_;
    std::vector<Event>                pending_;    // event chờ commit
    std::vector<size_t>               marks_;      // vị trí pending_ khi bắt đầu mỗi cấp transaction
    std::vector<Event>                posted_;
    HWND                              postWnd_ = nullptr;
    int                               depth_ = 0;
};

// Bus đưa cho module: tự điền Event::source = moduleId.
class ScopedEventBus final : public IEventBus {
public:
    ScopedEventBus(IEventBus& base, std::wstring moduleId) : base_(base), module_(std::move(moduleId)) {}
    Subscription Subscribe(std::string pattern, EventHandler handler) override
    {
        return base_.Subscribe(std::move(pattern), std::move(handler));
    }
    void Publish(Event e) override
    {
        if (e.source.empty()) e.source = module_;
        base_.Publish(std::move(e));
    }
    void Post(Event e) override
    {
        if (e.source.empty()) e.source = module_;
        base_.Post(std::move(e));
    }
private:
    IEventBus&   base_;
    std::wstring module_;
};

} // namespace one
