#pragma once
// Thông báo cho người dùng (balloon ở khay hệ thống; trước khi có tray thì hiện ở thanh trạng thái).

#include <optional>
#include <string_view>
#include "ViewTypes.h"

namespace one {

enum class NotifyLevel { Info, Warning, Error };

class INotifier {
public:
    virtual ~INotifier() = default;
    virtual void Notify(std::wstring_view title, std::wstring_view text,
                        NotifyLevel level = NotifyLevel::Info,
                        const std::optional<OpenTarget>& onClick = std::nullopt) = 0;
};

} // namespace one
