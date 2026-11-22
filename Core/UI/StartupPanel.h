#pragma once
// Bảng nhỏ ở góc trên phải màn hình, hiện khi OneSelf tự khởi động cùng Windows (tham số /tray):
// chào + ngày hôm nay + câu nói động lực; chỉ khi bấm "Mở toàn màn hình" mới mở cửa sổ chính để dùng như bình thường.

#include <functional>
#include <string>

namespace one {

class CStartupPanel : public CWnd {
public:
    std::function<void()> onOpen;   // bấm "Mở toàn màn hình"
    std::function<void()> onHide;   // bấm "Ẩn xuống khay" hoặc dấu ×

    BOOL CreatePanel();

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
    enum Hit { HitNone, HitOpen, HitHide, HitClose };
    Hit HitTestAt(CPoint pt) const;

    CRect  m_openRc, m_hideRc, m_closeRc;
    Hit    m_hover = HitNone;
    bool   m_tracking = false;
    CFont  m_small, m_normal, m_title, m_btn;
    std::wstring m_greeting, m_date, m_quote, m_author;
};

} // namespace one
