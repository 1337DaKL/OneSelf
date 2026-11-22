#include "pch.h"
#include "Core/Services/EntityResolver.h"
#include "Core/Registry/ModuleRegistry.h"

namespace one {

IEntityProvider* EntityResolver::ProviderFor(std::wstring_view moduleId)
{
    ModuleEntry* e = registry_.FindActive(moduleId);
    return e ? e->module->GetEntityProvider() : nullptr;
}

std::optional<EntityInfo> EntityResolver::Describe(std::wstring_view ref)
{
    auto r = EntityRef::Parse(ref);
    if (!r)
        return std::nullopt;
    IEntityProvider* p = ProviderFor(r->moduleId);
    return p ? p->Describe(r->type, r->uid) : std::nullopt;
}

std::optional<std::wstring> EntityResolver::Pick(CWnd* owner, std::wstring_view moduleId, std::wstring_view type)
{
    IEntityProvider* p = ProviderFor(moduleId);
    if (!p)
        return std::nullopt;
    auto uid = p->PickEntity(owner, type);
    if (!uid)
        return std::nullopt;
    return EntityRef{ std::wstring(moduleId), std::wstring(type), *uid }.ToString();
}

bool EntityResolver::Open(std::wstring_view ref)
{
    auto r = EntityRef::Parse(ref);
    if (!r)
        return false;
    IEntityProvider* p = ProviderFor(r->moduleId);
    if (!p)
        return false;
    p->Open(r->type, r->uid);
    return true;
}

std::vector<std::wstring> EntityResolver::AvailableModules()
{
    std::vector<std::wstring> out;
    for (ModuleEntry* e : registry_.Active())
        if (e->module->GetEntityProvider())
            out.push_back(e->id);
    return out;
}

} // namespace one
