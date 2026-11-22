#pragma once
// Đồng hồ đếm ngược học tập: cửa sổ nhỏ luôn nổi ở góc trên phải màn hình, hết giờ tự ghi thời gian đã học (tính bằng giây) vào nhật ký.
// Khi bắt đầu: nhắc tắt thông báo các thiết bị khác và tự tắt thông báo (toast) của Windows trên máy này;
// khi kết thúc / dừng / thoát ứng dụng: bật lại đúng như trạng thái trước đó.

#include <memory>
#include <string>
#include "Modules/Study/Service/StudyService.h"

namespace study {

class CTimerOverlay;

class StudyTimer {
public:
    explicit StudyTimer(StudyService& svc);
    ~StudyTimer();

    bool Active() const { return overlay_ != nullptr; }

    // Hiện lời nhắc rồi bắt đầu đếm ngược (seconds: 1 giây..8 giờ). false nếu người dùng hủy hoặc đã có đồng hồ đang chạy.
    bool Start(int64_t subjectId, int seconds, const std::wstring& note);

    // Gỡ đồng hồ + bật lại thông báo mà không ghi buổi học (dùng khi tắt module / thoát ứng dụng).
    void Shutdown();

    // Gọi khi khởi động: nếu lần trước ứng dụng thoát đột ngột khi đang học thì bật lại thông báo Windows.
    void RecoverNotifications();

private:
    friend class CTimerOverlay;
    void OnOverlayDone(bool completed);   // do cửa sổ đồng hồ gọi (hết giờ hoặc người dùng bấm Dừng)

    void DisableNotifications();
    void RestoreNotifications();

    StudyService&                 svc_;
    std::unique_ptr<CTimerOverlay> overlay_;
    std::unique_ptr<CTimerOverlay> dead_;   // cửa sổ đã đóng, giữ object tới lần sau (không xóa trong chính hàm xử lý của nó)
    int64_t                       subjectId_ = 0;
    int                           totalSeconds_ = 0;
    std::wstring                  note_;
    Date                          startDate_;
    int                           startMinute_ = 0;   // giờ bắt đầu (phút từ 0h)
    ULONGLONG                     startTick_ = 0;
};

} // namespace study
