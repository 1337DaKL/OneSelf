#include "pch.h"
#include "Core/UI/DashboardView.h"
#include "Core/UI/ChartRenderer.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Date.h"
#include "Core/Sdk/Errors.h"
#include "Core/Services/UserProfile.h"
#include "Core/Services/DailyQuote.h"

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kCardBg = RGB(248, 249, 250);
const COLORREF kBorder = RGB(218, 220, 224);
const COLORREF kRed = RGB(197, 34, 31);
constexpr UINT WM_DASH_REBUILD = WM_APP + 140;
constexpr int kMargin = 28, kGap = 14, kMinCellW = 290, kCellH = 168;

std::wstring VietnameseDate(const one::Date& d)
{
    static const wchar_t* const days[] = { L"Chủ nhật", L"Thứ Hai", L"Thứ Ba", L"Thứ Tư",
                                           L"Thứ Năm", L"Thứ Sáu", L"Thứ Bảy" };
    return std::wstring(days[d.DayOfWeek()]) + L", " + d.ToDisplay();
}

std::wstring Greeting()
{
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    if (st.wHour < 11) return L"Chào buổi sáng";
    if (st.wHour < 14) return L"Chào buổi trưa";
    if (st.wHour < 18) return L"Chào buổi chiều";
    return L"Chào buổi tối";
}
} // namespace

namespace {
// Thẻ "Sức khỏe": BMI + đánh giá + khoảng cân nặng hợp lý + thay đổi so với lần cân trước.
class ProfileWidget final : public one::IDashboardWidget {
public:
    explicit ProfileWidget(one::CoreHost& core) : core_(core) {}
    std::wstring Id() const override { return L"profile"; }
    std::wstring Title() const override { return L"Chỉ số cơ thể (BMI)"; }
    std::vector<std::string> RefreshTopics() const override { return { "core.profile.changed" }; }
    one::WidgetContent Build() override
    {
        using P = one::UserProfile;
        const P p = P::Load(core_.CoreSettings());
        one::StatCard c;
        const auto b = p.Bmi();
        if (!b) {
            c.value = L"—";
            c.caption = L"Chưa có chiều cao / cân nặng";
            c.delta = L"Công cụ > Cài đặt > Hồ sơ cá nhân để nhập.";
            c.accent = RGB(95, 99, 104);
            return c;
        }
        c.value = P::NumVi(b->bmi) + L" · " + b->label;
        c.accent = b->color;
        c.caption = P::NumVi(p.weightKg) + L" kg, " + P::NumVi(p.heightCm, 0) + L" cm · hợp lý: " + P::NumVi(b->minKg) +
                    L"–" + P::NumVi(b->maxKg) + L" kg";
        // Thanh: vị trí BMI trên thang 15–35
        c.progress = (std::max)(0.0, (std::min)(1.0, (b->bmi - 15.0) / 20.0));
        std::wstring d = b->advice;
        if (p.weights.size() >= 2) {
            const auto& prev = p.weights[p.weights.size() - 2];
            const double diff = p.weights.back().kg - prev.kg;
            d += L" So với " + prev.date.ToDisplay() + L": " + (diff > 0 ? L"+" : L"") + P::NumVi(diff) + L" kg.";
        }
        c.delta = d;
        return c;
    }

private:
    one::CoreHost& core_;
};
} // namespace

BEGIN_MESSAGE_MAP(CDashboardView, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONUP()
    ON_WM_SETCURSOR()
    ON_MESSAGE(WM_DASH_REBUILD, &CDashboardView::OnRebuild)
END_MESSAGE_MAP()

CDashboardView::CDashboardView(one::CoreHost& core) : m_core(core)
{
}

CDashboardView::~CDashboardView()
{
    m_subs.clear();
    m_coreSub.Reset();
    m_items.clear();
    if (GetSafeHwnd())
        DestroyWindow();
}

BOOL CDashboardView::CreateView(CWnd* parent)
{
    CreateFonts();
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL, CRect(0, 0, 0, 0), parent,
                AFX_IDW_PANE_FIRST))
        return FALSE;
    // Bật/tắt module -> dựng lại danh sách widget; sang ngày mới -> tải lại toàn bộ.
    m_coreSub = m_core.Bus().Subscribe("core.*", [this](const one::Event& e) {
        if (!GetSafeHwnd())
            return;
        if (e.topic == "core.module.enabled" || e.topic == "core.module.disabled" || false)
            PostMessage(WM_DASH_REBUILD);
        else if (e.topic == "core.day.changed" || e.topic == "core.data.imported" || e.topic == "core.profile.changed")
            Reload();
    });
    Rebuild();
    return TRUE;
}

