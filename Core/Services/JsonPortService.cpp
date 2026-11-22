#include "pch.h"
#include "Core/Services/JsonPortService.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace one {

namespace {

std::string ReadAll(const std::wstring& path)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
        throw ImportError(L"Không mở được file: " + path);
    std::string data;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        data.append(buf, n);
    fclose(f);
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF)
        data.erase(0, 3);
    return data;
}

std::wstring FileNameOf(const std::wstring& path)
{
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

} // namespace

// ---------------------------------------------------------------------------
std::wstring ImportResult::Text() const
{
    std::wstring t;
    if (dryRun)
        t += L"XEM TRƯỚC — chưa ghi gì vào CSDL.\r\n";
    else if (committed)
        t += L"Đã nhập xong.\r\n";
    else
        t += L"KHÔNG nhập: có lỗi nên mọi thay đổi đã được hoàn tác.\r\n";
    if (!backupPath.empty())
        t += L"Bản sao lưu trước khi nhập: " + backupPath + L"\r\n";
    for (const auto& e : generalErrors)
        t += L"LỖI: " + e + L"\r\n";
    for (const auto& m : modules) {
        t += L"\r\n■ " + m.name + L"\r\n";
        if (!m.available) {
            for (const auto& w : m.report.warnings)
                t += L"   " + w + L"\r\n";
            continue;
        }
        t += L"   Thêm " + std::to_wstring(m.report.added) + L", cập nhật " + std::to_wstring(m.report.updated) +
             L", xóa " + std::to_wstring(m.report.removed);
        if (m.settings)
            t += L", " + std::to_wstring(m.settings) + L" cài đặt";
        if (!committed && !dryRun)
            t += L" (đã hoàn tác)";
        t += L"\r\n";
        const size_t maxLines = 30;
        for (size_t i = 0; i < m.report.errors.size() && i < maxLines; ++i)
            t += L"   LỖI: " + m.report.errors[i] + L"\r\n";
        if (m.report.errors.size() > maxLines)
            t += L"   ... và " + std::to_wstring(m.report.errors.size() - maxLines) + L" lỗi khác\r\n";
        for (size_t i = 0; i < m.report.warnings.size() && i < maxLines; ++i)
            t += L"   Lưu ý: " + m.report.warnings[i] + L"\r\n";
        if (m.report.warnings.size() > maxLines)
            t += L"   ... và " + std::to_wstring(m.report.warnings.size() - maxLines) + L" lưu ý khác\r\n";
    }
    return t;
}

// ---------------------------------------------------------------------------
std::wstring JsonPortService::ModuleName(const std::wstring& moduleId) const
{
    if (ModuleEntry* e = core_.Modules().Find(moduleId))
        return e->displayName.empty() ? e->id : e->displayName;
    return moduleId;
}

bool JsonPortService::IsAvailable(const std::wstring& moduleId) const
{
    return core_.Modules().FindActive(moduleId) != nullptr;
}

ImportFile JsonPortService::Load(const std::wstring& path) const
{
    ImportFile f;
    f.path = path;
    const std::string text = ReadAll(path);
    try {
        f.doc = Json::parse(text);
    } catch (const Json::parse_error& e) {
        throw ImportError(L"File JSON sai cú pháp (vị trí byte " + std::to_wstring(e.byte) + L"): " +
                          FromUtf8(e.what()));
    }
    if (!f.doc.is_object() || f.doc.value("format", std::string()) != "oneself-data")
        throw ImportError(L"File không phải dữ liệu OneSelf (thiếu \"format\": \"oneself-data\").");
    const auto ver = f.doc.find("formatVersion");
    if (ver == f.doc.end() || !ver->is_number_integer())
        throw ImportError(L"Thiếu \"formatVersion\".");
    if (ver->get<int>() > kDataFormatVersion)
        throw ImportError(L"File được tạo bởi bản OneSelf mới hơn (formatVersion " + std::to_wstring(ver->get<int>()) +
                          L"). Hãy cập nhật OneSelf.");
    const auto mods = f.doc.find("modules");
    if (mods == f.doc.end() || !mods->is_object())
        throw ImportError(L"Thiếu mục \"modules\".");
    for (auto it = mods->begin(); it != mods->end(); ++it) {
        if (!it.value().is_object())
            throw ImportError(L"modules." + FromUtf8(it.key()) + L" phải là object.");
        f.moduleIds.push_back(FromUtf8(it.key()));
    }
    f.exportedAt = JsonGetWString(f.doc, "exportedAt");
    f.app = JsonGetWString(f.doc, "app");
    return f;
}

