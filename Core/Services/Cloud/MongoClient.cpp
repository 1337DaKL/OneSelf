#include "pch.h"
#include "Core/Services/Cloud/MongoClient.h"
#include "Core/Services/Cloud/Bson.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <bcrypt.h>
#include <random>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "dnsapi.lib")
#pragma comment(lib, "secur32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "winhttp.lib")
#include <winhttp.h>

namespace one::cloud {

namespace {

constexpr int32_t kOpMsg = 2013;

std::wstring W(const std::string& s) { return FromUtf8(s); }

[[noreturn]] void NetFail(const std::wstring& what, long code)
{
    wchar_t buf[32];
    swprintf_s(buf, L" (mã 0x%08lX)", static_cast<unsigned long>(code));
    throw Error(what + buf);
}

// ---------------------------------------------------------------- crypto (BCrypt)
using Bytes = std::vector<uint8_t>;

Bytes Hash(const Bytes& data, const Bytes* hmacKey, LPCWSTR algId = BCRYPT_SHA256_ALGORITHM, ULONG outLen = 32)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    NTSTATUS st = ::BCryptOpenAlgorithmProvider(&alg, algId, nullptr,
                                                hmacKey ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0);
    if (st != 0)
        NetFail(L"Không mở được SHA-256", st);
    BCRYPT_HASH_HANDLE h = nullptr;
    st = ::BCryptCreateHash(alg, &h, nullptr, 0, hmacKey ? const_cast<PUCHAR>(hmacKey->data()) : nullptr,
                            hmacKey ? static_cast<ULONG>(hmacKey->size()) : 0, 0);
    Bytes out(outLen);
    if (st == 0)
        st = ::BCryptHashData(h, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0);
    if (st == 0)
        st = ::BCryptFinishHash(h, out.data(), outLen, 0);
    if (h)
        ::BCryptDestroyHash(h);
    ::BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0)
        NetFail(L"Lỗi tính SHA-256", st);
    return out;
}

Bytes Sha256(const Bytes& d) { return Hash(d, nullptr); }
Bytes Hmac(const Bytes& key, const Bytes& d) { return Hash(d, &key); }
Bytes Hmac(const Bytes& key, const std::string& d) { return Hash(Bytes(d.begin(), d.end()), &key); }

Bytes Pbkdf2(const std::string& password, const Bytes& salt, ULONGLONG iterations, bool sha1 = false)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    NTSTATUS st = ::BCryptOpenAlgorithmProvider(&alg, sha1 ? BCRYPT_SHA1_ALGORITHM : BCRYPT_SHA256_ALGORITHM, nullptr,
                                                BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (st != 0)
        NetFail(L"Không mở được PBKDF2", st);
    const ULONG len = sha1 ? 20 : 32;
    Bytes out(len);
    st = ::BCryptDeriveKeyPBKDF2(alg, reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),
                                 static_cast<ULONG>(password.size()), const_cast<PUCHAR>(salt.data()),
                                 static_cast<ULONG>(salt.size()), iterations, out.data(), len, 0);
    ::BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0)
        NetFail(L"Lỗi PBKDF2", st);
    return out;
}

Bytes RandomBytes(size_t n)
{
    Bytes b(n);
    if (::BCryptGenRandom(nullptr, b.data(), static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw Error(L"Không tạo được số ngẫu nhiên");
    return b;
}

const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string Base64(const Bytes& d)
{
    std::string s;
    size_t i = 0;
    for (; i + 2 < d.size(); i += 3) {
        const uint32_t v = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
        s += kB64[(v >> 18) & 63];
        s += kB64[(v >> 12) & 63];
        s += kB64[(v >> 6) & 63];
        s += kB64[v & 63];
    }
    if (i + 1 == d.size()) {
        const uint32_t v = d[i] << 16;
        s += kB64[(v >> 18) & 63];
        s += kB64[(v >> 12) & 63];
        s += "==";
    } else if (i + 2 == d.size()) {
        const uint32_t v = (d[i] << 16) | (d[i + 1] << 8);
        s += kB64[(v >> 18) & 63];
        s += kB64[(v >> 12) & 63];
        s += kB64[(v >> 6) & 63];
        s += '=';
    }
    return s;
}

Bytes Unbase64(const std::string& s)
{
    Bytes out;
    uint32_t buf = 0;
    int bits = 0;
    for (char c : s) {
        if (c == '=')
            break;
        const char* p = strchr(kB64, c);
        if (!p || !c)
            throw Error(L"SCRAM: base64 không hợp lệ");
        buf = (buf << 6) | static_cast<uint32_t>(p - kB64);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buf >> bits) & 0xFF));
        }
    }
    return out;
}

std::string PercentDecode(const std::string& s)
{
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            r += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            r += s[i];
        }
    }
    return r;
}

// Thuộc tính "a=b,c=d" của thông điệp SCRAM.
std::string ScramAttr(const std::string& msg, char key)
{
    size_t pos = 0;
    while (pos < msg.size()) {
        size_t end = msg.find(',', pos);
        if (end == std::string::npos)
            end = msg.size();
        if (end - pos >= 2 && msg[pos] == key && msg[pos + 1] == '=')
            return msg.substr(pos + 2, end - pos - 2);
        pos = end + 1;
    }
    return {};
}