void CDashboardView::CreateFonts()
{
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_textFont.CreateFontIndirectW(&lf);

    LOGFONTW smallLf = lf;
    smallLf.lfHeight = lf.lfHeight * 9 / 10;
    m_smallFont.CreateFontIndirectW(&smallLf);

    LOGFONTW head = lf;
    head.lfWeight = FW_SEMIBOLD;
    m_headFont.CreateFontIndirectW(&head);

    LOGFONTW big = lf;
    big.lfWeight = FW_SEMIBOLD;
    big.lfHeight = lf.lfHeight * 5 / 2;
    m_bigFont.CreateFontIndirectW(&big);

    LOGFONTW quote = lf;
    quote.lfItalic = TRUE;
    quote.lfHeight = lf.lfHeight * 115 / 100;
    m_quoteFont.CreateFontIndirectW(&quote);

    LOGFONTW title = lf;
    title.lfWeight = FW_SEMIBOLD;
    title.lfHeight = lf.lfHeight * 2;
    m_titleFont.CreateFontIndirectW(&title);
}

LRESULT CDashboardView::OnRebuild(WPARAM, LPARAM)
{
    Rebuild();
    return 0;
}

void CDashboardView::Rebuild()
{
    m_subs.clear();
    m_items.clear();
    {
        Item it;
        it.moduleId = one::kCoreModuleId;
        it.moduleName = L"Hồ sơ";
        it.widget = std::make_unique<ProfileWidget>(m_core);
        m_items.push_back(std::move(it));
    }
    for (one::ModuleEntry* e : m_core.Modules().Active()) {
        std::vector<std::unique_ptr<one::IDashboardWidget>> widgets;
        try {
            widgets = e->module->GetDashboardWidgets();
        } catch (const std::exception& ex) {
            m_core.Log().Error(L"Module '" + e->id + L"' lỗi khi tạo widget: " + one::WhatW(ex));
            continue;
        }
        for (auto& w : widgets) {
            if (!w)
                continue;
            Item it;
            it.moduleId = e->id;
            it.moduleName = e->displayName;
            it.widget = std::move(w);
            m_items.push_back(std::move(it));
        }
    }
    // Đăng ký topic sau khi vector đã ổn định (lambda giữ chỉ số, không giữ con trỏ).
    for (size_t i = 0; i < m_items.size(); ++i) {
        std::vector<std::string> topics;
        try {
            topics = m_items[i].widget->RefreshTopics();
        } catch (...) {
        }
        for (const auto& t : topics) {
            m_subs.push_back(m_core.Bus().Subscribe(t, [this, i](const one::Event&) {
                if (i < m_items.size()) {
                    m_items[i].dirty = true;
                    if (GetSafeHwnd())
                        Invalidate(FALSE);
                }
            }));
        }
    }
    if (GetSafeHwnd()) {
        UpdateScroll();
        Invalidate(FALSE);
    }
}

void CDashboardView::Reload()
{
    for (auto& it : m_items)
        it.dirty = true;
    if (GetSafeHwnd())
        Invalidate(FALSE);
}

void CDashboardView::RefreshDirty()
{
    for (auto& it : m_items) {
        if (!it.dirty)
            continue;
        it.dirty = false;
        it.error.clear();
        try {
            it.content = it.widget->Build();
        } catch (const std::exception& ex) {
            it.error = one::WhatW(ex);
            m_core.Log().Error(L"Widget '" + it.moduleId + L"/" + it.widget->Id() + L"' lỗi: " + it.error);
        } catch (...) {
            it.error = L"Lỗi không xác định";
        }
    }
}

