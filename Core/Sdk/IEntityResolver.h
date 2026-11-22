#pragma once
// Liên kết chéo module không phụ thuộc cứng.
// Tham chiếu dạng "<module>:<loại>:<uid>", ví dụ "planner:item:ms-ram".
// Module muốn được liên kết tới thì cài IEntityProvider; module khác chỉ dùng IEntityResolver.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

class CWnd;

namespace one {

struct EntityInfo {
    std::wstring title, subtitle, statusText;
    bool done = false;
    bool archived = false;
};

struct EntityRef {
    std::wstring moduleId, type, uid;

    std::wstring ToString() const { return moduleId + L":" + type + L":" + uid; }

    static std::optional<EntityRef> Parse(std::wstring_view s)
    {
        const size_t a = s.find(L':');
        if (a == std::wstring_view::npos || a == 0)
            return std::nullopt;
        const size_t b = s.find(L':', a + 1);
        if (b == std::wstring_view::npos || b == a + 1 || b + 1 >= s.size())
            return std::nullopt;
        return EntityRef{ std::wstring(s.substr(0, a)), std::wstring(s.substr(a + 1, b - a - 1)),
                          std::wstring(s.substr(b + 1)) };
    }
};

class IEntityProvider {
public:
    virtual ~IEntityProvider() = default;
    virtual std::optional<EntityInfo>   Describe(std::wstring_view type, std::wstring_view uid) = 0;
    virtual std::optional<std::wstring> PickEntity(CWnd* owner, std::wstring_view type) = 0;   // trả uid
    virtual void Open(std::wstring_view type, std::wstring_view uid) = 0;
};

class IEntityResolver {
public:
    virtual ~IEntityResolver() = default;
    // nullopt nếu tham chiếu sai, module đích không bật hoặc không tìm thấy thực thể.
    virtual std::optional<EntityInfo>   Describe(std::wstring_view ref) = 0;
    virtual std::optional<std::wstring> Pick(CWnd* owner, std::wstring_view moduleId, std::wstring_view type) = 0;
    virtual bool Open(std::wstring_view ref) = 0;
    virtual std::vector<std::wstring> AvailableModules() = 0;   // module đang bật có provider
};

} // namespace one
