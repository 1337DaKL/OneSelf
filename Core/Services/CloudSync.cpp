#include "pch.h"
#include "Core/Services/CloudSync.h"
#include "Core/Services/CoreHost.h"
#include "Core/Services/JsonPortService.h"
#include "Core/Services/ReminderScheduler.h"
#include "Core/Services/Cloud/MongoClient.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <wincrypt.h>
#include <wininet.h>
#include <fstream>
#include <sstream>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "wininet.lib")

namespace one {

namespace {
constexpr char kColl[] = "backups";
constexpr int kRetryMinutes = 15;   // lỗi mạng -> thử lại sau 15 phút

std::wstring Trim(std::wstring s)
{
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    while (!s.empty() && iswspace(s.front()))
        s.erase(s.begin());
    return s;
}
} // namespace

CloudSync::~CloudSync()
{
    if (thread_.joinable())
        thread_.join();
}

// ---------------------------------------------------------------------------
// DPAPI
// ---------------------------------------------------------------------------

std::wstring CloudSync::Protect(const std::wstring& plain)
{
    if (plain.empty())
        return {};
    const std::string u = ToUtf8(plain);
    DATA_BLOB in{ static_cast<DWORD>(u.size()), reinterpret_cast<BYTE*>(const_cast<char*>(u.data())) };
    DATA_BLOB out{};
    if (!::CryptProtectData(&in, L"OneSelf cloud", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        throw Error(L"Không mã hóa được chuỗi kết nối (DPAPI)");
    DWORD len = 0;
    ::CryptBinaryToStringW(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &len);
    std::wstring b64(len, L'\0');
    ::CryptBinaryToStringW(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, b64.data(), &len);
    b64.resize(len);
    ::LocalFree(out.pbData);
    return b64;
}

std::wstring CloudSync::Unprotect(const std::wstring& b64)
{
    if (b64.empty())
        return {};
    DWORD len = 0;
    if (!::CryptStringToBinaryW(b64.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &len, nullptr, nullptr))
        return {};
    std::vector<BYTE> bin(len);
    ::CryptStringToBinaryW(b64.c_str(), 0, CRYPT_STRING_BASE64, bin.data(), &len, nullptr, nullptr);
    DATA_BLOB in{ len, bin.data() };
    DATA_BLOB out{};
    if (!::CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return {};   // CSDL chép từ máy/tài khoản khác: không giải mã được -> coi như chưa cấu hình
    std::string s(reinterpret_cast<char*>(out.pbData), out.cbData);
    ::SecureZeroMemory(out.pbData, out.cbData);
    ::LocalFree(out.pbData);
    return FromUtf8(s);
}

// ---------------------------------------------------------------------------
// Cấu hình
// ---------------------------------------------------------------------------

CloudConfig CloudSync::LoadConfig()
{
    ISettings& s = core_.CoreSettings();
    CloudConfig c;
    c.enabled = s.GetBool("sync.enabled", false);
    c.database = s.GetString("sync.database", L"oneself");
    c.uri = Unprotect(s.GetString("state.sync.uri"));
    c.proxy = s.GetString("sync.proxy");
    return c;
}

void CloudSync::SaveConfig(const CloudConfig& cfg)
{
    if (!cfg.uri.empty())
        cloud::MongoUri::Parse(ToUtf8(cfg.uri));   // kiểm tra cú pháp trước khi lưu
    std::wstring db = Trim(cfg.database);
    if (db.empty())
        db = L"oneself";
    if (db.find_first_of(L"/\\. \"$") != std::wstring::npos || db.size() > 60)
        throw Error(L"Tên database không hợp lệ (không chứa / \\ . dấu cách \" $).");
    ISettings& s = core_.CoreSettings();
    s.SetBool("sync.enabled", cfg.enabled && !cfg.uri.empty());
    s.SetString("sync.database", db);
    s.SetString("state.sync.uri", Protect(Trim(cfg.uri)));
    s.SetString("sync.proxy", Trim(cfg.proxy));
}

std::wstring CloudSync::ReadEnvFile(const std::wstring& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw Error(L"Không mở được file " + path);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF)
        text = text.substr(3);
    std::string uri, user, pass, host;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && k.back() == ' ')
            k.pop_back();
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
            v = v.substr(1, v.size() - 2);
        if (k == "MONGODB_URI")
            uri = v;
        else if (k == "MONGODB_USERNAME")
            user = v;
        else if (k == "MONGODB_PASSWORD")
            pass = v;
    }
    if (uri.empty())
        throw Error(L"File không có dòng MONGODB_URI=...");
    // Ký tự đặc biệt (@ : / ? # % ...) trong user/mật khẩu phải được mã hóa %xx trong URI.
    auto enc = [](const std::string& s) {
        std::string r;
        for (unsigned char c : s) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                r += static_cast<char>(c);
            } else {
                char b[4];
                sprintf_s(b, "%%%02X", c);
                r += b;
            }
        }
        return r;
    };
    const size_t p = uri.find("://");
    if (p != std::string::npos) {
        const size_t at = uri.rfind('@');
        if (at == std::string::npos) {
            // URI không kèm tài khoản nhưng file có USERNAME/PASSWORD -> ghép vào.
            if (!user.empty())
                uri = uri.substr(0, p + 3) + enc(user) + ":" + enc(pass) + "@" + uri.substr(p + 3);
        } else if (at > p + 3 && !pass.empty()) {
            // Atlas dán sẵn "user:<db_password>@..." -> thay chỗ giữ chỗ bằng MONGODB_PASSWORD.
            const std::string cred = uri.substr(p + 3, at - p - 3);
            const size_t colon = cred.find(':');
            const std::string cur = colon == std::string::npos ? "" : cred.substr(colon + 1);
            if (colon == std::string::npos || (cur.size() >= 2 && cur.front() == '<' && cur.back() == '>'))
                uri = uri.substr(0, p + 3) + cred.substr(0, colon) + ":" + enc(pass) + uri.substr(at);
        }
    }
    return FromUtf8(uri);
}

