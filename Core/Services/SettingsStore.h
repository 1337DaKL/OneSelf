#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "Core/Sdk/IDatabase.h"
#include "Core/Sdk/ISettings.h"

namespace one {

// Truy cập bảng core_settings (module_id, key, value).
class SettingsStore {
public:
    explicit SettingsStore(IDatabase& db) : db_(db) {}
    std::optional<std::wstring> Get(const std::wstring& moduleId, std::string_view key);
    void Set(const std::wstring& moduleId, std::string_view key, std::wstring_view value);
    void Remove(const std::wstring& moduleId, std::string_view key);
    // Mọi cặp (key UTF-8, value) của một module, sắp theo key.
    std::vector<std::pair<std::string, std::wstring>> List(const std::wstring& moduleId);
private:
    IDatabase& db_;
};

class ScopedSettings final : public ISettings {
public:
    ScopedSettings(SettingsStore& store, std::wstring moduleId) : store_(store), module_(std::move(moduleId)) {}
    std::optional<std::wstring> GetRaw(std::string_view key) override { return store_.Get(module_, key); }
    void SetRaw(std::string_view key, std::wstring_view value) override { store_.Set(module_, key, value); }
    void Remove(std::string_view key) override { store_.Remove(module_, key); }
private:
    SettingsStore& store_;
    std::wstring   module_;
};

} // namespace one
