#include "pch.h"
#include "Modules/Vault/VaultCrypto.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <bcrypt.h>
#include <wincrypt.h>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

namespace vault {

namespace {
constexpr size_t kNonce = 12, kTag = 16;

void Check(NTSTATUS st, const wchar_t* what)
{
    if (st < 0)
        throw one::Error(std::wstring(L"Lỗi mã hóa: ") + what);
}

struct Aes {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    explicit Aes(const SecureBytes& k)
    {
        if (k.Get().size() != 32)
            throw one::Error(L"Khóa kho không hợp lệ");
        Check(::BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0), L"mở AES");
        Check(::BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                                  sizeof(BCRYPT_CHAIN_MODE_GCM), 0),
              L"chế độ GCM");
        Check(::BCryptGenerateSymmetricKey(alg, &key, nullptr, 0, const_cast<PUCHAR>(k.Get().data()), 32, 0), L"tạo khóa AES");
    }
    ~Aes()
    {
        if (key)
            ::BCryptDestroyKey(key);
        if (alg)
            ::BCryptCloseAlgorithmProvider(alg, 0);
    }
};
} // namespace

Bytes RandomBytes(size_t n)
{
    Bytes b(n);
    Check(::BCryptGenRandom(nullptr, b.data(), static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG), L"sinh số ngẫu nhiên");
    return b;
}

SecureBytes DeriveKey(const std::wstring& password, const Bytes& salt, uint32_t iterations)
{
    std::string pw = one::ToUtf8(password);
    BCRYPT_ALG_HANDLE alg = nullptr;
    Check(::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG), L"mở PBKDF2");
    Bytes out(32);
    const NTSTATUS st = ::BCryptDeriveKeyPBKDF2(alg, reinterpret_cast<PUCHAR>(pw.data()), static_cast<ULONG>(pw.size()),
                                                const_cast<PUCHAR>(salt.data()), static_cast<ULONG>(salt.size()), iterations,
                                                out.data(), 32, 0);
    ::BCryptCloseAlgorithmProvider(alg, 0);
    if (!pw.empty())
        ::SecureZeroMemory(pw.data(), pw.size());
    Check(st, L"PBKDF2");
    return SecureBytes(std::move(out));
}

Bytes Encrypt(const SecureBytes& key, const std::string& plain, const std::string& aad)
{
    Aes aes(key);
    Bytes nonce = RandomBytes(kNonce);
    Bytes tag(kTag);
    Bytes cipher(plain.size());
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = nonce.data();
    info.cbNonce = static_cast<ULONG>(kNonce);
    info.pbTag = tag.data();
    info.cbTag = static_cast<ULONG>(kTag);
    info.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char*>(aad.data()));
    info.cbAuthData = static_cast<ULONG>(aad.size());
    ULONG done = 0;
    Check(::BCryptEncrypt(aes.key, reinterpret_cast<PUCHAR>(const_cast<char*>(plain.data())), static_cast<ULONG>(plain.size()),
                          &info, nullptr, 0, cipher.empty() ? nullptr : cipher.data(), static_cast<ULONG>(cipher.size()), &done, 0),
          L"mã hóa AES-GCM");
    Bytes out;
    out.reserve(kNonce + cipher.size() + kTag);
    out.insert(out.end(), nonce.begin(), nonce.end());
    out.insert(out.end(), cipher.begin(), cipher.end());
    out.insert(out.end(), tag.begin(), tag.end());
    return out;
}

std::optional<std::string> Decrypt(const SecureBytes& key, const Bytes& blob, const std::string& aad)
{
    if (blob.size() < kNonce + kTag)
        return std::nullopt;
    Aes aes(key);
    Bytes nonce(blob.begin(), blob.begin() + kNonce);
    Bytes tag(blob.end() - kTag, blob.end());
    Bytes cipher(blob.begin() + kNonce, blob.end() - kTag);
    std::string plain(cipher.size(), '\0');
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = nonce.data();
    info.cbNonce = static_cast<ULONG>(kNonce);
    info.pbTag = tag.data();
    info.cbTag = static_cast<ULONG>(kTag);
    info.pbAuthData = reinterpret_cast<PUCHAR>(const_cast<char*>(aad.data()));
    info.cbAuthData = static_cast<ULONG>(aad.size());
    ULONG done = 0;
    const NTSTATUS st = ::BCryptDecrypt(aes.key, cipher.empty() ? nullptr : cipher.data(), static_cast<ULONG>(cipher.size()),
                                        &info, nullptr, 0, plain.empty() ? nullptr : reinterpret_cast<PUCHAR>(plain.data()),
                                        static_cast<ULONG>(plain.size()), &done, 0);
    if (st < 0) {
        ::SecureZeroMemory(plain.data(), plain.size());
        return std::nullopt;
    }
    return plain;
}

std::string ToBase64(const Bytes& b)
{
    if (b.empty())
        return {};
    DWORD len = 0;
    ::CryptBinaryToStringA(b.data(), static_cast<DWORD>(b.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &len);
    std::string s(len, '\0');
    ::CryptBinaryToStringA(b.data(), static_cast<DWORD>(b.size()), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, s.data(), &len);
    s.resize(len);
    return s;
}

Bytes FromBase64(const std::string& s)
{
    DWORD len = 0;
    if (s.empty() || !::CryptStringToBinaryA(s.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &len, nullptr, nullptr))
        return {};
    Bytes b(len);
    ::CryptStringToBinaryA(s.c_str(), 0, CRYPT_STRING_BASE64, b.data(), &len, nullptr, nullptr);
    b.resize(len);
    return b;
}

std::wstring GeneratePassword(int length, bool symbols)
{
    const std::wstring lower = L"abcdefghijkmnopqrstuvwxyz", upper = L"ABCDEFGHJKLMNPQRSTUVWXYZ", digits = L"23456789",
                       sym = L"!@#$%^&*()-_=+[]{};:,.?";
    const std::wstring all = lower + upper + digits + (symbols ? sym : L"");
    auto pick = [](const std::wstring& set) {
        for (;;) {
            const Bytes r = RandomBytes(1);
            const unsigned limit = 256 - (256 % set.size());
            if (r[0] < limit)
                return set[r[0] % set.size()];
        }
    };
    for (;;) {   // bảo đảm có đủ loại ký tự
        std::wstring pw;
        for (int i = 0; i < length; ++i)
            pw += pick(all);
        const bool ok = pw.find_first_of(lower) != std::wstring::npos && pw.find_first_of(upper) != std::wstring::npos &&
                        pw.find_first_of(digits) != std::wstring::npos && (!symbols || pw.find_first_of(sym) != std::wstring::npos);
        if (ok)
            return pw;
    }
}

int PasswordStrength(const std::wstring& pw, std::wstring& label)
{
    int classes = 0;
    bool l = false, u = false, d = false, s = false;
    for (wchar_t c : pw) {
        if (iswlower(c)) l = true;
        else if (iswupper(c)) u = true;
        else if (iswdigit(c)) d = true;
        else s = true;
    }
    classes = l + u + d + s;
    int score = 0;
    if (pw.size() >= 8) ++score;
    if (pw.size() >= 12) ++score;
    if (pw.size() >= 16) ++score;
    if (classes >= 3) ++score;
    if (pw.size() < 8) score = 0;
    score = (std::min)(score, 4);
    static const wchar_t* names[] = { L"rất yếu", L"yếu", L"trung bình", L"mạnh", L"rất mạnh" };
    label = names[score];
    return score;
}

} // namespace vault
