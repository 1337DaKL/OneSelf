#include "pch.h"
#include "PinLock.h"
#include "Core/Sdk/Errors.h"
#include <bcrypt.h>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace one {

namespace {

constexpr char kKey[] = "security.pin";
constexpr int kRounds = 50000;

std::wstring ToHex(const std::vector<unsigned char>& b)
{
    static const wchar_t* d = L"0123456789abcdef";
    std::wstring s;
    for (unsigned char c : b) {
        s += d[c >> 4];
        s += d[c & 15];
    }
    return s;
}

bool FromHex(const std::wstring& s, std::vector<unsigned char>& out)
{
    if (s.size() % 2)
        return false;
    out.clear();
    auto val = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        return -1;
    };
    for (size_t i = 0; i < s.size(); i += 2) {
        const int a = val(s[i]), b = val(s[i + 1]);
        if (a < 0 || b < 0)
            return false;
        out.push_back(static_cast<unsigned char>(a * 16 + b));
    }
    return true;
}

// SHA-256 lặp kRounds vòng trên (muối + PIN) để việc dò PIN bằng cách thử lần lượt tốn công hơn.
std::vector<unsigned char> Derive(const std::vector<unsigned char>& salt, const std::wstring& pin)
{
    std::vector<unsigned char> cur(salt);
    for (wchar_t c : pin) {
        cur.push_back(static_cast<unsigned char>(c & 0xFF));
        cur.push_back(static_cast<unsigned char>((c >> 8) & 0xFF));
    }
    std::vector<unsigned char> out(32);
    for (int i = 0; i < kRounds; ++i) {
        if (!BCRYPT_SUCCESS(::BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, cur.data(), static_cast<ULONG>(cur.size()), out.data(), 32)))
            throw Error(L"Không tính được mã băm cho PIN");
        cur.assign(out.begin(), out.end());
        cur.insert(cur.end(), salt.begin(), salt.end());
    }
    return out;
}

bool Equal(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b)
{
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);   // so sánh không dừng sớm
    return diff == 0;
}

} // namespace

bool PinLock::IsValidFormat(const std::wstring& pin)
{
    if (pin.size() < 4 || pin.size() > 8)
        return false;
    for (wchar_t c : pin)
        if (c < L'0' || c > L'9')
            return false;
    return true;
}

bool PinLock::HasPin() const
{
    return settings_.GetString(kKey, L"").rfind(L"v1:", 0) == 0;
}

void PinLock::SetPin(const std::wstring& pin)
{
    if (!IsValidFormat(pin))
        throw Error(L"Mã PIN phải gồm 4 đến 8 chữ số");
    std::vector<unsigned char> salt(16);
    if (!BCRYPT_SUCCESS(::BCryptGenRandom(nullptr, salt.data(), static_cast<ULONG>(salt.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw Error(L"Không tạo được số ngẫu nhiên cho PIN");
    settings_.SetRaw(kKey, L"v1:" + ToHex(salt) + L":" + ToHex(Derive(salt, pin)));
}

bool PinLock::Verify(const std::wstring& pin) const
{
    const std::wstring v = settings_.GetString(kKey, L"");
    if (v.rfind(L"v1:", 0) != 0)
        return false;
    const size_t colon = v.find(L':', 3);
    if (colon == std::wstring::npos)
        return false;
    std::vector<unsigned char> salt, hash;
    if (!FromHex(v.substr(3, colon - 3), salt) || !FromHex(v.substr(colon + 1), hash))
        return false;
    try {
        return Equal(Derive(salt, pin), hash);
    } catch (...) {
        return false;
    }
}

} // namespace one
