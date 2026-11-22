#pragma once
// Hộp nhắc nằm giữa màn hình khi dùng mạng xã hội quá hạn mức. Luôn nổi lên trên nhưng không cướp tiêu điểm bàn phím.

#include <functional>
#include <string>

namespace focus {

class CFocusAlert : public CWnd {
public:
    std::function<void()> onDismiss;   // "Đã hiểu"
    std::function<void()> onStudy;     // "Mở trang Học tập"

    BOOL CreateAlert(const std::wstring& heading, const std::wstring& body, const std::wstring& detail);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg int  OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    DECLARE_MESSAGE_MAP()

private:
    enum Hit { HitNone, HitDismiss, HitStudy };
    Hit HitTestAt(CPoint pt) const;

    CRect        m_dismissRc, m_studyRc;
    Hit          m_hover = HitNone;
    bool         m_tracking = false;
    CFont        m_head, m_body, m_small, m_btn;
    std::wstring m_headText, m_bodyText, m_detailText;
};

} // namespace focus
