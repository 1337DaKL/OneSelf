#pragma once
// Biểu tượng nhỏ nằm ở góc màn hình khi ứng dụng khởi động cùng Windows (/tray):
// bấm vào thì mở ứng dụng; kéo để đặt ở vị trí bất kỳ (nhớ vị trí); hơi mờ, rõ lên khi rê chuột; bấm phải để mở / ẩn. Không cướp tiêu điểm.

#include <functional>
#include <string>

class CCornerBadge : public CWnd {
public:
    void SetOpenHandler(std::function<void()> fn) { m_open = std::move(fn); }
    void SetExitHandler(std::function<void()> fn) { m_exit = std::move(fn); }
    void SetChangePinHandler(std::function<void()> fn) { m_changePin = std::move(fn); }
    void ShowAtCorner();   // tạo (nếu cần) và hiện ở góc phải dưới của vùng làm việc
    void HideBadge();
    // Nhớ trạng thái "đang ẩn xuống biểu tượng" giữa các lần chạy: lần sau mở app (sau khi qua PIN) thì tự hiện biểu tượng ở đúng vị trí cũ.
    static bool WasHidden();
    static void SetHiddenState(bool hidden);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnLButtonDown(UINT, CPoint);
    afx_msg void OnLButtonUp(UINT, CPoint);
    afx_msg void OnRButtonUp(UINT, CPoint);
    afx_msg void OnMouseMove(UINT, CPoint);
    afx_msg void OnMouseLeave();
    afx_msg int  OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
    DECLARE_MESSAGE_MAP()

private:
    std::function<void()> m_open;
    std::function<void()> m_exit;
    std::function<void()> m_changePin;
    HICON m_icon = nullptr;
    bool  m_hot = false;
    bool  m_tracking = false;
    bool  m_down = false, m_dragging = false;
    CPoint m_downScreen, m_downOrigin;
    void ApplyAlpha();
    void SavePos();
    static std::wstring PosFile();
};
