#include "pch.h"
#include "Core/Data/MigrationRunner.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace one {

void MigrationRunner::EnsureSystemTables()
{
    db_.Exec(R"SQL(
        CREATE TABLE IF NOT EXISTS _schema_versions (
            module_id   TEXT PRIMARY KEY,
            version     INTEGER NOT NULL,
            updated_at  TEXT NOT NULL
        );
        CREATE TABLE IF NOT EXISTS _migration_log (
            id          INTEGER PRIMARY KEY,
            module_id   TEXT NOT NULL,
            version     INTEGER NOT NULL,
            description TEXT,
            applied_at  TEXT NOT NULL
        );
    )SQL");
}

int MigrationRunner::CurrentVersion(const std::wstring& moduleId)
{
    auto st = db_.Prepare("SELECT version FROM _schema_versions WHERE module_id = ?1");
    st->Bind(1, moduleId);
    return st->Step() ? st->GetInt(0) : 0;
}

void MigrationRunner::Validate(const std::wstring& moduleId, const std::vector<Migration>& migrations)
{
    std::vector<int> versions;
    for (const auto& m : migrations)
        versions.push_back(m.version);
    std::sort(versions.begin(), versions.end());
    for (size_t i = 0; i < versions.size(); ++i) {
        if (versions[i] != static_cast<int>(i) + 1) {
            throw ModuleError(L"Danh sách migration của module '" + moduleId +
                              L"' không hợp lệ: phiên bản phải liên tục 1, 2, 3...");
        }
    }
}

int MigrationRunner::MaxVersion(const std::vector<Migration>& migrations)
{
    int v = 0;
    for (const auto& m : migrations)
        v = (std::max)(v, m.version);
    return v;
}

int MigrationRunner::Pending(const std::wstring& moduleId, const std::vector<Migration>& migrations)
{
    Validate(moduleId, migrations);
    const int current = CurrentVersion(moduleId);
    const int maxCode = MaxVersion(migrations);
    if (current > maxCode) {
        throw ModuleError(L"CSDL của module '" + moduleId + L"' ở phiên bản " + std::to_wstring(current) +
                          L", mới hơn bản OneSelf này (" + std::to_wstring(maxCode) +
                          L"). Hãy dùng bản OneSelf mới hơn; dữ liệu không bị thay đổi.");
    }
    return maxCode - current;
}

int MigrationRunner::Run(const std::wstring& moduleId, std::vector<Migration> migrations)
{
    if (Pending(moduleId, migrations) == 0)
        return 0;

    std::sort(migrations.begin(), migrations.end(),
              [](const Migration& a, const Migration& b) { return a.version < b.version; });
    const int current = CurrentVersion(moduleId);
    int applied = 0;

    for (const auto& m : migrations) {
        if (m.version <= current)
            continue;
        try {
            Transaction tx(db_);
            if (!m.sql.empty())
                db_.Exec(m.sql);
            if (m.code)
                m.code(db_);

            auto up = db_.Prepare(
                "INSERT INTO _schema_versions(module_id, version, updated_at) VALUES(?1, ?2, ?3) "
                "ON CONFLICT(module_id) DO UPDATE SET version = excluded.version, updated_at = excluded.updated_at");
            up->Bind(1, moduleId).Bind(2, m.version).Bind(3, NowIso());
            up->Step();

            auto logSt = db_.Prepare(
                "INSERT INTO _migration_log(module_id, version, description, applied_at) VALUES(?1, ?2, ?3, ?4)");
            logSt->Bind(1, moduleId).Bind(2, m.version).Bind(3, m.description).Bind(4, NowIso());
            logSt->Step();

            tx.Commit();
        } catch (const std::exception& e) {
            throw ModuleError(L"Migration " + std::to_wstring(m.version) + L" (" + m.description +
                              L") của module '" + moduleId + L"' thất bại: " + WhatW(e));
        }
        log_.Info(L"Migration " + moduleId + L" v" + std::to_wstring(m.version) + L": " + m.description);
        ++applied;
    }
    return applied;
}

} // namespace one
