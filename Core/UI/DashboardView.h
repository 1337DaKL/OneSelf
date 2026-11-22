#pragma once
// Trang "Tổng quan" (view của lõi): bố trí và vẽ các IDashboardWidget do module cung cấp.
// Module chỉ trả dữ liệu (StatCard / ShortList / MiniChart); lõi vẽ thống nhất theo lưới ô.

#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/Dashboard.h"

namespace one { class CoreHost; }

class CDashboardView : public CWnd, public one::IModuleView {
public:
    explicit CDashboardView(one::CoreHost& core);
    ~CDashboardView() override;

    BOOL CreateView(CWnd* parent);

    // IModuleView
    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Tổng quan"; }
    void         Reload() override;

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg LRESULT OnRebuild(WPARAM, LPARAM);
    DECLARE_MESSAGE_MAP()

private:
    struct Item {
        std::wstring                           moduleId, moduleName;
        std::unique_ptr<one::IDashboardWidget> widget;
        one::WidgetContent                     content;
        bool                                   dirty = true;
        std::wstring                           error;
        CRect                                  rect;                        // toạ độ nội dung (chưa trừ cuộn)
        std::vector<std::pair<CRect, std::wstring>> hits;                   // dòng bấm được
    };

    void CreateFonts();
    void Rebuild();
    void RefreshDirty();
    int  Render(CDC& dc, int width, bool paint);   // trả chiều cao nội dung
    void DrawCard(CDC& dc, Item& item, const CRect& r);
    void UpdateScroll();
    const std::pair<CRect, std::wstring>* HitAt(CPoint pt, Item** owner);

    one::CoreHost&                  m_core;
    CFont                           m_titleFont, m_headFont, m_textFont, m_bigFont, m_smallFont, m_quoteFont;
    std::vector<Item>               m_items;
    std::vector<one::Subscription>  m_subs;
    one::Subscription               m_coreSub;
    int                             m_scroll = 0, m_contentH = 0;
};
