#pragma once

#include "Core/Sdk/IEntityResolver.h"

namespace one {

class ModuleRegistry;

// Phân giải "<module>:<loại>:<uid>" tới IEntityProvider của module đích (nếu đang bật).
class EntityResolver final : public IEntityResolver {
public:
    explicit EntityResolver(ModuleRegistry& registry) : registry_(registry) {}
    std::optional<EntityInfo>   Describe(std::wstring_view ref) override;
    std::optional<std::wstring> Pick(CWnd* owner, std::wstring_view moduleId, std::wstring_view type) override;
    bool Open(std::wstring_view ref) override;
    std::vector<std::wstring> AvailableModules() override;
private:
    IEntityProvider* ProviderFor(std::wstring_view moduleId);
    ModuleRegistry& registry_;
};

} // namespace one