void WsaStartupOnce()
{
    static bool done = false;
    if (!done) {
        WSADATA wsa;
        if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            throw Error(L"Không khởi tạo được Winsock");
        done = true;
    }
}

} // namespace

// ============================================================================
// MongoUri
// ============================================================================

MongoUri MongoUri::Parse(const std::string& raw)
{
    MongoUri u;
    std::string s = raw;
    while (!s.empty() && isspace(static_cast<unsigned char>(s.back())))
        s.pop_back();
    while (!s.empty() && isspace(static_cast<unsigned char>(s.front())))
        s.erase(s.begin());
    bool srv = false;
    if (s.rfind("mongodb+srv://", 0) == 0) {
        srv = true;
        s = s.substr(14);
    } else if (s.rfind("mongodb://", 0) == 0) {
        s = s.substr(10);
    } else {
        throw Error(L"Chuỗi kết nối phải bắt đầu bằng mongodb:// hoặc mongodb+srv://");
    }
    // Tách tài khoản trước (theo '@' cuối cùng) để mật khẩu chưa mã hóa chứa / ? vẫn đọc đúng.
    std::string cred;
    {
        const size_t lastAt = s.rfind('@');
        if (lastAt != std::string::npos) {
            cred = s.substr(0, lastAt);
            s = s.substr(lastAt + 1);
        }
    }
    std::string query;
    const size_t q = s.find('?');
    if (q != std::string::npos) {
        query = s.substr(q + 1);
        s = s.substr(0, q);
    }
    std::string path;
    const size_t slash = s.find('/');
    if (slash != std::string::npos) {
        path = s.substr(slash + 1);
        s = s.substr(0, slash);
    }
    if (!cred.empty()) {
        const size_t colon = cred.find(':');
        u.user = PercentDecode(cred.substr(0, colon));
        if (colon != std::string::npos)
            u.password = PercentDecode(cred.substr(colon + 1));
        if (u.password.size() >= 2 && u.password.front() == '<' && u.password.back() == '>')
            throw Error(L"Mật khẩu trong chuỗi kết nối vẫn là chỗ giữ chỗ " + W(u.password) +
                        L". Hãy thay bằng mật khẩu thật của database user trên Atlas.");
    }
    if (s.empty())
        throw Error(L"Chuỗi kết nối thiếu tên máy chủ");
    u.defaultDb = PercentDecode(path);
    if (srv) {
        if (s.find(',') != std::string::npos || s.find(':') != std::string::npos)
            throw Error(L"mongodb+srv:// chỉ được có một tên máy chủ, không kèm cổng");
        u.srvHost = s;
    } else {
        size_t pos = 0;
        while (pos <= s.size()) {
            size_t end = s.find(',', pos);
            if (end == std::string::npos)
                end = s.size();
            std::string h = s.substr(pos, end - pos);
            if (!h.empty())
                u.hosts.push_back(h.find(':') == std::string::npos ? h + ":27017" : h);
            pos = end + 1;
        }
        u.tls = false;   // mongodb:// mặc định không TLS trừ khi tls=true
    }
    // Tham số truy vấn
    size_t pos = 0;
    while (pos < query.size()) {
        size_t end = query.find('&', pos);
        if (end == std::string::npos)
            end = query.size();
        const std::string kv = query.substr(pos, end - pos);
        const size_t eq = kv.find('=');
        const std::string k = kv.substr(0, eq), v = eq == std::string::npos ? "" : PercentDecode(kv.substr(eq + 1));
        if (k == "authSource")
            u.authSource = v;
        else if ((k == "tls" || k == "ssl"))
            u.tls = v == "true";
        pos = end + 1;
    }
    if (u.user.empty())
        throw Error(L"Chuỗi kết nối thiếu tên đăng nhập (user:password@...)");
    return u;
}

std::string MongoUri::Redacted() const
{
    std::string h = srvHost.empty() ? (hosts.empty() ? "" : hosts.front()) : srvHost;
    return (srvHost.empty() ? "mongodb://" : "mongodb+srv://") + user + ":***@" + h;
}

// ============================================================================
// TLS (Schannel) trên socket TCP
// ============================================================================

class MongoClient::Tls {
public:
    ~Tls() { Close(); }

