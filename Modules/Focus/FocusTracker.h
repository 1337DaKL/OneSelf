#pragma once
// Bộ lấy mẫu: mỗi vài giây xem cửa sổ đang ở phía trước là ứng dụng/trang web nào (chỉ khi bạn đang thao tác với máy),
// cộng dồn số giây vào CSDL, và hiện hộp nhắc giữa màn hình khi dùng mạng xã hội vượt hạn mức.
// Mọi thứ chạy trên máy này; không có gì được gửi ra ngoài.

#include <map>
#include <memory>
#include <string>
#include "Modules/Focus/FocusRepository.h"

namespace focus {

class CFocusAlert;

class FocusTracker : public CWnd {
public:
    explicit FocusTracker(FocusRepository& repo);
    ~FocusTracker() override;

    bool Start();                 // tạo cửa sổ ẩn + bộ hẹn giờ
    void Stop();                  // ghi nốt số liệu rồi dừng
    void Flush();                 // ghi số liệu đang giữ trong bộ nhớ vào CSDL
    void ReloadConfig();          // đọc lại cài đặt + quy tắc nhận diện
    void ShowTestAlert();         // nút "Xem thử hộp nhắc"

    // Số giây mạng xã hội hôm nay (kể cả phần chưa ghi vào CSDL).
    int  SocialSecondsToday();

protected:
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg LRESULT OnAlertClosed(WPARAM, LPARAM);
    afx_msg LRESULT OnAlertStudy(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    struct Sample {
        Kind         kind;
        std::wstring name;
        bool         social;
    };
    struct Pending {
        int  seconds = 0;
        bool social = false;
    };

    bool        Idle() const;
    bool        Sampling(std::vector<Sample>& out);
    std::wstring AppDisplayName(const std::wstring& exePath);
    void        CheckLimit();
    void        ShowAlert(int socialSeconds, int limitSeconds, bool test);
    void        Record(const Sample& s, int seconds);

    FocusRepository&                     repo_;
    Settings                             cfg_;
    std::vector<Rule>                    rules_;
    std::map<std::pair<int, std::wstring>, Pending> pending_;   // (kind, name) -> số giây chưa ghi
    std::wstring                         pendingDay_;
    ULONGLONG                            lastTick_ = 0;
    ULONGLONG                            lastFlush_ = 0;
    std::map<std::wstring, std::wstring> nameCache_;
    int                                  socialDb_ = 0;       // số giây mạng xã hội đã có trong CSDL hôm nay
    int                                  socialPending_ = 0;  // phần chưa ghi
    std::wstring                         socialDay_;
    int                                  nextWarnAt_ = 0;     // mốc giây mạng xã hội để nhắc tiếp
    bool                                 headsUpSent_ = false;
    std::unique_ptr<CFocusAlert>         alert_;
    bool                                 running_ = false;
};

} // namespace focus
