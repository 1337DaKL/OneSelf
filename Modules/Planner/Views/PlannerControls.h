#pragma once
// Control dùng trong view Kế hoạch: cây có kéo thả và panel chi tiết vẽ tay.

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "Modules/Planner/Model/PlannerTypes.h"

namespace planner {

class CPlanTreeCtrl : public CTreeCtrl {
public:
    enum class DropPos { Before, Inside, After };

    // targetId = 0 nghĩa là thả vào vùng trống (cuối danh sách gốc).
    std::function<void(int64_t dragId, int64_t targetId, DropPos pos)> onDrop;
    std::function<bool(int64_t targetId)>                              canHaveChildren;
    std::function<COLORREF(int64_t id)>                                textColor;
    // Vẽ phần bên phải của dòng (trạng thái, hạn, tiến độ...). row = toàn bộ dòng; selected = đang chọn có tiêu điểm.
    std::function<void(CDC& dc, const CRect& row, int64_t id, bool selected)> rowPaint;
    bool readOnly = false;

protected:
    afx_msg void OnBeginDrag(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnCaptureChanged(CWnd* pWnd);
    afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    DECLARE_MESSAGE_MAP()

private:
    void UpdateDropFeedback(CPoint pt);
    void EndDrag(bool drop);
    bool IsDescendantOrSelf(HTREEITEM item, HTREEITEM ancestor) const;

    bool        m_dragging = false;
    HTREEITEM   m_dragItem = nullptr;
    HTREEITEM   m_target = nullptr;
    DropPos     m_pos = DropPos::Inside;
    bool        m_valid = false;
    CImageList* m_dragImage = nullptr;
    int         m_scrollDir = 0;
};

// Panel chi tiết mục đang chọn (chỉ đọc; nhấp đúp để sửa).
class CItemDetailPanel : public CWnd {
public:
    struct Row {
        std::wstring label, value;
        COLORREF     color = CLR_NONE;   // màu chữ của giá trị (CLR_NONE = mặc định)
        bool         chip = false;       // vẽ ô màu trước giá trị
        double       progress = -1;      // >= 0: vẽ thanh tiến độ
        bool         multiline = false;
    };

    BOOL Create(CWnd* parent, UINT id);
    void SetContent(std::wstring title, std::wstring subtitle, std::vector<Row> rows, std::wstring emptyText = {});

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    DECLARE_MESSAGE_MAP()

private:
    int  Render(CDC& dc, int width, bool measureOnly);
    void UpdateScroll();

    std::wstring     m_title, m_subtitle, m_empty;
    std::vector<Row> m_rows;
    CFont            m_titleFont, m_textFont, m_labelFont;
    int              m_scrollPos = 0;
    int              m_contentHeight = 0;
};

// Timeline (Gantt đơn giản) theo tháng hoặc quý: thanh = bắt đầu→hạn, hình thoi = mốc, vạch đỏ = hôm nay.
class CTimelineCtrl : public CWnd {
public:
    struct Row {
        int64_t             id = 0;
        int                 depth = 0;
        std::wstring        title;
        std::optional<Date> start, due;
        bool                point = false;    // mốc
        COLORREF            color = RGB(26, 115, 232);
        COLORREF            textColor = CLR_NONE;
        double              progress = 0;     // 0..100
    };
    enum class Scale { Month, Quarter };

    std::function<void(int64_t)> onSelect;
    std::function<void(int64_t)> onActivate;

    BOOL Create(CWnd* parent, UINT id);
    void SetRows(std::vector<Row> rows, std::optional<Date> rangeStart, std::optional<Date> rangeEnd);
    void SetScale(Scale s);
    void Select(int64_t id);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar*);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
    DECLARE_MESSAGE_MAP()

private:
    int  MonthWidth() const { return m_scale == Scale::Month ? 64 : 24; }
    int  Months() const;
    int  XOf(const Date& d) const;   // toạ độ trong vùng lưới (chưa trừ cuộn)
    void UpdateScroll();
    int  RowAt(CPoint pt) const;

    std::vector<Row> m_rows;
    Date             m_first{ 2026, 1, 1 }, m_last{ 2026, 12, 31 };
    Scale            m_scale = Scale::Month;
    int              m_scrollX = 0, m_scrollY = 0;
    int64_t          m_selected = 0;
    static constexpr int kLabelW = 300, kHeaderH = 44, kRowH = 24;
};

// Font dùng chung cho các view của module.
CFont& UiFont();
CFont& UiBoldFont();
CFont& UiTitleFont();

} // namespace planner