BOOL CDashboardView::OnEraseBkgnd(CDC*)
{
    return TRUE;
}

void CDashboardView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate(FALSE);
}

void CDashboardView::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    {
        CClientDC dc(this);
        RefreshDirty();
        m_contentH = Render(dc, rc.Width(), false);
    }
    m_scroll = (std::max)(0, (std::min)(m_scroll, m_contentH - static_cast<int>(rc.Height())));
    SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, m_contentH, static_cast<UINT>(rc.Height()), m_scroll, 0 };
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CDashboardView::OnVScroll(UINT nSBCode, UINT, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    SCROLLINFO si{ sizeof(si), SIF_TRACKPOS };
    GetScrollInfo(SB_VERT, &si);
    int pos = m_scroll;
    switch (nSBCode) {
    case SB_LINEUP: pos -= 40; break;
    case SB_LINEDOWN: pos += 40; break;
    case SB_PAGEUP: pos -= rc.Height(); break;
    case SB_PAGEDOWN: pos += rc.Height(); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = si.nTrackPos; break;
    default: return;
    }
    m_scroll = (std::max)(0, (std::min)(pos, m_contentH - static_cast<int>(rc.Height())));
    SetScrollPos(SB_VERT, m_scroll);
    Invalidate(FALSE);
}

BOOL CDashboardView::OnMouseWheel(UINT, short zDelta, CPoint)
{
    for (int i = 0; i < 3; ++i)
        OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    return TRUE;
}

void CDashboardView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);

    const bool wasDirty = std::any_of(m_items.begin(), m_items.end(), [](const Item& i) { return i.dirty; });
    RefreshDirty();
    dc.SetViewportOrg(0, -m_scroll);
    const int h = Render(dc, rc.Width(), true);
    dc.SetViewportOrg(0, 0);
    if (wasDirty && h != m_contentH)
        PostMessage(WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.Width(), rc.Height()));   // cập nhật thanh cuộn
}