std::string CloudSync::ResolveProxy(const std::wstring& setting)
{
    if (setting == L"none")
        return {};
    if (!setting.empty())
        return ToUtf8(setting);
    return cloud::MongoClient::DetectProxy();
}

std::wstring CloudSync::DeviceId()
{
    ISettings& s = core_.CoreSettings();
    std::wstring id = s.GetString("state.sync.deviceId");
    if (id.empty()) {
        id = NewUid();
        s.SetString("state.sync.deviceId", id);
    }
    return id;
}

// ---------------------------------------------------------------------------
// Đồng bộ
// ---------------------------------------------------------------------------

void CloudSync::Tick(const LocalTime& now)
{
    if (running_)
        return;
    const CloudConfig cfg = LoadConfig();
    if (!cfg.enabled || cfg.uri.empty())
        return;
    if (core_.CoreSettings().GetString("state.sync.lastDate") == now.date.ToIsoW())
        return;   // hôm nay đã đồng bộ
    if (lastAttemptSerial_ >= 0 && now.Serial() - lastAttemptSerial_ < kRetryMinutes)
        return;
    DWORD flags = 0;
    if (!::InternetGetConnectedState(&flags, 0))
        return;   // không có mạng: thử lại ở lần tick sau, không báo lỗi
    lastAttemptSerial_ = now.Serial();
    StartSync(false);
}

