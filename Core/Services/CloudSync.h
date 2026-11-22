#pragma once
// Đồng bộ đám mây (MongoDB Atlas): dữ liệu vẫn nằm ở SQLite local; mỗi ngày tự đẩy 1 bản lên Atlas
// khi có mạng (lần đầu trong ngày), và có thể đẩy/tải thủ công.
//
// Trên Atlas (database mặc định "oneself", collection "backups"):
//   _id "latest"      — bản mới nhất
//   _id "YYYY-MM-DD"  — bản của từng ngày (lịch sử, khôi phục về ngày cũ)
// Mỗi tài liệu: { device, deviceName, savedAt, date, bytes, modules[], json: "<file oneself-data dạng chuỗi>" }.
// Lưu cả gói JSON dạng chuỗi để không vướng giới hạn tên trường của MongoDB (dấu chấm trong khóa cài đặt).
//
// Chuỗi kết nối (có mật khẩu) được mã hóa bằng DPAPI theo tài khoản Windows, lưu ở khóa "state.sync.uri"
// (tiền tố state. -> không bao giờ bị xuất ra JSON / gửi lên mây).

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "Core/Sdk/Json.h"

namespace one {

class CoreHost;
struct LocalTime;

struct CloudConfig {
    bool         enabled = false;
    std::wstring uri;                   // mongodb+srv://user:pass@host
    std::wstring database = L"oneself";
    std::wstring proxy;                 // trống = tự phát hiện; "none" = nối thẳng
};

struct CloudBackupInfo {
    std::wstring id, savedAt, device;
    int64_t      bytes = 0;
};

class CloudSync {
public:
    static constexpr UINT kDoneMessage = WM_APP + 150;   // worker -> cửa sổ chính

    explicit CloudSync(CoreHost& core) : core_(core) {}
    ~CloudSync();

    CloudConfig LoadConfig();
    void        SaveConfig(const CloudConfig& cfg);
    static std::wstring ReadEnvFile(const std::wstring& path);   // lấy MONGODB_URI (hoặc ghép USERNAME/PASSWORD)

    // Gọi từ CoreHost::Tick: tự đồng bộ 1 lần/ngày khi bật, có cấu hình và có mạng.
    void Tick(const LocalTime& now);
    // Đồng bộ ngay (nút "Đồng bộ ngay"); false nếu đang chạy hoặc chưa cấu hình.
    bool StartSync(bool manual);
    bool Busy() const { return running_; }
    // Cửa sổ chính gọi khi nhận kDoneMessage: ghi kết quả, báo người dùng.
    void OnWorkerDone();
    std::wstring StatusText();

    // Thao tác đồng bộ (chặn luồng gọi; giao diện hiện con trỏ chờ). Ném Error khi lỗi.
    std::wstring TestConnection(const CloudConfig& cfg);   // trả mô tả máy chủ
    std::vector<CloudBackupInfo> ListBackups(int limit = 30);
    Json         Download(const std::wstring& id);          // gói oneself-data

    static std::wstring Protect(const std::wstring& plain);     // DPAPI -> base64
    static std::wstring Unprotect(const std::wstring& b64);

private:
    static std::string ResolveProxy(const std::wstring& setting);
    void Worker(std::string uri, std::string proxy, std::string db, std::string payload, std::string date, std::string device,
                std::string deviceName, std::vector<std::string> modules, bool manual);
    std::wstring DeviceId();

    CoreHost&         core_;
    std::thread       thread_;
    std::atomic<bool> running_{ false };
    std::mutex        mu_;
    bool              resultReady_ = false, resultOk_ = false, resultManual_ = false;
    std::wstring      resultText_, resultDate_;
    int64_t           lastAttemptSerial_ = -1;   // phút (LocalTime::Serial) của lần thử tự động gần nhất
};

} // namespace one