    void Open(const std::string& host, int port, bool useTls, int timeoutMs, const std::string& proxy)
    {
        WsaStartupOnce();
        useTls_ = useTls;
        if (!proxy.empty()) {
            OpenViaProxy(host, port, timeoutMs, proxy);
            if (useTls_)
                Handshake(host);
            return;
        }
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        addrinfo* res = nullptr;
        if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0)
            throw Error(L"Không phân giải được tên máy chủ " + W(host) + L" (kiểm tra kết nối mạng)");
        for (addrinfo* a = res; a; a = a->ai_next) {
            sock_ = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (sock_ == INVALID_SOCKET)
                continue;
            DWORD to = static_cast<DWORD>(timeoutMs);
            ::setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
            ::setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&to), sizeof(to));
            // connect có giới hạn thời gian: non-blocking + select
            u_long nb = 1;
            ::ioctlsocket(sock_, FIONBIO, &nb);
            ::connect(sock_, a->ai_addr, static_cast<int>(a->ai_addrlen));
            fd_set w;
            FD_ZERO(&w);
            FD_SET(sock_, &w);
            timeval tv{ timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
            const bool ok = ::select(0, nullptr, &w, nullptr, &tv) == 1;
            nb = 0;
            ::ioctlsocket(sock_, FIONBIO, &nb);
            int err = 0;
            int len = sizeof(err);
            ::getsockopt(sock_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
            if (ok && err == 0)
                break;
            ::closesocket(sock_);
            sock_ = INVALID_SOCKET;
        }
        ::freeaddrinfo(res);
        if (sock_ == INVALID_SOCKET)
            throw Error(L"Không kết nối được tới " + W(host) + L":" + std::to_wstring(port) +
                        L". Kiểm tra mạng và danh sách IP được phép (Network Access) của Atlas.");
        if (useTls_)
            Handshake(host);
    }

    // Mạng công ty: TCP tới proxy rồi "CONNECT host:port" (hỗ trợ Basic auth nếu có user:pass@).
    void OpenViaProxy(const std::string& host, int port, int timeoutMs, std::string proxy)
    {
        std::string auth;
        const size_t scheme = proxy.find("://");
        if (scheme != std::string::npos)
            proxy = proxy.substr(scheme + 3);
        while (!proxy.empty() && proxy.back() == '/')
            proxy.pop_back();
        const size_t at = proxy.rfind('@');
        if (at != std::string::npos) {
            const std::string cred = PercentDecode(proxy.substr(0, at));
            auth = Base64(Bytes(cred.begin(), cred.end()));
            proxy = proxy.substr(at + 1);
        }
        const size_t colon = proxy.rfind(':');
        const std::string ph = proxy.substr(0, colon);
        const int pp = colon == std::string::npos ? 8080 : std::atoi(proxy.substr(colon + 1).c_str());
        const bool tls = useTls_;
        useTls_ = false;
        Open(ph, pp, false, timeoutMs, std::string());
        useTls_ = tls;
        std::string req = "CONNECT " + host + ":" + std::to_string(port) + " HTTP/1.1\r\nHost: " + host + ":" +
                          std::to_string(port) + "\r\n";
        if (!auth.empty())
            req += "Proxy-Authorization: Basic " + auth + "\r\n";
        req += "\r\n";
        SendRaw(reinterpret_cast<const uint8_t*>(req.data()), req.size());
        std::string resp;
        while (resp.find("\r\n\r\n") == std::string::npos) {
            char c;
            const int r = ::recv(sock_, &c, 1, 0);
            if (r <= 0)
                throw Error(L"Proxy " + W(ph) + L" đóng kết nối");
            resp += c;
            if (resp.size() > 8192)
                throw Error(L"Phản hồi proxy quá dài");
        }
        const size_t sp = resp.find(' ');
        const int code = sp == std::string::npos ? 0 : std::atoi(resp.c_str() + sp + 1);
        if (code != 200)
            throw Error(L"Proxy " + W(ph) + L" từ chối kết nối tới " + W(host) + L":" + std::to_wstring(port) + L" (HTTP " +
                        std::to_wstring(code) + L")");
    }

    void Close()
    {
        if (haveCtx_) {
            ::DeleteSecurityContext(&ctx_);
            haveCtx_ = false;
        }
        if (haveCred_) {
            ::FreeCredentialsHandle(&cred_);
            haveCred_ = false;
        }
        if (sock_ != INVALID_SOCKET) {
            ::closesocket(sock_);
            sock_ = INVALID_SOCKET;
        }
        plain_.clear();
        raw_.clear();
    }

    void Send(const uint8_t* data, size_t size)
    {
        if (!useTls_) {
            SendRaw(data, size);
            return;
        }
        size_t off = 0;
        while (off < size) {
            const size_t chunk = (std::min)(size - off, static_cast<size_t>(sizes_.cbMaximumMessage));
            std::vector<uint8_t> buf(sizes_.cbHeader + chunk + sizes_.cbTrailer);
            std::memcpy(buf.data() + sizes_.cbHeader, data + off, chunk);
            SecBuffer bufs[4] = {
                { sizes_.cbHeader, SECBUFFER_STREAM_HEADER, buf.data() },
                { static_cast<ULONG>(chunk), SECBUFFER_DATA, buf.data() + sizes_.cbHeader },
                { sizes_.cbTrailer, SECBUFFER_STREAM_TRAILER, buf.data() + sizes_.cbHeader + chunk },
                { 0, SECBUFFER_EMPTY, nullptr },
            };
            SecBufferDesc desc{ SECBUFFER_VERSION, 4, bufs };
            const SECURITY_STATUS st = ::EncryptMessage(&ctx_, 0, &desc, 0);
            if (st != SEC_E_OK)
                NetFail(L"Lỗi mã hóa TLS", st);
            SendRaw(buf.data(), bufs[0].cbBuffer + bufs[1].cbBuffer + bufs[2].cbBuffer);
            off += chunk;
        }
    }

    // Đọc đúng n byte dữ liệu đã giải mã.
    void Recv(uint8_t* out, size_t n)
    {
        while (plain_.size() < n) {
            if (!useTls_) {
                uint8_t tmp[16384];
                const int r = ::recv(sock_, reinterpret_cast<char*>(tmp), sizeof(tmp), 0);
                if (r <= 0)
                    throw Error(L"Máy chủ đóng kết nối hoặc quá thời gian chờ");
                plain_.insert(plain_.end(), tmp, tmp + r);
                continue;
            }
            DecryptMore();
        }
        std::memcpy(out, plain_.data(), n);
        plain_.erase(plain_.begin(), plain_.begin() + static_cast<std::ptrdiff_t>(n));
    }