bool CloudSync::StartSync(bool manual)
{
    if (running_)
        return false;
    const CloudConfig cfg = LoadConfig();
    if (cfg.uri.empty())
        return false;
    if (thread_.joinable())
        thread_.join();

    // Xuất dữ liệu trên luồng giao diện (SQLite không dùng chung giữa các luồng).
    std::vector<std::wstring> ids;
    std::vector<std::string> modules;
    for (ModuleEntry* e : core_.Modules().Active()) {
        ids.push_back(e->id);
        modules.push_back(ToUtf8(e->id));
    }
    JsonPortService port(core_);
    ExportOptions opt;
    const Json doc = port.Export(ids, opt);
    std::string payload = doc.dump();

    wchar_t pc[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
    ::GetComputerNameW(pc, &n);

    running_ = true;
    core_.CoreSettings().SetString("state.sync.lastAttempt", NowIso());
    thread_ = std::thread(&CloudSync::Worker, this, ToUtf8(cfg.uri), ResolveProxy(cfg.proxy), ToUtf8(cfg.database), std::move(payload),
                          Date::Today().ToIso(), ToUtf8(DeviceId()), ToUtf8(pc), std::move(modules), manual);
    return true;
}

void CloudSync::Worker(std::string uri, std::string proxy, std::string db, std::string payload, std::string date, std::string device,
                       std::string deviceName, std::vector<std::string> modules, bool manual)
{
    bool ok = false;
    std::wstring text;
    try {
        cloud::MongoClient client;
        cloud::MongoUri mu = cloud::MongoUri::Parse(uri);
        mu.proxy = proxy;
        client.Connect(mu);
        Json doc{ { "device", device },
                  { "deviceName", deviceName },
                  { "savedAt", ToUtf8(NowIso()) },
                  { "date", date },
                  { "bytes", static_cast<int64_t>(payload.size()) },
                  { "modules", modules },
                  { "json", payload } };
        client.UpsertById(db, kColl, date, doc);
        client.UpsertById(db, kColl, "latest", doc);
        ok = true;
        wchar_t kb[32];
        swprintf_s(kb, L"%.1f KB", payload.size() / 1024.0);
        text = L"Đã đồng bộ " + std::to_wstring(modules.size()) + L" module (" + kb + L") lên " + FromUtf8(db) + L"/" +
               FromUtf8(kColl);
    } catch (const std::exception& e) {
        text = WhatW(e);
    } catch (...) {
        text = L"Lỗi không xác định khi đồng bộ";
    }
    {
        std::lock_guard<std::mutex> lock(mu_);
        resultReady_ = true;
        resultOk_ = ok;
        resultManual_ = manual;
        resultText_ = text;
        resultDate_ = FromUtf8(date);
    }
    running_ = false;
    IShell* shell = core_.Shell();
    CWnd* wnd = shell ? shell->MainWindow() : nullptr;
    if (wnd && ::IsWindow(wnd->GetSafeHwnd()))
        ::PostMessageW(wnd->GetSafeHwnd(), kDoneMessage, 0, 0);
}

void CloudSync::OnWorkerDone()
{
    bool ok, manual;
    std::wstring text, date;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (!resultReady_)
            return;
        resultReady_ = false;
        ok = resultOk_;
        manual = resultManual_;
        text = resultText_;
        date = resultDate_;
    }
    if (thread_.joinable())
        thread_.join();
    ISettings& s = core_.CoreSettings();
    if (ok) {
        s.SetString("state.sync.lastDate", date);
        s.SetString("state.sync.lastOk", NowIso());
        s.SetString("state.sync.lastError", L"");
        core_.Log().Info(L"Đồng bộ đám mây: " + text);
    } else {
        s.SetString("state.sync.lastError", NowIso() + L" — " + text);
        core_.Log().Warn(L"Đồng bộ đám mây thất bại: " + text);
    }
    if (manual || !ok)
        core_.Notifier().Notify(ok ? L"Đã đồng bộ đám mây" : L"Đồng bộ đám mây thất bại", text,
                                ok ? NotifyLevel::Info : NotifyLevel::Warning, std::nullopt);
    if (IShell* shell = core_.Shell())
        shell->SetStatusText(text);
    core_.Bus().Publish({ "core.sync.finished", kCoreModuleId, Json{ { "ok", ok } } });
}