ImportResult JsonPortService::Import(const ImportFile& file, const std::vector<std::wstring>& moduleIds,
                                     ImportMode mode, bool dryRun)
{
    ImportResult r;
    r.dryRun = dryRun;
    auto& db = core_.Db();
    auto& log = core_.Log();

    if (!dryRun) {
        r.backupPath = core_.Paths().backupDir + L"\\pre-import-" + NowStamp() + L".db";
        try {
            db.BackupTo(r.backupPath);
        } catch (const std::exception& e) {
            r.generalErrors.push_back(L"Không sao lưu được CSDL trước khi nhập: " + WhatW(e));
            r.hasErrors = true;
            r.backupPath.clear();
            return r;
        }
    }

    struct ActorGuard {
        ChangeLog& h;
        explicit ActorGuard(ChangeLog& x) : h(x) { h.SetActor(L"import"); }
        ~ActorGuard() { h.SetActor(L""); }
    } actor(core_.History());

    try {
        Transaction tx(db);
        core_.History().BeginBatch(L"Nhập JSON: " + FileNameOf(file.path));
        struct BatchEnd { ChangeLog& h; ~BatchEnd() { h.EndBatch(); } } batchEnd{ core_.History() };

        std::vector<std::string> importedIds;
        for (const auto& id : moduleIds) {
            ModuleImportResult mr;
            mr.moduleId = id;
            mr.name = ModuleName(id);
            const std::string key = ToUtf8(id);
            const auto found = file.doc["modules"].find(key);
            if (found == file.doc["modules"].end())
                continue;
            ModuleEntry* entry = core_.Modules().FindActive(id);
            if (!entry) {
                mr.report.Warn(core_.Modules().Find(id) ? L"Module đang tắt — bỏ qua (bật trong Cài đặt rồi nạp lại)."
                                                         : L"Bản OneSelf này chưa có module này — bỏ qua.");
                r.modules.push_back(std::move(mr));
                continue;
            }
            mr.available = true;
            const Json& m = *found;

            // Cài đặt của module (lõi tự xử lý).
            if (auto s = m.find("settings"); s != m.end()) {
                if (!s->is_object()) {
                    mr.report.Fail(L"modules." + id + L".settings phải là object");
                } else {
                    for (auto it = s->begin(); it != s->end(); ++it) {
                        if (it.key().rfind("state.", 0) == 0)
                            continue;
                        const std::wstring value =
                            it.value().is_string() ? FromUtf8(it.value().get<std::string>()) : FromUtf8(it.value().dump());
                        core_.Settings().Set(id, it.key(), value);
                        ++mr.settings;
                    }
                }
            }

            if (auto d = m.find("data"); d != m.end()) {
                ImportOptions opt;
                opt.mode = mode;
                opt.dryRun = dryRun;
                opt.dataVersion = m.value("dataVersion", 1);
                try {
                    entry->module->ImportJson(*d, opt, mr.report);
                } catch (const std::exception& e) {
                    mr.report.Fail(WhatW(e));
                } catch (CException* e) {
                    wchar_t buf[512] = {};
                    e->GetErrorMessage(buf, _countof(buf));
                    e->Delete();
                    mr.report.Fail(buf);
                }
            }
            if (mr.report.HasErrors())
                r.hasErrors = true;
            else
                importedIds.push_back(key);
            r.modules.push_back(std::move(mr));
        }

        if (!r.hasErrors && !dryRun) {
            Json mods = Json::array();
            for (auto& k : importedIds)
                mods.push_back(k);
            core_.Bus().Publish({ "core.data.imported", kCoreModuleId,
                                  Json{ { "modules", mods }, { "file", ToUtf8(FileNameOf(file.path)) } } });
            tx.Commit();
            r.committed = true;
        }
        // Ngược lại: Transaction tự rollback khi ra khỏi scope.
    } catch (const std::exception& e) {
        r.generalErrors.push_back(WhatW(e));
        r.hasErrors = true;
        r.committed = false;
    }

    log.Info(std::wstring(dryRun ? L"Xem trước nhập " : L"Nhập ") + FileNameOf(file.path) +
             (r.committed ? L": thành công" : (dryRun ? L": xong (đã hoàn tác)" : L": thất bại, đã hoàn tác")));
    if (r.committed && core_.Shell()) {
        core_.Shell()->RefreshNavigation();
        core_.Shell()->ReloadAllViews();
    }
    return r;
}

Json JsonPortService::Export(const std::vector<std::wstring>& moduleIds, const ExportOptions& options)
{
    Json doc;
    doc["format"] = "oneself-data";
    doc["formatVersion"] = kDataFormatVersion;
    doc["exportedAt"] = ToUtf8(NowIso());
    doc["app"] = "OneSelf 0.1";
    doc["modules"] = Json::object();
    for (const auto& id : moduleIds) {
        ModuleEntry* entry = core_.Modules().FindActive(id);
        if (!entry)
            continue;
        Json m;
        m["dataVersion"] = 1;
        Json settings = Json::object();
        for (const auto& kv : core_.Settings().List(id))
            if (kv.first.rfind("state.", 0) != 0)
                settings[kv.first] = ToUtf8(kv.second);
        if (!settings.empty())
            m["settings"] = settings;
        m["data"] = entry->module->ExportJson(options);
        doc["modules"][ToUtf8(id)] = std::move(m);
    }
    return doc;
}

void JsonPortService::WriteJsonFile(const std::wstring& path, const Json& doc)
{
    const std::string text = doc.dump(2, ' ', false) + "\n";
    const std::wstring tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || !f)
        throw Error(L"Không ghi được file: " + path);
    const size_t written = fwrite(text.data(), 1, text.size(), f);
    const bool ok = written == text.size() && fflush(f) == 0;
    fclose(f);
    if (!ok || !::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        ::DeleteFileW(tmp.c_str());
        throw Error(L"Không ghi được file: " + path);
    }
}

std::vector<SeedFile> JsonPortService::ListSeeds() const
{
    std::vector<SeedFile> out;
    WIN32_FIND_DATAW fd{};
    HANDLE h = ::FindFirstFileW((core_.Paths().seedDir + L"\\*.json").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return out;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        SeedFile s;
        s.fileName = fd.cFileName;
        s.path = core_.Paths().seedDir + L"\\" + s.fileName;
        try {
            s.moduleIds = Load(s.path).moduleIds;
        } catch (const std::exception& e) {
            s.error = WhatW(e);
        }
        out.push_back(std::move(s));
    } while (::FindNextFileW(h, &fd));
    ::FindClose(h);
    std::sort(out.begin(), out.end(), [](const SeedFile& a, const SeedFile& b) { return a.fileName < b.fileName; });
    return out;
}

} // namespace one
