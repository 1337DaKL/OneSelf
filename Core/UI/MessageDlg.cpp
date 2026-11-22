#include "pch.h"
#include "Core/UI/MessageDlg.h"
#include <vector>

namespace one {

namespace {

struct Btn {
    UINT         id;
    const wchar_t* label;
};

struct Palette {
    COLORREF band;      // dải màu trên cùng
    COLORREF accent;    // màu tiêu đề
    LPCWSTR  icon;      // IDI_*
};

Palette PaletteFor(UINT type)
{
    switch (type & MB_ICONMASK) {
    case MB_ICONERROR:       return { RGB(217, 48, 37), RGB(165, 14, 14), IDI_ERROR };
    case MB_ICONWARNING:     return { RGB(240, 150, 0), RGB(150, 70, 0), IDI_WARNING };
    case MB_ICONQUESTION:    return { RGB(26, 115, 232), RGB(20, 80, 170), IDI_QUESTION };
    default:                 return { RGB(26, 115, 232), RGB(20, 80, 170), IDI_INFORMATION };
    }
}

std::vector<Btn> ButtonsFor(UINT type)
{
    switch (type & MB_TYPEMASK) {
    case MB_OKCANCEL:         return { { IDOK, L"Đồng ý" }, { IDCANCEL, L"Hủy" } };
    case MB_YESNO:            return { { IDYES, L"Có" }, { IDNO, L"Không" } };
    case MB_YESNOCANCEL:      return { { IDYES, L"Có" }, { IDNO, L"Không" }, { IDCANCEL, L"Hủy" } };
    case MB_RETRYCANCEL:      return { { IDRETRY, L"Thử lại" }, { IDCANCEL, L"Hủy" } };
    case MB_ABORTRETRYIGNORE: return { { IDABORT, L"Dừng hẳn" }, { IDRETRY, L"Thử lại" }, { IDIGNORE, L"Bỏ qua" } };
    default:                  return { { IDOK, L"Đã hiểu" } };
    }
}

} // namespace

class CBigMessageDlg : public CDialog {
public:
    CBigMessageDlg(CWnd* owner, std::wstring text, UINT type) : CDialog(), m_type(type), m_owner(owner)
    {
        // Tách tiêu đề (dòng đầu) khỏi phần nội dung nếu thông điệp có nhiều dòng.
        size_t nl = text.find(L'\n');
        if (nl != std::wstring::npos) {
            m_heading = text.substr(0, nl);
            size_t b = nl;
            while (b < text.size() && (text[b] == L'\n' || text[b] == L'\r'))
                ++b;
            m_body = text.substr(b);
        } else {
            m_body = text;
        }
        while (!m_heading.empty() && (m_heading.back() == L'\r' || m_heading.back() == L' '))
            m_heading.pop_back();
        m_buttons = ButtonsFor(type);
        m_pal = PaletteFor(type);
        // Nút mặc định theo MB_DEFBUTTONn.
        const UINT def = type & MB_DEFMASK;
        m_default = def == MB_DEFBUTTON2 ? 1 : (def == MB_DEFBUTTON3 ? 2 : 0);
        if (m_default >= static_cast<int>(m_buttons.size()))
            m_default = 0;
        // Esc / nút X: Hủy nếu có, nếu không thì Không, nếu không thì nút duy nhất.
        m_escape = m_buttons.front().id;
        for (const auto& b : m_buttons) {
            if (b.id == IDCANCEL) {
                m_escape = IDCANCEL;
                break;
            }
            if (b.id == IDNO)
                m_escape = IDNO;
        }
    }