private:
    void SendRaw(const uint8_t* p, size_t n)
    {
        while (n) {
            const int r = ::send(sock_, reinterpret_cast<const char*>(p), static_cast<int>(n), 0);
            if (r <= 0)
                throw Error(L"Gửi dữ liệu tới máy chủ thất bại");
            p += r;
            n -= static_cast<size_t>(r);
        }
    }

    void ReadRawMore()
    {
        uint8_t tmp[16384];
        const int r = ::recv(sock_, reinterpret_cast<char*>(tmp), sizeof(tmp), 0);
        if (r <= 0)
            throw Error(L"Máy chủ đóng kết nối hoặc quá thời gian chờ");
        raw_.insert(raw_.end(), tmp, tmp + r);
    }

    void Handshake(const std::string& host)
    {
        SCHANNEL_CRED sc{};
        sc.dwVersion = SCHANNEL_CRED_VERSION;
        sc.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_USE_STRONG_CRYPTO | SCH_CRED_NO_DEFAULT_CREDS;
        SECURITY_STATUS st = ::AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W), SECPKG_CRED_OUTBOUND,
                                                         nullptr, &sc, nullptr, nullptr, &cred_, nullptr);
        if (st != SEC_E_OK)
            NetFail(L"Không khởi tạo được TLS", st);
        haveCred_ = true;
        const std::wstring target = W(host);
        const DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                          ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
        DWORD attrs = 0;
        bool first = true;
        for (;;) {
            SecBuffer inBufs[2] = { { static_cast<ULONG>(raw_.size()), SECBUFFER_TOKEN, raw_.empty() ? nullptr : raw_.data() },
                                    { 0, SECBUFFER_EMPTY, nullptr } };
            SecBufferDesc inDesc{ SECBUFFER_VERSION, 2, inBufs };
            SecBuffer outBuf{ 0, SECBUFFER_TOKEN, nullptr };
            SecBufferDesc outDesc{ SECBUFFER_VERSION, 1, &outBuf };
            st = ::InitializeSecurityContextW(&cred_, first ? nullptr : &ctx_, const_cast<LPWSTR>(target.c_str()), req, 0, 0,
                                              first ? nullptr : &inDesc, 0, first ? &ctx_ : nullptr, &outDesc, &attrs,
                                              nullptr);
            if (first)
                haveCtx_ = true;
            first = false;
            if (outBuf.cbBuffer && outBuf.pvBuffer) {
                SendRaw(static_cast<uint8_t*>(outBuf.pvBuffer), outBuf.cbBuffer);
                ::FreeContextBuffer(outBuf.pvBuffer);
            }
            if (st == SEC_E_INCOMPLETE_MESSAGE) {
                ReadRawMore();
                continue;
            }
            // Máy chủ (Atlas) hỏi chứng chỉ client tùy chọn: không có -> gọi lại, tiếp tục ẩn danh.
            if (st == SEC_I_INCOMPLETE_CREDENTIALS)
                continue;
            // Giữ phần dữ liệu thừa (thuộc bản tin tiếp theo).
            if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer)
                raw_.erase(raw_.begin(), raw_.end() - inBufs[1].cbBuffer);
            else if (st != SEC_E_INCOMPLETE_MESSAGE)
                raw_.clear();
            if (st == SEC_E_OK)
                break;
            if (st == SEC_I_CONTINUE_NEEDED) {
                if (raw_.empty())
                    ReadRawMore();
                continue;
            }
            if (st == SEC_E_UNTRUSTED_ROOT || st == SEC_E_WRONG_PRINCIPAL || st == SEC_E_CERT_EXPIRED)
                NetFail(L"Chứng chỉ TLS của máy chủ không hợp lệ", st);
            NetFail(L"Bắt tay TLS thất bại", st);
        }
        st = ::QueryContextAttributesW(&ctx_, SECPKG_ATTR_STREAM_SIZES, &sizes_);
        if (st != SEC_E_OK)
            NetFail(L"Không đọc được thông số TLS", st);
    }

    void DecryptMore()
    {
        for (;;) {
            if (!raw_.empty()) {
                SecBuffer bufs[4] = { { static_cast<ULONG>(raw_.size()), SECBUFFER_DATA, raw_.data() },
                                      { 0, SECBUFFER_EMPTY, nullptr },
                                      { 0, SECBUFFER_EMPTY, nullptr },
                                      { 0, SECBUFFER_EMPTY, nullptr } };
                SecBufferDesc desc{ SECBUFFER_VERSION, 4, bufs };
                const SECURITY_STATUS st = ::DecryptMessage(&ctx_, &desc, 0, nullptr);
                if (st == SEC_E_OK || st == SEC_I_RENEGOTIATE) {
                    std::vector<uint8_t> extra;
                    for (auto& b : bufs) {
                        if (b.BufferType == SECBUFFER_DATA && b.cbBuffer)
                            plain_.insert(plain_.end(), static_cast<uint8_t*>(b.pvBuffer),
                                          static_cast<uint8_t*>(b.pvBuffer) + b.cbBuffer);
                        if (b.BufferType == SECBUFFER_EXTRA && b.cbBuffer)
                            extra.assign(static_cast<uint8_t*>(b.pvBuffer), static_cast<uint8_t*>(b.pvBuffer) + b.cbBuffer);
                    }
                    raw_ = std::move(extra);
                    if (st == SEC_I_RENEGOTIATE)
                        Renegotiate();
                    return;
                }
                if (st == SEC_I_CONTEXT_EXPIRED)
                    throw Error(L"Máy chủ đã đóng phiên TLS");
                if (st != SEC_E_INCOMPLETE_MESSAGE)
                    NetFail(L"Lỗi giải mã TLS", st);
            }
            ReadRawMore();
        }
    }

    // TLS 1.3: vé phiên sau bắt tay -> cho Schannel xử lý tiếp.
    void Renegotiate()
    {
        const DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                          ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
        DWORD attrs = 0;
        SecBuffer inBufs[2] = { { static_cast<ULONG>(raw_.size()), SECBUFFER_TOKEN, raw_.empty() ? nullptr : raw_.data() },
                                { 0, SECBUFFER_EMPTY, nullptr } };
        SecBufferDesc inDesc{ SECBUFFER_VERSION, 2, inBufs };
        SecBuffer outBuf{ 0, SECBUFFER_TOKEN, nullptr };
        SecBufferDesc outDesc{ SECBUFFER_VERSION, 1, &outBuf };
        const SECURITY_STATUS st =
            ::InitializeSecurityContextW(&cred_, &ctx_, nullptr, req, 0, 0, &inDesc, 0, nullptr, &outDesc, &attrs, nullptr);
        if (outBuf.cbBuffer && outBuf.pvBuffer) {
            SendRaw(static_cast<uint8_t*>(outBuf.pvBuffer), outBuf.cbBuffer);
            ::FreeContextBuffer(outBuf.pvBuffer);
        }
        if (inBufs[1].BufferType == SECBUFFER_EXTRA && inBufs[1].cbBuffer)
            raw_.erase(raw_.begin(), raw_.end() - inBufs[1].cbBuffer);
        else
            raw_.clear();
        if (st != SEC_E_OK && st != SEC_I_CONTINUE_NEEDED)
            NetFail(L"Lỗi TLS sau bắt tay", st);
    }

    SOCKET                    sock_ = INVALID_SOCKET;
    bool                      useTls_ = true;
    CredHandle                cred_{};
    CtxtHandle                ctx_{};
    bool                      haveCred_ = false, haveCtx_ = false;
    SecPkgContext_StreamSizes sizes_{};
    std::vector<uint8_t>      raw_;     // dữ liệu mã hóa đã nhận, chưa giải mã
    std::vector<uint8_t>      plain_;   // dữ liệu đã giải mã, chưa đọc
};

