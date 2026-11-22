#pragma once
// Mã hóa của Kho mật khẩu (chỉ dùng BCrypt của Windows):
//   khóa  = PBKDF2-HMAC-SHA256(mật khẩu chủ UTF-8, salt 16 byte ngẫu nhiên, N vòng) -> 32 byte
//   blob  = nonce(12) | ciphertext | tag(16)  với AES-256-GCM; AAD = mã định danh mục (chống tráo dữ liệu)
// Khóa chỉ nằm trong RAM khi kho đang mở; xóa bằng SecureZeroMemory khi khóa kho.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vault {

using Bytes = std::vector<uint8_t>;

class SecureBytes {   // vùng nhớ tự xóa khi hủy
public:
    SecureBytes() = default;
    explicit SecureBytes(Bytes b) : b_(std::move(b)) {}
    SecureBytes(const SecureBytes&) = delete;
    SecureBytes& operator=(const SecureBytes&) = delete;
    SecureBytes(SecureBytes&& o) noexcept : b_(std::move(o.b_)) {}
    SecureBytes& operator=(SecureBytes&& o) noexcept
    {
        Clear();
        b_ = std::move(o.b_);
        return *this;
    }
    ~SecureBytes() { Clear(); }
    void Clear()
    {
        if (!b_.empty())
            ::SecureZeroMemory(b_.data(), b_.size());
        b_.clear();
    }
    bool         Empty() const { return b_.empty(); }
    const Bytes& Get() const { return b_; }

private:
    Bytes b_;
};

constexpr uint32_t kDefaultIterations = 600000;

Bytes       RandomBytes(size_t n);
SecureBytes DeriveKey(const std::wstring& password, const Bytes& salt, uint32_t iterations);
Bytes       Encrypt(const SecureBytes& key, const std::string& plain, const std::string& aad);
std::optional<std::string> Decrypt(const SecureBytes& key, const Bytes& blob, const std::string& aad);   // nullopt = sai khóa / bị sửa

std::string ToBase64(const Bytes& b);
Bytes       FromBase64(const std::string& s);

// Mật khẩu ngẫu nhiên (rejection sampling để phân bố đều).
std::wstring GeneratePassword(int length, bool symbols);
// Ước lượng độ mạnh: 0..4 + mô tả ngắn.
int          PasswordStrength(const std::wstring& pw, std::wstring& label);

} // namespace vault