    INT_PTR Run()
    {
        // Mẫu hộp thoại rỗng dựng trong bộ nhớ (không cần .rc); control tạo trong OnInitDialog.
        std::vector<WORD> t;
        auto put = [&](WORD w) { t.push_back(w); };
        auto put32 = [&](DWORD d) { put(LOWORD(d)); put(HIWORD(d)); };
        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER;
        put32(style);
        put32(0);          // exstyle
        put(0);            // số control
        put(0); put(0); put(100); put(60);
        put(0);            // menu
        put(0);            // class
        for (const wchar_t* p = L"OneSelf"; ; ++p) {
            put(static_cast<WORD>(*p));
            if (!*p)
                break;
        }
        put(9);            // cỡ font
        for (const wchar_t* p = L"Segoe UI"; ; ++p) {
            put(static_cast<WORD>(*p));
            if (!*p)
                break;
        }
        // GMEM_FIXED: MFC đọc mẫu bằng LockResource, với bộ nhớ MOVEABLE nó trả về handle (không phải con trỏ) -> crash.
        HGLOBAL h = ::GlobalAlloc(GMEM_FIXED, t.size() * sizeof(WORD));
        if (!h)
            return -1;
        memcpy(h, t.data(), t.size() * sizeof(WORD));
        if (!InitModalIndirect(h, m_owner)) {
            ::GlobalFree(h);
            return -1;
        }
        const INT_PTR r = DoModal();
        ::GlobalFree(h);
        return r;
    }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        CClientDC dc(this);
        const int dpi = dc.GetDeviceCaps(LOGPIXELSX);
        auto S = [dpi](int v) { return ::MulDiv(v, dpi, 96); };

        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfHeight = lf.lfHeight * 16 / 10;       // nội dung ~ 14-15pt
        m_body_f.CreateFontIndirectW(&lf);
        lf.lfWeight = FW_SEMIBOLD;
        lf.lfHeight = ncm.lfMessageFont.lfHeight * 20 / 10;   // tiêu đề to hơn
        m_head_f.CreateFontIndirectW(&lf);
        lf.lfHeight = ncm.lfMessageFont.lfHeight * 16 / 10;
        m_btn_f.CreateFontIndirectW(&lf);

        const int margin = S(28), iconSz = S(56), gap = S(22);
        const int textW = S(520);
        const int bandH = S(8);
        m_textLeft = margin + iconSz + gap;
        const int width = m_textLeft + textW + margin;