// ============================================================================
// MongoClient
// ============================================================================

MongoClient::MongoClient() = default;
MongoClient::~MongoClient() = default;

std::string MongoClient::DetectProxy()
{
    for (const char* name : { "HTTPS_PROXY", "https_proxy", "ALL_PROXY", "HTTP_PROXY", "http_proxy" }) {
        char* v = nullptr;
        size_t n = 0;
        if (_dupenv_s(&v, &n, name) == 0 && v) {
            std::string s(v);
            free(v);
            if (!s.empty())
                return s;
        }
    }
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
    std::string result;
    if (::WinHttpGetIEProxyConfigForCurrentUser(&ie)) {
        if (ie.lpszProxy) {
            // "host:port" hoặc "http=h:p;https=h:p"
            std::string s = ToUtf8(ie.lpszProxy);
            const size_t https = s.find("https=");
            if (https != std::string::npos) {
                s = s.substr(https + 6);
                s = s.substr(0, s.find(';'));
            } else if (s.find('=') != std::string::npos) {
                const size_t http = s.find("http=");
                s = http == std::string::npos ? "" : s.substr(http + 5);
                s = s.substr(0, s.find(';'));
            }
            result = s;
        }
        if (ie.lpszProxy) ::GlobalFree(ie.lpszProxy);
        if (ie.lpszProxyBypass) ::GlobalFree(ie.lpszProxyBypass);
        if (ie.lpszAutoConfigUrl) ::GlobalFree(ie.lpszAutoConfigUrl);
    }
    return result;
}

