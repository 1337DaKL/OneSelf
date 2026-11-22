#include "pch.h"
#include "Core/Services/SettingsStore.h"

namespace one {

std::optional<std::wstring> SettingsStore::Get(const std::wstring& moduleId, std::string_view key)
{
    auto st = db_.Prepare("SELECT value FROM core_settings WHERE module_id = ?1 AND key = ?2");
    st->Bind(1, moduleId).BindUtf8(2, key);
    if (!st->Step() || st->IsNull(0))
        return std::nullopt;
    return st->GetText(0);
}

void SettingsStore::Set(const std::wstring& moduleId, std::string_view key, std::wstring_view value)
{
    auto st = db_.Prepare(
        "INSERT INTO core_settings(module_id, key, value) VALUES(?1, ?2, ?3) "
        "ON CONFLICT(module_id, key) DO UPDATE SET value = excluded.value");
    st->Bind(1, moduleId).BindUtf8(2, key).Bind(3, value);
    st->Step();
}

std::vector<std::pair<std::string, std::wstring>> SettingsStore::List(const std::wstring& moduleId)
{
    std::vector<std::pair<std::string, std::wstring>> out;
    auto st = db_.Prepare("SELECT key, value FROM core_settings WHERE module_id = ?1 ORDER BY key");
    st->Bind(1, moduleId);
    while (st->Step())
        out.emplace_back(st->GetUtf8(0), st->GetText(1));
    return out;
}

void SettingsStore::Remove(const std::wstring& moduleId, std::string_view key)
{
    auto st = db_.Prepare("DELETE FROM core_settings WHERE module_id = ?1 AND key = ?2");
    st->Bind(1, moduleId).BindUtf8(2, key);
    st->Step();
}

} // namespace one