std::wstring CloudSync::StatusText()
{
    ISettings& s = core_.CoreSettings();
    const CloudConfig c = LoadConfig();
    if (c.uri.empty())
        return L"Chưa cấu hình. Nạp chuỗi kết nối từ file .env hoặc dán vào ô trên.";
    std::wstring t;
    if (running_)
        t = L"Đang đồng bộ...";
    const std::wstring last = s.GetString("state.sync.lastOk");
    t += last.empty() ? L"Chưa đồng bộ lần nào." : L"Lần đồng bộ thành công gần nhất: " + last.substr(0, 16);
    const std::wstring err = s.GetString("state.sync.lastError");
    if (!err.empty())
        t += L"\nLỗi gần nhất: " + err;
    if (!c.enabled)
        t += L"\n(Tự đồng bộ đang tắt.)";
    return t;
}

std::wstring CloudSync::TestConnection(const CloudConfig& cfg)
{
    cloud::MongoUri uri = cloud::MongoUri::Parse(ToUtf8(cfg.uri));
    uri.proxy = ResolveProxy(cfg.proxy);
    cloud::MongoClient client;
    client.Connect(uri);
    client.Command(ToUtf8(cfg.database.empty() ? std::wstring(L"oneself") : cfg.database), Json{ { "ping", 1 } });
    return L"Kết nối thành công tới " + FromUtf8(client.ServerHost()) + L" (tài khoản " + FromUtf8(uri.user) + L")" +
           (uri.proxy.empty() ? std::wstring(L".") : L" qua proxy " + FromUtf8(uri.proxy.substr(uri.proxy.rfind('@') + 1)) + L".");
}

std::vector<CloudBackupInfo> CloudSync::ListBackups(int limit)
{
    const CloudConfig cfg = LoadConfig();
    if (cfg.uri.empty())
        throw Error(L"Chưa cấu hình đồng bộ đám mây (Công cụ > Cài đặt > Đồng bộ đám mây).");
    cloud::MongoClient client;
    cloud::MongoUri mu = cloud::MongoUri::Parse(ToUtf8(cfg.uri));
    mu.proxy = ResolveProxy(cfg.proxy);
    client.Connect(mu);
    const Json docs = client.FindAll(ToUtf8(cfg.database), kColl, Json::object(),
                                     Json{ { "json", 0 } }, limit);
    std::vector<CloudBackupInfo> out;
    for (const auto& d : docs) {
        CloudBackupInfo b;
        b.id = d.contains("_id") && d["_id"].is_string() ? FromUtf8(d["_id"].get<std::string>()) : L"?";
        b.savedAt = FromUtf8(d.value("savedAt", std::string()));
        b.device = FromUtf8(d.value("deviceName", std::string()));
        b.bytes = d.value("bytes", int64_t{ 0 });
        out.push_back(std::move(b));
    }
    // "latest" lên đầu, còn lại ngày mới nhất trước
    std::stable_sort(out.begin(), out.end(), [](const CloudBackupInfo& a, const CloudBackupInfo& b) {
        if ((a.id == L"latest") != (b.id == L"latest"))
            return a.id == L"latest";
        return a.id > b.id;
    });
    return out;
}

Json CloudSync::Download(const std::wstring& id)
{
    const CloudConfig cfg = LoadConfig();
    if (cfg.uri.empty())
        throw Error(L"Chưa cấu hình đồng bộ đám mây.");
    cloud::MongoClient client;
    cloud::MongoUri mu = cloud::MongoUri::Parse(ToUtf8(cfg.uri));
    mu.proxy = ResolveProxy(cfg.proxy);
    client.Connect(mu);
    const Json doc = client.FindById(ToUtf8(cfg.database), kColl, ToUtf8(id));
    if (doc.is_null() || !doc.contains("json") || !doc["json"].is_string())
        throw Error(L"Không tìm thấy bản sao lưu \"" + id + L"\" trên đám mây.");
    Json data = Json::parse(doc["json"].get<std::string>(), nullptr, false);
    if (data.is_discarded())
        throw Error(L"Bản sao lưu trên đám mây bị hỏng (không phải JSON).");
    return data;
}

} // namespace one