void MongoClient::Close()
{
    tls_.reset();
    host_.clear();
}

void MongoClient::OpenHost(const std::string& hostPort, int timeoutMs)
{
    const size_t colon = hostPort.rfind(':');
    const std::string host = hostPort.substr(0, colon);
    const int port = colon == std::string::npos ? 27017 : std::stoi(hostPort.substr(colon + 1));
    tls_ = std::make_unique<Tls>();
    tls_->Open(host, port, useTlsForOpen_, timeoutMs, proxy_);
    host_ = hostPort;
}

Json MongoClient::RoundTrip(const Json& body)
{
    if (!tls_)
        throw Error(L"Chưa kết nối MongoDB");
    const std::vector<uint8_t> bson = ToBson(body);
    std::vector<uint8_t> msg;
    auto put32 = [&](int32_t v) {
        for (int i = 0; i < 4; ++i)
            msg.push_back(static_cast<uint8_t>((static_cast<uint32_t>(v) >> (8 * i)) & 0xFF));
    };
    const int32_t reqId = requestId_++;
    put32(static_cast<int32_t>(16 + 4 + 1 + bson.size()));
    put32(reqId);
    put32(0);
    put32(kOpMsg);
    put32(0);           // flagBits
    msg.push_back(0);   // section kind 0: body
    msg.insert(msg.end(), bson.begin(), bson.end());
    tls_->Send(msg.data(), msg.size());

    uint8_t header[16];
    tls_->Recv(header, 16);
    auto get32 = [](const uint8_t* p) {
        return static_cast<int32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
    };
    const int32_t len = get32(header);
    const int32_t opCode = get32(header + 12);
    if (len < 21 || len > 48 * 1024 * 1024)
        throw Error(L"Phản hồi MongoDB có độ dài bất thường");
    std::vector<uint8_t> rest(static_cast<size_t>(len) - 16);
    tls_->Recv(rest.data(), rest.size());
    if (opCode != kOpMsg)
        throw Error(L"Phản hồi MongoDB không phải OP_MSG");
    size_t pos = 4;   // bỏ flagBits
    while (pos < rest.size()) {
        const uint8_t kind = rest[pos++];
        if (kind == 0)
            return FromBson(rest.data() + pos, rest.size() - pos);
        if (pos + 4 > rest.size())
            break;
        pos += static_cast<size_t>(get32(rest.data() + pos));   // section kind 1: bỏ qua
    }
    throw Error(L"Phản hồi MongoDB thiếu phần thân");
}

Json MongoClient::Command(const std::string& db, Json cmd)
{
    cmd["$db"] = db;
    Json r = RoundTrip(cmd);
    const bool ok = r.contains("ok") && r["ok"].is_number() && r["ok"].get<double>() == 1.0;
    if (!ok) {
        std::string msg = r.value("errmsg", std::string("lỗi không rõ"));
        const std::string code = r.contains("codeName") && r["codeName"].is_string() ? r["codeName"].get<std::string>() : "";
        // Atlas báo "bad auth : authentication failed" với codeName "AtlasError" (không phải AuthenticationFailed).
        if (code == "AuthenticationFailed" || msg.find("bad auth") != std::string::npos ||
            msg.find("authentication failed") != std::string::npos)
            throw Error(L"Sai tên đăng nhập hoặc mật khẩu MongoDB (Atlas: kiểm tra Database Access, mật khẩu không còn "
                        L"chỗ giữ chỗ <db_password>, ký tự đặc biệt phải mã hóa %xx)");
        if (code == "Unauthorized")
            throw Error(L"Tài khoản MongoDB không có quyền: " + W(msg));
        throw Error(L"MongoDB báo lỗi: " + W(msg) + (code.empty() ? L"" : L" (" + W(code) + L")"));
    }
    if (r.contains("writeErrors") && r["writeErrors"].is_array() && !r["writeErrors"].empty()) {
        const auto& e = r["writeErrors"][0];
        throw Error(L"MongoDB từ chối ghi: " + W(e.value("errmsg", std::string("?"))));
    }
    return r;
}

Json MongoClient::Hello()
{
    return Command("admin", Json{ { "hello", 1 } });
}

