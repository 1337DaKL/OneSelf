#include "pch.h"
#include "Core/Registry/ModuleRegistry.h"
#include "Core/Services/ModuleContext.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/SdkVersion.h"

namespace one {

namespace {
// Biến static cục bộ trong hàm: tránh lỗi thứ tự khởi tạo static giữa các file .cpp.
std::vector<detail::ModuleFactoryFn>& Factories()
{
    static std::vector<detail::ModuleFactoryFn> list;
    return list;
}
} // namespace

namespace detail {
void RegisterModuleFactory(ModuleFactoryFn factory)
{
    Factories().push_back(factory);
}
} // namespace detail

ModuleEntry::ModuleEntry() = default;

ModuleEntry::~ModuleEntry()
{
    subscriptions.clear();
    module.reset();
    context.reset();
}

void ModuleRegistry::CreateBuiltins(ILogger& log)
{
    for (auto factory : Factories()) {
        auto entry = std::make_unique<ModuleEntry>();
        try {
            entry->module = factory();
            if (!entry->module)
                throw ModuleError(L"Factory trả về module rỗng");
            entry->id = entry->module->GetId();
            entry->displayName = entry->module->GetDisplayName();
            entry->resourceBase = entry->module->GetResourceBase();
            entry->order = entry->module->GetDefaultOrder();
            entry->icon16 = entry->module->GetIcon(16);
        } catch (const std::exception& e) {
            log.Error(L"Không tạo được module: " + WhatW(e));
            continue;
        }

        auto fail = [&](const std::wstring& why) {
            entry->failed = true;
            entry->error = why;
            log.Error(L"Module '" + entry->id + L"': " + why);
        };

        if (entry->id.empty() || entry->id == kCoreModuleId) {
            fail(L"id module không hợp lệ (rỗng hoặc trùng 'core')");
        } else if (Find(entry->id)) {
            fail(L"trùng id với module đã đăng ký");
        } else {
            for (auto& other : entries_) {
                if (!other->failed && other->resourceBase == entry->resourceBase) {
                    fail(L"trùng dải resource " + std::to_wstring(entry->resourceBase) + L" với module '" +
                         other->id + L"'");
                    break;
                }
            }
        }
        if (entry->id.empty())
            entry->id = L"(không tên)";
        entries_.push_back(std::move(entry));
    }
    Sort();
}

void ModuleRegistry::DestroyAll()
{
    // Hủy ngược thứ tự tạo.
    while (!entries_.empty())
        entries_.pop_back();
}

void ModuleRegistry::Sort()
{
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const std::unique_ptr<ModuleEntry>& a, const std::unique_ptr<ModuleEntry>& b) {
                         if (a->order != b->order)
                             return a->order < b->order;
                         return a->displayName < b->displayName;
                     });
}

std::vector<ModuleEntry*> ModuleRegistry::All() const
{
    std::vector<ModuleEntry*> out;
    for (auto& e : entries_)
        out.push_back(e.get());
    return out;
}

std::vector<ModuleEntry*> ModuleRegistry::Active() const
{
    std::vector<ModuleEntry*> out;
    for (auto& e : entries_)
        if (e->active)
            out.push_back(e.get());
    return out;
}

ModuleEntry* ModuleRegistry::Find(std::wstring_view id) const
{
    for (auto& e : entries_)
        if (e->id == id)
            return e.get();
    return nullptr;
}

ModuleEntry* ModuleRegistry::FindActive(std::wstring_view id) const
{
    ModuleEntry* e = Find(id);
    return (e && e->active) ? e : nullptr;
}

} // namespace one
