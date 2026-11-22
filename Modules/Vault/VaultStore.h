#pragma once
// Kho mật khẩu: mọi nội dung mục được mã hóa AES-256-GCM trước khi vào CSDL.
// CSDL chỉ chứa: salt + số vòng PBKDF2, "verifier" (để kiểm tra mật khẩu chủ), và các blob đã mã hóa.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/DataPort.h"
#include "Modules/Vault/VaultCrypto.h"

namespace vault {

inline constexpr wchar_t kModuleId[] = L"vault";

struct VaultEntry {
    int64_t      id = 0;
    std::wstring uid;
    std::wstring title, user, password, url, category, note;
    std::wstring updatedAt;

    void Wipe();   // xóa chuỗi nhạy cảm khỏi bộ nhớ
};

class VaultStore {
public:
    explicit VaultStore(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    bool IsSetUp();
    bool IsUnlocked() const { return !key_.Empty(); }
    void Setup(const std::wstring& master);                        // tạo kho lần đầu (mở luôn)
    bool Unlock(const std::wstring& master);                       // false = sai mật khẩu
    int  SecondsUntilNextAttempt() const;                          // chống dò mật khẩu
    void Lock();
    void ChangeMaster(const std::wstring& oldMaster, const std::wstring& newMaster);

    std::vector<VaultEntry> List();                                // giải mã (cần mở kho)
    int64_t Save(VaultEntry e);
    void    Delete(int64_t id);
    int     Count();

    // JSON: luôn ở dạng đã mã hóa
    one::Json ExportEncrypted();
    void      ImportEncrypted(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep);

private:
    std::optional<std::wstring> Meta(const char* key);
    void SetMeta(const char* key, const std::string& value);
    void RequireUnlocked() const;
    std::string Seal(const VaultEntry& e);
    std::optional<VaultEntry> Open(const std::wstring& uid, const std::string& blobB64);

    one::ICoreServices& core_;
    SecureBytes         key_;
    int                 failures_ = 0;
    ULONGLONG           lockedUntil_ = 0;
};

} // namespace vault
