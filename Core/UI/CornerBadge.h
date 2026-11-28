#pragma once
// Biểu tượng nhỏ nằm ở góc màn hình khi ứng dụng khởi động cùng Windows (/tray):
// bấm vào thì mở ứng dụng; bấm phải để mở / ẩn biểu tượng. Không cướp tiêu điểm.

#include <functional>

class CCornerBadge : public CWnd {
public:
    void SetOpenHandler(std::function<void()> fn) { m_open = std::move(fn); }
    void ShowAtCorner();   // tạo (nếu cần) và hiện ở góc phải dưới của vùng làm việc
    void HideBadge();

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnLButtonUp(UINT, CPoint);
    afx_msg void OnRButtonUp(UINT, CPoint);
    afx_msg void OnMouseMove(UINT, CPoint);
    afx_msg void OnMouseLeave();
    afx_msg int  OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
    DECLARE_MESSAGE_MAP()

private:
    std::function<void()> m_open;
    HICON m_icon = nullptr;
    bool  m_hot = false;
    bool  m_tracking = false;
};