int CDashboardView::Render(CDC& dc, int width, bool paint)
{
    const int contentW = (std::max)(kMinCellW, width - 2 * kMargin);
    int y = 22;
    auto lineHeight = [&](CFont& f) {
        CFont* old = dc.SelectObject(&f);
        TEXTMETRICW tm{};
        dc.GetTextMetrics(&tm);
        dc.SelectObject(old);
        return static_cast<int>(tm.tmHeight);
    };
    const int lineH = lineHeight(m_textFont);

    // ---- tiêu đề
    if (paint) {
        CFont* old = dc.SelectObject(&m_titleFont);
        dc.SetTextColor(kText);
        const one::UserProfile prof = one::UserProfile::Load(m_core.CoreSettings());
        const std::wstring t = Greeting() + (prof.DisplayName().empty() ? L"" : L", " + prof.DisplayName());
        dc.TextOutW(kMargin, y, t.c_str(), static_cast<int>(t.size()));
        dc.SelectObject(&m_textFont);
        dc.SetTextColor(kMuted);
        std::wstring d = L"Hôm nay: " + VietnameseDate(one::Date::Today());
        if (auto age = prof.Age())
            d += L"  ·  " + (prof.name.empty() ? std::wstring() : prof.name + L", ") + std::to_wstring(*age) + L" tuổi";
        dc.TextOutW(kMargin, y + lineHeight(m_titleFont) + 2, d.c_str(), static_cast<int>(d.size()));
        dc.SelectObject(old);
    }
    y += lineHeight(m_titleFont) + 2 + lineH + 16;

    // ---- câu nói động lực của ngày (mỗi ngày trong năm một câu khác nhau)
    {
        const one::Quote& q = one::DailyQuote(one::Date::Today());
        const std::wstring text = std::wstring(L"“") + q.text + L"”";
        const std::wstring author = q.author && q.author[0] ? std::wstring(L"— ") + q.author : std::wstring();
        constexpr int kPadQ = 16, kBar = 5;
        const int innerW = (std::max)(120, contentW - 2 * kPadQ - kBar);
        CFont* oldQ = dc.SelectObject(&m_quoteFont);
        CRect calc(0, 0, innerW, 0);
        dc.DrawTextW(text.c_str(), static_cast<int>(text.size()), &calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        const int labelH = lineHeight(m_smallFont);
        const int authorH = author.empty() ? 0 : lineH + 4;
        const int h = kPadQ - 4 + labelH + 4 + calc.Height() + authorH + kPadQ;
        if (paint) {
            const CRect box(kMargin, y, kMargin + contentW, y + h);
            CBrush bg(RGB(255, 247, 237));
            CPen border(PS_SOLID, 1, RGB(247, 218, 184));
            CBrush* ob = dc.SelectObject(&bg);
            CPen* op = dc.SelectObject(&border);
            dc.RoundRect(box, CPoint(10, 10));
            dc.SelectObject(ob);
            dc.SelectObject(op);
            dc.FillSolidRect(box.left + 1, box.top + 10, kBar - 1, box.Height() - 20, RGB(227, 116, 0));

            int ty = box.top + kPadQ - 4;
            const int tx = box.left + kBar + kPadQ;
            dc.SelectObject(&m_smallFont);
            dc.SetTextColor(RGB(176, 82, 0));
            const std::wstring label = L"Câu nói hôm nay";
            dc.TextOutW(tx, ty, label.c_str(), static_cast<int>(label.size()));
            ty += labelH + 4;
            dc.SelectObject(&m_quoteFont);
            dc.SetTextColor(kText);
            CRect tr(tx, ty, tx + innerW, ty + calc.Height());
            dc.DrawTextW(text.c_str(), static_cast<int>(text.size()), &tr, DT_WORDBREAK | DT_NOPREFIX);
            if (!author.empty()) {
                dc.SelectObject(&m_textFont);
                dc.SetTextColor(kMuted);
                CRect ar(tx, ty + calc.Height() + 2, tx + innerW, ty + calc.Height() + 2 + lineH);
                dc.DrawTextW(author.c_str(), static_cast<int>(author.size()), &ar, DT_SINGLELINE | DT_RIGHT | DT_NOPREFIX);
            }
        }
        dc.SelectObject(oldQ);
        y += h + 16;
    }

    if (m_items.empty()) {
        if (paint) {
            CFont* old = dc.SelectObject(&m_textFont);
            dc.SetTextColor(kMuted);
            CRect r(kMargin, y, kMargin + contentW, y + 200);
            dc.DrawTextW(L"Chưa có widget nào. Bật các module (Công cụ > Cài đặt > Module) để xem số liệu "
                         L"nhanh ở đây.", -1, &r, DT_WORDBREAK | DT_NOPREFIX);
            dc.SelectObject(old);
        }
        return y + 3 * lineH;
    }

    // ---- lưới: n cột, widget Small 1x1, Wide 2x1, Large 2x2
    const int cols = (std::max)(1, (contentW + kGap) / (kMinCellW + kGap));
    const int cellW = (contentW - (cols - 1) * kGap) / cols;
    std::vector<std::vector<bool>> used;
    auto fits = [&](int r, int c, int w, int h) {
        if (c + w > cols)
            return false;
        for (int rr = r; rr < r + h; ++rr)
            for (int cc = c; cc < c + w; ++cc)
                if (rr < static_cast<int>(used.size()) && used[static_cast<size_t>(rr)][static_cast<size_t>(cc)])
                    return false;
        return true;
    };
    int maxRow = 0;
    for (auto& it : m_items) {
        int w = 1, h = 1;
        switch (it.widget->Size()) {
        case one::WidgetSize::Wide: w = 2; break;
        case one::WidgetSize::Large: w = 2; h = 2; break;
        default: break;
        }
        w = (std::min)(w, cols);
        int row = 0, col = 0;
        for (;; ++row) {
            bool placed = false;
            for (col = 0; col < cols; ++col)
                if (fits(row, col, w, h)) {
                    placed = true;
                    break;
                }
            if (placed)
                break;
        }
        while (static_cast<int>(used.size()) < row + h)
            used.emplace_back(static_cast<size_t>(cols), false);
        for (int rr = row; rr < row + h; ++rr)
            for (int cc = col; cc < col + w; ++cc)
                used[static_cast<size_t>(rr)][static_cast<size_t>(cc)] = true;
        maxRow = (std::max)(maxRow, row + h);
        const int x = kMargin + col * (cellW + kGap);
        const int top = y + row * (kCellH + kGap);
        it.rect.SetRect(x, top, x + w * cellW + (w - 1) * kGap, top + h * kCellH + (h - 1) * kGap);
        if (paint)
            DrawCard(dc, it, it.rect);
    }
    y += maxRow * (kCellH + kGap);

    if (paint) {
        CFont* old = dc.SelectObject(&m_smallFont);
        dc.SetTextColor(kMuted);
        std::wstring info = L"CSDL: " + m_core.Paths().dbPath;
        if (m_core.Paths().portable)
            info += L"  (chế độ portable)";
        dc.TextOutW(kMargin, y + 4, info.c_str(), static_cast<int>(info.size()));
        dc.SelectObject(old);
    }
    return y + lineH + 24;
}

void CDashboardView::DrawCard(CDC& dc, Item& item, const CRect& r)
{
    item.hits.clear();
    CBrush bg(kCardBg);
    CPen border(PS_SOLID, 1, kBorder);
    CBrush* ob = dc.SelectObject(&bg);
    CPen* op = dc.SelectObject(&border);
    dc.RoundRect(r, CPoint(10, 10));
    dc.SelectObject(ob);
    dc.SelectObject(op);

    CRect inner = r;
    inner.DeflateRect(14, 10, 14, 10);
    CFont* old = dc.SelectObject(&m_headFont);
    dc.SetTextColor(kMuted);
    std::wstring title = item.widget->Title();
    CRect tr(inner.left, inner.top, inner.right, inner.top + 22);
    dc.DrawTextW(title.c_str(), static_cast<int>(title.size()), &tr, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    dc.SelectObject(&m_smallFont);
    CRect mr = tr;
    dc.DrawTextW(item.moduleName.c_str(), static_cast<int>(item.moduleName.size()), &mr,
                 DT_SINGLELINE | DT_RIGHT | DT_NOPREFIX);
    inner.top += 26;

    if (!item.error.empty()) {
        dc.SelectObject(&m_textFont);
        dc.SetTextColor(kRed);
        const std::wstring e = L"Không tải được: " + item.error;
        dc.DrawTextW(e.c_str(), static_cast<int>(e.size()), &inner, DT_WORDBREAK | DT_NOPREFIX);
        dc.SelectObject(old);
        return;
    }

    if (auto* card = std::get_if<one::StatCard>(&item.content)) {
        dc.SelectObject(&m_bigFont);
        dc.SetTextColor(card->accent);
        CRect vr(inner.left, inner.top, inner.right, inner.top + 52);
        dc.DrawTextW(card->value.c_str(), static_cast<int>(card->value.size()), &vr,
                     DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_VCENTER);
        int y = vr.bottom + 2;
        dc.SelectObject(&m_textFont);
        dc.SetTextColor(kText);
        CRect cr(inner.left, y, inner.right, y + 20);
        dc.DrawTextW(card->caption.c_str(), static_cast<int>(card->caption.size()), &cr,
                     DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        y += 22;
        if (card->progress >= 0) {
            const int barW = inner.Width();
            dc.FillSolidRect(inner.left, y + 4, barW, 6, RGB(232, 234, 237));
            dc.FillSolidRect(inner.left, y + 4, static_cast<int>(barW * (std::min)(1.0, card->progress)), 6, card->accent);
            y += 16;
        }
        if (!card->delta.empty()) {
            dc.SelectObject(&m_smallFont);
            dc.SetTextColor(kMuted);
            CRect dr(inner.left, y, inner.right, inner.bottom);
            dc.DrawTextW(card->delta.c_str(), static_cast<int>(card->delta.size()), &dr, DT_WORDBREAK | DT_NOPREFIX);
        }
    } else if (auto* list = std::get_if<one::ShortList>(&item.content)) {
        dc.SelectObject(&m_textFont);
        if (list->rows.empty()) {
            dc.SetTextColor(kMuted);
            dc.DrawTextW(list->emptyText.c_str(), static_cast<int>(list->emptyText.size()), &inner,
                         DT_WORDBREAK | DT_NOPREFIX);
        }
        const int rowH = 22;
        int y = inner.top;
        size_t shown = 0;
        for (const auto& row : list->rows) {
            if (y + rowH > inner.bottom) {
                const std::wstring more = L"… và " + std::to_wstring(list->rows.size() - shown) + L" mục nữa";
                dc.SelectObject(&m_smallFont);
                dc.SetTextColor(kMuted);
                dc.TextOutW(inner.left + 14, y - 2, more.c_str(), static_cast<int>(more.size()));
                break;
            }
            CBrush dot(row.warn ? kRed : row.marker);
            CBrush* odb = dc.SelectObject(&dot);
            CPen* odp = static_cast<CPen*>(dc.SelectStockObject(NULL_PEN));
            dc.Ellipse(inner.left, y + rowH / 2 - 4, inner.left + 9, y + rowH / 2 + 5);
            dc.SelectObject(odb);
            dc.SelectObject(odp);

            dc.SelectObject(&m_smallFont);
            CSize ds = dc.GetTextExtent(row.detail.c_str(), static_cast<int>(row.detail.size()));
            dc.SetTextColor(row.warn ? kRed : kMuted);
            CRect dr(inner.right - ds.cx, y, inner.right, y + rowH);
            dc.DrawTextW(row.detail.c_str(), static_cast<int>(row.detail.size()), &dr,
                         DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
            dc.SelectObject(&m_textFont);
            dc.SetTextColor(row.warn ? kRed : kText);
            CRect txt(inner.left + 16, y, dr.left - 8, y + rowH);
            dc.DrawTextW(row.text.c_str(), static_cast<int>(row.text.size()), &txt,
                         DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            if (!row.key.empty())
                item.hits.push_back({ CRect(inner.left, y, inner.right, y + rowH), row.key });
            y += rowH;
            ++shown;
        }
    } else if (auto* chart = std::get_if<one::MiniChart>(&item.content)) {
        // GDI+ không theo viewport origin của DC -> tự cộng độ lệch cuộn.
        const HDC hdc = dc.GetSafeHdc();
        POINT org{};
        ::GetViewportOrgEx(hdc, &org);
        ::SetViewportOrgEx(hdc, 0, 0, nullptr);
        {
            Gdiplus::Graphics g(hdc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            one::ChartRenderer renderer;
            renderer.Draw(g, Gdiplus::RectF(static_cast<float>(inner.left + org.x), static_cast<float>(inner.top + org.y),
                                            static_cast<float>(inner.Width()), static_cast<float>(inner.Height())),
                          chart->model, true);
        }
        ::SetViewportOrgEx(hdc, org.x, org.y, nullptr);
    }
    dc.SelectObject(old);
}

const std::pair<CRect, std::wstring>* CDashboardView::HitAt(CPoint pt, Item** owner)
{
    pt.y += m_scroll;
    for (auto& it : m_items)
        for (const auto& h : it.hits)
            if (h.first.PtInRect(pt)) {
                *owner = &it;
                return &h;
            }
    return nullptr;
}

void CDashboardView::OnLButtonUp(UINT nFlags, CPoint point)
{
    Item* owner = nullptr;
    if (const auto* h = HitAt(point, &owner)) {
        const std::wstring key = h->second;
        m_core.Ui().RunGuarded(L"mở mục", [&] { owner->widget->OnClick(key); });
    }
    CWnd::OnLButtonUp(nFlags, point);
}

BOOL CDashboardView::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (nHitTest == HTCLIENT) {
        CPoint pt;
        ::GetCursorPos(&pt);
        ScreenToClient(&pt);
        Item* owner = nullptr;
        if (HitAt(pt, &owner)) {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(pWnd, nHitTest, message);
}