        int y = bandH + S(26);
        m_headRc.SetRect(m_textLeft, y, m_textLeft + textW, y);
        if (!m_heading.empty()) {
            CFont* old = dc.SelectObject(&m_head_f);
            CRect r(0, 0, textW, 0);
            dc.DrawTextW(m_heading.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            dc.SelectObject(old);
            m_headRc.bottom = y + r.Height();
            y = m_headRc.bottom + S(12);
        }
        m_bodyRc.SetRect(m_textLeft, y, m_textLeft + textW, y);
        if (!m_body.empty()) {
            CFont* old = dc.SelectObject(&m_body_f);
            CRect r(0, 0, textW, 0);
            dc.DrawTextW(m_body.c_str(), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            dc.SelectObject(old);
            m_bodyRc.bottom = y + (std::min)(r.Height(), S(520));
            y = m_bodyRc.bottom;
        }
        m_iconRc.SetRect(margin, bandH + S(26), margin + iconSz, bandH + S(26) + iconSz);
        y = (std::max)(y, static_cast<int>(m_iconRc.bottom)) + S(28);

        // Dải nút
        m_footerTop = y;
        const int btnH = S(46), btnW = S(132), btnGap = S(12), pad = S(22);
        const int n = static_cast<int>(m_buttons.size());
        int bx = width - margin - (n * btnW + (n - 1) * btnGap);
        const int by = m_footerTop + pad;
        for (int i = 0; i < n; ++i) {
            auto b = std::make_unique<CButton>();
            b->Create(m_buttons[static_cast<size_t>(i)].label,
                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | (i == m_default ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
                      CRect(bx, by, bx + btnW, by + btnH), this, m_buttons[static_cast<size_t>(i)].id);
            b->SetFont(&m_btn_f);
            m_btnWnds.push_back(std::move(b));
            bx += btnW + btnGap;
        }
        const int height = by + btnH + pad;

        CRect wr(0, 0, width, height);
        ::AdjustWindowRectEx(&wr, GetStyle(), FALSE, GetExStyle());
        SetWindowPos(nullptr, 0, 0, wr.Width(), wr.Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        CenterWindow(m_owner ? m_owner : nullptr);
        SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        // Nút X chỉ dùng được khi có đường thoát hợp lệ (Hủy/Không/OK).
        m_btnWnds[static_cast<size_t>(m_default)]->SetFocus();
        ::MessageBeep(m_type & MB_ICONMASK);
        return FALSE;   // đã tự đặt tiêu điểm
    }

    void OnCancel() override { EndDialog(static_cast<int>(m_escape)); }

    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnPaint()
    {
        CPaintDC pdc(this);
        CRect rc;
        GetClientRect(&rc);
        CMemDC mem(pdc, this);
        CDC& dc = mem.GetDC();
        dc.FillSolidRect(rc, RGB(255, 255, 255));
        dc.FillSolidRect(0, 0, rc.Width(), ::MulDiv(8, dc.GetDeviceCaps(LOGPIXELSX), 96), m_pal.band);
        dc.FillSolidRect(0, m_footerTop, rc.Width(), rc.Height() - m_footerTop, RGB(243, 244, 246));
        dc.FillSolidRect(0, m_footerTop, rc.Width(), 1, RGB(218, 220, 224));
        dc.SetBkMode(TRANSPARENT);

        HICON icon = ::LoadIconW(nullptr, m_pal.icon);
        if (icon)
            ::DrawIconEx(dc.GetSafeHdc(), m_iconRc.left, m_iconRc.top, icon, m_iconRc.Width(), m_iconRc.Height(), 0,
                         nullptr, DI_NORMAL);
        if (!m_heading.empty()) {
            CFont* old = dc.SelectObject(&m_head_f);
            dc.SetTextColor(m_pal.accent);
            dc.DrawTextW(m_heading.c_str(), -1, &m_headRc, DT_WORDBREAK | DT_NOPREFIX);
            dc.SelectObject(old);
        }
        if (!m_body.empty()) {
            CFont* old = dc.SelectObject(&m_body_f);
            dc.SetTextColor(RGB(32, 33, 36));
            dc.DrawTextW(m_body.c_str(), -1, &m_bodyRc, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
            dc.SelectObject(old);
        }
    }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
    {
        return CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    }
    afx_msg void OnButton(UINT id)
    {
        auto has = [this](UINT x) {
            for (const auto& b : m_buttons)
                if (b.id == x)
                    return true;
            return false;
        };
        if (!has(id))   // Esc/Enter gửi IDCANCEL/IDOK dù hộp thoại không có nút đó
            id = id == IDCANCEL ? m_escape : m_buttons[static_cast<size_t>(m_default)].id;
        EndDialog(static_cast<int>(id));
    }
    DECLARE_MESSAGE_MAP()

private:
    UINT                       m_type;
    CWnd*                      m_owner;
    std::wstring               m_heading, m_body;
    std::vector<Btn>           m_buttons;
    Palette                    m_pal{};
    int                        m_default = 0;
    UINT                       m_escape = IDOK;
    CFont                      m_head_f, m_body_f, m_btn_f;
    CRect                      m_iconRc, m_headRc, m_bodyRc;
    int                        m_textLeft = 0, m_footerTop = 0;
    std::vector<std::unique_ptr<CButton>> m_btnWnds;
};

BEGIN_MESSAGE_MAP(CBigMessageDlg, CDialog)
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(IDOK, IDCONTINUE, &CBigMessageDlg::OnButton)
END_MESSAGE_MAP()

int ShowBigMessage(CWnd* owner, const wchar_t* text, UINT type)
{
    CBigMessageDlg dlg(owner, text ? text : L"", type);
    return static_cast<int>(dlg.Run());
}

} // namespace one