void MongoClient::Connect(const MongoUri& uri, int timeoutMs)
{
    Close();
    std::vector<std::string> hosts = uri.hosts;
    std::string authSource = uri.authSource;
    useTlsForOpen_ = uri.tls;
    proxy_ = uri.proxy;
    if (!uri.srvHost.empty()) {
        // _mongodb._tcp.<host> -> danh sách máy chủ thật
        const std::wstring name = L"_mongodb._tcp." + W(uri.srvHost);
        PDNS_RECORDW rec = nullptr;
        const DNS_STATUS st = ::DnsQuery_W(name.c_str(), DNS_TYPE_SRV, DNS_QUERY_STANDARD, nullptr, &rec, nullptr);
        if (st != 0 || !rec)
            throw Error(L"Không tra được bản ghi DNS SRV của " + W(uri.srvHost) + L" (kiểm tra kết nối mạng)");
        for (PDNS_RECORDW r = rec; r; r = r->pNext)
            if (r->wType == DNS_TYPE_SRV)
                hosts.push_back(ToUtf8(r->Data.SRV.pNameTarget) + ":" + std::to_string(r->Data.SRV.wPort));
        ::DnsRecordListFree(rec, DnsFreeRecordList);
        // TXT có thể chứa authSource / replicaSet
        PDNS_RECORDW txt = nullptr;
        if (::DnsQuery_W(W(uri.srvHost).c_str(), DNS_TYPE_TEXT, DNS_QUERY_STANDARD, nullptr, &txt, nullptr) == 0 && txt) {
            for (PDNS_RECORDW r = txt; r; r = r->pNext) {
                if (r->wType != DNS_TYPE_TEXT)
                    continue;
                for (DWORD i = 0; i < r->Data.TXT.dwStringCount; ++i) {
                    const std::string t = ToUtf8(r->Data.TXT.pStringArray[i]);
                    const size_t p = t.find("authSource=");
                    if (p != std::string::npos && uri.authSource == "admin") {
                        size_t e = t.find('&', p);
                        authSource = t.substr(p + 11, e == std::string::npos ? std::string::npos : e - p - 11);
                    }
                }
            }
            ::DnsRecordListFree(txt, DnsFreeRecordList);
        }
    }
    if (hosts.empty())
        throw Error(L"Không có máy chủ MongoDB nào để kết nối");

    std::wstring lastError;
    for (const auto& h : hosts) {
        try {
            OpenHost(h, timeoutMs);
            Json hello = Hello();
            const bool primary = hello.value("isWritablePrimary", false) || hello.value("ismaster", false);
            if (!primary && hello.contains("primary") && hello["primary"].is_string()) {
                const std::string p = hello["primary"].get<std::string>();
                Close();
                OpenHost(p, timeoutMs);
                hello = Hello();
                if (!hello.value("isWritablePrimary", false))
                    throw Error(L"Máy chủ " + W(p) + L" không phải primary");
            } else if (!primary) {
                throw Error(L"Máy chủ " + W(h) + L" không phải primary");
            }
            MongoUri a = uri;
            a.authSource = authSource;
            Authenticate(a);
            return;
        } catch (const std::exception& e) {
            lastError = WhatW(e);
            Close();
            if (lastError.find(L"Sai tên đăng nhập") != std::wstring::npos)
                break;   // sai mật khẩu: thử máy khác cũng vô ích
        }
    }
    throw Error(lastError.empty() ? L"Không kết nối được MongoDB" : lastError);
}

std::string MongoClient::ScramClientFinal(const std::string& password, const std::string& firstBare,
                                          const std::string& serverFirst, std::string& expectedServerSig, bool sha1)
{
    // sha1 = SCRAM-SHA-1 (RFC 5802): HMAC/H dùng SHA-1; mật khẩu đã được MongoDB băm MD5 trước (xem Authenticate).
    LPCWSTR alg = sha1 ? BCRYPT_SHA1_ALGORITHM : BCRYPT_SHA256_ALGORITHM;
    const ULONG len = sha1 ? 20 : 32;
    auto H = [&](const Bytes& d) { return Hash(d, nullptr, alg, len); };
    auto Hm = [&](const Bytes& key, const std::string& d) { return Hash(Bytes(d.begin(), d.end()), &key, alg, len); };
    const std::string serverNonce = ScramAttr(serverFirst, 'r');
    const Bytes salted = Pbkdf2(password, Unbase64(ScramAttr(serverFirst, 's')),
                                static_cast<ULONGLONG>(std::atoi(ScramAttr(serverFirst, 'i').c_str())), sha1);
    const Bytes clientKey = Hm(salted, "Client Key");
    const Bytes storedKey = H(clientKey);
    const std::string finalNoProof = "c=biws,r=" + serverNonce;
    const std::string authMessage = firstBare + "," + serverFirst + "," + finalNoProof;
    const Bytes clientSig = Hm(storedKey, authMessage);
    Bytes proof(clientKey.size());
    for (size_t i = 0; i < proof.size(); ++i)
        proof[i] = clientKey[i] ^ clientSig[i];
    const Bytes serverKey = Hm(salted, "Server Key");
    expectedServerSig = Base64(Hm(serverKey, authMessage));
    return finalNoProof + ",p=" + Base64(proof);
}

std::wstring MongoClient::SelfTest()
{
    // RFC 7677 mục 3
    std::string sig;
    const std::string fin = ScramClientFinal(
        "pencil", "n=user,r=rOprNGfwEbeRWgbNEkqO",
        "r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096", sig);
    const std::string want = "c=biws,r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
                             "p=dHzbZapWIk4jUhN+Ute9ytag9zjfMHgsqmmiz7AndVQ=";
    if (fin != want)
        return L"SCRAM client-final sai: " + W(fin);
    if (sig != "6rriTRBi23WpRR/wtup+mMhUZUn/dB5nLTJRsjl95G4=")
        return L"SCRAM server signature sai: " + W(sig);
    return {};
}

