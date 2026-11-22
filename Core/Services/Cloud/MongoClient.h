#pragma once
// Client MongoDB tối thiểu, chỉ dùng API của Windows (không thư viện ngoài):
//   - chuỗi kết nối mongodb:// và mongodb+srv:// (tra DNS SRV/TXT bằng DnsQuery)
//   - TLS qua Schannel (kiểm tra chứng chỉ theo tên máy chủ)
//   - xác thực SCRAM-SHA-256, dự phòng SCRAM-SHA-1 (BCrypt: SHA-256, HMAC, PBKDF2)
//   - giao thức OP_MSG (MongoDB 3.6+), lệnh dạng Json -> BSON
// Đủ cho việc đồng bộ của OneSelf: hello, saslStart/saslContinue, update (upsert), find, drop.
// Mọi lỗi ném one::Error với thông báo tiếng Việt. Không an toàn đa luồng: mỗi luồng một đối tượng.

#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/Json.h"

namespace one::cloud {

struct MongoUri {
    std::string              user, password;      // đã giải mã %xx
    std::vector<std::string> hosts;               // "host:port"
    std::string              srvHost;             // mongodb+srv: tên để tra SRV
    std::string              authSource = "admin";
    std::string              defaultDb;
    bool                     tls = true;
    std::string              proxy;                // "host:port" hoặc "user:pass@host:port" (HTTP CONNECT); rỗng = nối thẳng

    static MongoUri Parse(const std::string& uri);   // ném Error nếu sai cú pháp
    std::string     Redacted() const;               // để ghi log: không có mật khẩu
};

class MongoClient {
public:
    MongoClient();
    ~MongoClient();
    MongoClient(const MongoClient&) = delete;
    MongoClient& operator=(const MongoClient&) = delete;

    // Kết nối tới primary + xác thực. timeoutMs áp cho mỗi lần chờ mạng.
    void Connect(const MongoUri& uri, int timeoutMs = 15000);
    void Close();

    // Chạy một lệnh trên db; ném Error nếu ok != 1 hoặc có writeErrors.
    Json Command(const std::string& db, Json cmd);

    // Tiện ích
    void UpsertById(const std::string& db, const std::string& coll, const Json& id, const Json& doc);
    Json FindById(const std::string& db, const std::string& coll, const Json& id);   // null nếu không có
    Json FindAll(const std::string& db, const std::string& coll, const Json& filter, const Json& projection, int limit);

    std::string ServerHost() const { return host_; }

    // Proxy của hệ thống: biến môi trường HTTPS_PROXY, sau đó cấu hình proxy Windows (IE/WinINet).
    static std::string DetectProxy();

    // SCRAM-SHA-256: tính thông điệp client-final + chữ ký máy chủ mong đợi (tách ra để tự kiểm thử).
    static std::string ScramClientFinal(const std::string& password, const std::string& clientFirstBare,
                                        const std::string& serverFirst, std::string& expectedServerSig,
                                        bool sha1 = false);
    // Kiểm thử SCRAM với bộ mẫu RFC 7677; trả chuỗi rỗng nếu đúng, ngược lại mô tả lỗi.
    static std::wstring SelfTest();

private:
    class Tls;
    void OpenHost(const std::string& hostPort, int timeoutMs);
    Json Hello();
    void Authenticate(const MongoUri& uri);
    void AuthenticateScram(const MongoUri& uri, bool sha1);
    Json RoundTrip(const Json& body);

    std::unique_ptr<Tls> tls_;
    std::string          host_;
    int32_t              requestId_ = 1;
    bool                 useTlsForOpen_ = true;
    std::string          proxy_;
};

} // namespace one::cloud
