#include "pch.h"
#include "Modules/Vault/VaultStore.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Text.h"

namespace vault {

namespace {
constexpr char kVerifierPlain[] = "oneself-vault-ok-v1";
constexpr char kVerifierAad[] = "vault:verifier";

std::string Aad(const std::wstring& uid) { return "vault:item:" + one::ToUtf8(uid); }

void WipeStr(std::wstring& s)
{
    if (!s.empty())
        ::SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t));
    s.clear();
}
void WipeStr(std::string& s)
{
    if (!s.empty())
        ::SecureZeroMemory(s.data(), s.size());
    s.clear();
}
} // namespace

void VaultEntry::Wipe()
{
    for (auto* s : { &title, &user, &password, &url, &category, &note })
        WipeStr(*s);
}

std::optional<std::wstring> VaultStore::Meta(const char* key)
{
    auto st = core_.Db().Prepare("SELECT value FROM vault_meta WHERE key = ?1");
    st->BindUtf8(1, key);
    if (st->Step())
        return st->GetText(0);
    return std::nullopt;
}

void VaultStore::SetMeta(const char* key, const std::string& value)
{
    auto st = core_.Db().Prepare(
        "INSERT INTO vault_meta(key, value) VALUES(?1, ?2) ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    st->BindUtf8(1, key).BindUtf8(2, value);
    st->Step();
}

bool VaultStore::IsSetUp()
{
    return Meta("verifier").has_value();
}

void VaultStore::RequireUnlocked() const
{
    if (key_.Empty())
        throw one::Error(L"Kho mật khẩu đang khóa.");
}

void VaultStore::Setup(const std::wstring& master)
{
    if (IsSetUp())
        throw one::Error(L"Kho mật khẩu đã được tạo.");
    if (master.size() < 8)
        throw one::Error(L"Mật khẩu chủ cần ít nhất 8 ký tự.");
    const Bytes salt = RandomBytes(16);
    SecureBytes key = DeriveKey(master, salt, kDefaultIterations);
    one::Transaction tx(core_.Db());
    SetMeta("salt", ToBase64(salt));
    SetMeta("iterations", std::to_string(kDefaultIterations));
    SetMeta("verifier", ToBase64(Encrypt(key, kVerifierPlain, kVerifierAad)));
    tx.Commit();
    key_ = std::move(key);
    core_.Log().Info(L"Đã tạo kho mật khẩu");
}

int VaultStore::SecondsUntilNextAttempt() const
{
    const ULONGLONG now = ::GetTickCount64();
    return lockedUntil_ > now ? static_cast<int>((lockedUntil_ - now + 999) / 1000) : 0;
}

bool VaultStore::Unlock(const std::wstring& master)
{
    if (const int wait = SecondsUntilNextAttempt())
        throw one::Error(L"Nhập sai nhiều lần. Thử lại sau " + std::to_wstring(wait) + L" giây.");
    const auto salt = Meta("salt");
    const auto iters = Meta("iterations");
    const auto ver = Meta("verifier");
    if (!salt || !iters || !ver)
        throw one::Error(L"Kho mật khẩu chưa được tạo.");
    SecureBytes key = DeriveKey(master, FromBase64(one::ToUtf8(*salt)), static_cast<uint32_t>(std::stoul(*iters)));
    auto plain = Decrypt(key, FromBase64(one::ToUtf8(*ver)), kVerifierAad);
    if (!plain || *plain != kVerifierPlain) {
        ++failures_;
        if (failures_ >= 3)
            lockedUntil_ = ::GetTickCount64() + 1000ULL * (std::min)(60, 1 << (std::min)(failures_ - 2, 6));
        core_.Log().Warn(L"Mở kho mật khẩu: sai mật khẩu chủ (lần " + std::to_wstring(failures_) + L")");
        return false;
    }
    failures_ = 0;
    lockedUntil_ = 0;
    key_ = std::move(key);
    return true;
}

void VaultStore::Lock()
{
    key_.Clear();
}

std::string VaultStore::Seal(const VaultEntry& e)
{
    one::Json j{ { "t", one::ToUtf8(e.title) }, { "u", one::ToUtf8(e.user) }, { "p", one::ToUtf8(e.password) },
                 { "w", one::ToUtf8(e.url) },   { "c", one::ToUtf8(e.category) }, { "n", one::ToUtf8(e.note) } };
    std::string plain = j.dump();
    const std::string blob = ToBase64(Encrypt(key_, plain, Aad(e.uid)));
    WipeStr(plain);
    return blob;
}

std::optional<VaultEntry> VaultStore::Open(const std::wstring& uid, const std::string& blobB64)
{
    auto plain = Decrypt(key_, FromBase64(blobB64), Aad(uid));
    if (!plain)
        return std::nullopt;
    one::Json j = one::Json::parse(*plain, nullptr, false);
    WipeStr(*plain);
    if (!j.is_object())
        return std::nullopt;
    VaultEntry e;
    e.uid = uid;
    auto get = [&](const char* k) { return one::FromUtf8(j.value(k, std::string())); };
    e.title = get("t");
    e.user = get("u");
    e.password = get("p");
    e.url = get("w");
    e.category = get("c");
    e.note = get("n");
    for (auto& it : j.items())
        if (it.value().is_string())
            WipeStr(it.value().get_ref<std::string&>());
    return e;
}

std::vector<VaultEntry> VaultStore::List()
{
    RequireUnlocked();
    std::vector<VaultEntry> v;
    auto st = core_.Db().Prepare("SELECT id, uid, blob, updated_at FROM vault_items ORDER BY id");
    int broken = 0;
    while (st->Step()) {
        auto e = Open(st->GetText(1), st->GetUtf8(2));
        if (!e) {
            ++broken;
            continue;
        }
        e->id = st->GetInt64(0);
        e->updatedAt = st->GetText(3);
        v.push_back(std::move(*e));
    }
    if (broken)
        core_.Log().Warn(L"Kho mật khẩu: " + std::to_wstring(broken) + L" mục không giải mã được (dữ liệu hỏng hoặc khác khóa)");
    std::sort(v.begin(), v.end(), [](const VaultEntry& a, const VaultEntry& b) {
        return _wcsicmp(a.title.c_str(), b.title.c_str()) < 0;
    });
    return v;
}

int64_t VaultStore::Save(VaultEntry e)
{
    RequireUnlocked();
    if (e.title.empty())
        throw one::Error(L"Mục cần có tên (ví dụ \"Gmail cá nhân\").");
    auto& db = core_.Db();
    const std::wstring now = one::NowIso();
    if (e.id == 0) {
        if (e.uid.empty())
            e.uid = one::NewUid();
        auto st = db.Prepare("INSERT INTO vault_items(uid, blob, created_at, updated_at) VALUES(?1, ?2, ?3, ?3)");
        st->Bind(1, e.uid).BindUtf8(2, Seal(e)).Bind(3, now);
        st->Step();
        e.id = db.LastInsertId();
    } else {
        auto st = db.Prepare("UPDATE vault_items SET blob = ?2, updated_at = ?3 WHERE id = ?1");
        st->Bind(1, e.id).BindUtf8(2, Seal(e)).Bind(3, now);
        st->Step();
    }
    // Lịch sử chỉ ghi "có thay đổi", không bao giờ ghi nội dung.
    core_.History().Record(L"item", e.uid, one::ChangeAction::Update, L"", L"", L"(đã mã hóa)");
    core_.Events().Publish({ "vault.changed", L"", one::Json::object() });
    const int64_t id = e.id;
    e.Wipe();
    return id;
}

void VaultStore::Delete(int64_t id)
{
    RequireUnlocked();
    auto st = core_.Db().Prepare("DELETE FROM vault_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.Events().Publish({ "vault.changed", L"", one::Json::object() });
}

int VaultStore::Count()
{
    return static_cast<int>(one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM vault_items"));
}

void VaultStore::ChangeMaster(const std::wstring& oldMaster, const std::wstring& newMaster)
{
    if (newMaster.size() < 8)
        throw one::Error(L"Mật khẩu chủ mới cần ít nhất 8 ký tự.");
    Lock();
    if (!Unlock(oldMaster))
        throw one::Error(L"Mật khẩu chủ hiện tại không đúng.");
    std::vector<VaultEntry> items = List();
    const Bytes salt = RandomBytes(16);
    SecureBytes newKey = DeriveKey(newMaster, salt, kDefaultIterations);
    one::Transaction tx(core_.Db());
    key_ = std::move(newKey);
    for (auto& e : items) {
        auto st = core_.Db().Prepare("UPDATE vault_items SET blob = ?2 WHERE id = ?1");
        st->Bind(1, e.id).BindUtf8(2, Seal(e));
        st->Step();
        e.Wipe();
    }
    SetMeta("salt", ToBase64(salt));
    SetMeta("iterations", std::to_string(kDefaultIterations));
    SetMeta("verifier", ToBase64(Encrypt(key_, kVerifierPlain, kVerifierAad)));
    tx.Commit();
    core_.Log().Info(L"Đã đổi mật khẩu chủ của kho mật khẩu");
}

one::Json VaultStore::ExportEncrypted()
{
    one::Json data;
    if (!IsSetUp())
        return one::Json{ { "items", one::Json::array() } };
    data["kdf"] = { { "algo", "PBKDF2-HMAC-SHA256" }, { "salt", one::ToUtf8(*Meta("salt")) },
                    { "iterations", std::stoll(*Meta("iterations")) } };
    data["cipher"] = "AES-256-GCM";
    data["verifier"] = one::ToUtf8(*Meta("verifier"));
    one::Json arr = one::Json::array();
    auto st = core_.Db().Prepare("SELECT uid, blob, created_at, updated_at FROM vault_items ORDER BY id");
    while (st->Step())
        arr.push_back({ { "id", st->GetUtf8(0) }, { "blob", st->GetUtf8(1) }, { "created", st->GetUtf8(2) }, { "updated", st->GetUtf8(3) } });
    data["items"] = std::move(arr);
    return data;
}

void VaultStore::ImportEncrypted(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep)
{
    one::JsonReader r(rep);
    if (!data.is_object()) {
        r.Fail("data", L"phải là object");
        return;
    }
    r.CheckKeys(data, "data", { "kdf", "cipher", "verifier", "items" });
    const one::Json* items = r.Array(data, "items", "data");
    if (!items || items->empty()) {
        if (opt.mode == one::ImportMode::Replace && IsSetUp() && Count() > 0)
            r.Warn("data.items", L"file không có mục nào; giữ nguyên kho hiện tại");
        return;
    }
    if (!data.contains("kdf") || !data["kdf"].is_object() || !data.contains("verifier")) {
        r.Fail("data.kdf", L"thiếu thông tin khóa của kho");
        return;
    }
    const std::string salt = data["kdf"].value("salt", std::string());
    const int64_t iters = data["kdf"].value("iterations", int64_t{ 0 });
    const std::string verifier = data["verifier"].is_string() ? data["verifier"].get<std::string>() : "";
    if (salt.empty() || iters < 10000 || verifier.empty()) {
        r.Fail("data.kdf", L"thông tin khóa không hợp lệ");
        return;
    }
    const bool sameKey = IsSetUp() && Meta("salt") == one::FromUtf8(salt) && Meta("verifier") == one::FromUtf8(verifier);
    if (IsSetUp() && !sameKey && opt.mode != one::ImportMode::Replace) {
        r.Fail("data.kdf", L"kho trong file dùng mật khẩu chủ khác. Chọn chế độ Thay thế để dùng kho trong file "
                           L"(sau đó mở bằng mật khẩu chủ của kho đó).");
        return;
    }
    if (opt.mode == one::ImportMode::Replace || !IsSetUp()) {
        rep.removed += Count();
        core_.Db().Exec("DELETE FROM vault_items;");
        SetMeta("salt", salt);
        SetMeta("iterations", std::to_string(iters));
        SetMeta("verifier", verifier);
        Lock();   // khóa cũ không còn đúng
    }
    for (size_t i = 0; i < items->size(); ++i) {
        const one::Json& o = (*items)[i];
        const std::string p = "data.items[" + std::to_string(i) + "]";
        auto uid = r.Str(o, "id", p, true);
        auto blob = r.Str(o, "blob", p, true);
        if (!uid || !blob)
            continue;
        const std::wstring created = r.Str(o, "created", p).value_or(one::NowIso());
        const std::wstring updated = r.Str(o, "updated", p).value_or(created);
        auto st = core_.Db().Prepare(
            "INSERT INTO vault_items(uid, blob, created_at, updated_at) VALUES(?1, ?2, ?3, ?4) "
            "ON CONFLICT(uid) DO UPDATE SET blob = excluded.blob, updated_at = excluded.updated_at");
        st->Bind(1, *uid).Bind(2, *blob).Bind(3, created).Bind(4, updated);
        st->Step();
        ++rep.added;
    }
    core_.Events().Publish({ "vault.changed", L"", one::Json::object() });
}

} // namespace vault