void MongoClient::Authenticate(const MongoUri& uri)
{
    // Ưu tiên SCRAM-SHA-256; nếu máy chủ từ chối (user chỉ có thông tin SCRAM-SHA-1, hoặc thông tin SHA-256 lệch)
    // thì thử SCRAM-SHA-1 như các driver chính thức. Kết nối vẫn dùng lại được sau một lần xác thực thất bại.
    try {
        AuthenticateScram(uri, false);
    } catch (const std::exception& e256) {
        const std::wstring msg256 = WhatW(e256);
        if (msg256.find(L"Sai tên đăng nhập") == std::wstring::npos)
            throw;
        try {
            AuthenticateScram(uri, true);
        } catch (const std::exception&) {
            throw Error(msg256);   // cả hai đều sai: báo lỗi gốc
        }
    }
}

void MongoClient::AuthenticateScram(const MongoUri& uri, bool sha1)
{
    // RFC 5802 / 7677. Mật khẩu ASCII/UTF-8 thường không cần SASLprep.
    std::string user;
    for (char c : uri.user) {
        if (c == '=')
            user += "=3D";
        else if (c == ',')
            user += "=2C";
        else
            user += c;
    }
    std::string nonce = Base64(RandomBytes(24));
    const std::string firstBare = "n=" + user + ",r=" + nonce;
    const std::string first = "n,," + firstBare;
    auto bin = [](const std::string& s) { return Json::binary(std::vector<uint8_t>(s.begin(), s.end())); };
    auto text = [](const Json& b) {
        const auto& v = b.get_binary();
        return std::string(v.begin(), v.end());
    };

    std::string password = uri.password;
    if (sha1) {
        // MongoDB: mật khẩu SCRAM-SHA-1 = hex(MD5(user + ":mongo:" + password))
        const std::string src = uri.user + ":mongo:" + uri.password;
        const Bytes md5 = Hash(Bytes(src.begin(), src.end()), nullptr, BCRYPT_MD5_ALGORITHM, 16);
        static const char kHex[] = "0123456789abcdef";
        password.clear();
        for (uint8_t b : md5) {
            password += kHex[b >> 4];
            password += kHex[b & 15];
        }
    }

    Json r = Command(uri.authSource, Json{ { "saslStart", 1 }, { "mechanism", sha1 ? "SCRAM-SHA-1" : "SCRAM-SHA-256" },
                                           { "payload", bin(first) }, { "autoAuthorize", 1 },
                                           { "options", Json{ { "skipEmptyExchange", true } } } });
    const Json conv = r["conversationId"];
    const std::string serverFirst = text(r["payload"]);
    const std::string serverNonce = ScramAttr(serverFirst, 'r');
    const std::string salt = ScramAttr(serverFirst, 's');
    const int iterations = std::atoi(ScramAttr(serverFirst, 'i').c_str());
    if (serverNonce.rfind(nonce, 0) != 0 || salt.empty() || iterations < 4096)
        throw Error(L"Máy chủ MongoDB trả thông điệp xác thực không hợp lệ");

    std::string expected;
    const std::string clientFinal = ScramClientFinal(password, firstBare, serverFirst, expected, sha1);

    r = Command(uri.authSource, Json{ { "saslContinue", 1 }, { "conversationId", conv }, { "payload", bin(clientFinal) } });
    const std::string serverFinal = text(r["payload"]);
    if (ScramAttr(serverFinal, 'v') != expected)
        throw Error(L"Không xác minh được máy chủ MongoDB (chữ ký SCRAM sai)");
    int guard = 0;
    while (!r.value("done", false) && guard++ < 3)
        r = Command(uri.authSource, Json{ { "saslContinue", 1 }, { "conversationId", conv }, { "payload", bin("") } });
    if (!r.value("done", false))
        throw Error(L"Xác thực MongoDB không hoàn tất");
}

void MongoClient::UpsertById(const std::string& db, const std::string& coll, const Json& id, const Json& doc)
{
    Json d = doc;
    d["_id"] = id;
    Command(db, Json{ { "update", coll },
                      { "updates", Json::array({ Json{ { "q", Json{ { "_id", id } } }, { "u", d }, { "upsert", true } } }) },
                      { "ordered", true } });
}

Json MongoClient::FindById(const std::string& db, const std::string& coll, const Json& id)
{
    Json r = Command(db, Json{ { "find", coll }, { "filter", Json{ { "_id", id } } }, { "limit", 1 }, { "singleBatch", true } });
    const Json& batch = r["cursor"]["firstBatch"];
    return batch.is_array() && !batch.empty() ? batch[0] : Json();
}

Json MongoClient::FindAll(const std::string& db, const std::string& coll, const Json& filter, const Json& projection,
                          int limit)
{
    Json cmd{ { "find", coll }, { "filter", filter.is_null() ? Json::object() : filter }, { "limit", limit },
              { "singleBatch", true }, { "sort", Json{ { "_id", -1 } } } };
    if (!projection.is_null())
        cmd["projection"] = projection;
    Json r = Command(db, cmd);
    return r["cursor"]["firstBatch"];
}

} // namespace one::cloud
