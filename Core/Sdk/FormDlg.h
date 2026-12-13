#pragma once
// Hộp thoại nhập liệu dựng bằng code (không cần resource): nhãn bên trái, control bên phải, nút Lưu / Hủy dưới cùng.
// Dùng: class CMyDlg : public one::CFormDlg { OnInitDialog() { CDialog::OnInitDialog(); BeginForm(); Label(..); Edit(..); Next(); ... EndForm(); } };
//       INT_PTR r = one::RunTemplate(dlg, L"Tiêu đề", parent);

#include <memory>
#include <vector>
#include "Date.h"

namespace one {

inline std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

inline Date GetDtp(CDateTimeCtrl& c)
{
    SYSTEMTIME st{};
    c.GetTime(&st);
    return Date(st.wYear, st.wMonth, st.wDay);
}

inline void SetDtp(CDateTimeCtrl& c, const Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    c.SetTime(&st);
}

// Dựng hộp thoại modal từ mẫu rỗng trong bộ nhớ (control tạo trong OnInitDialog).
inline INT_PTR RunTemplate(CDialog& dlg, const wchar_t* title, CWnd* owner)
{
    std::vector<WORD> t;
    auto put = [&](WORD w) { t.push_back(w); };
    auto put32 = [&](DWORD d) { put(LOWORD(d)); put(HIWORD(d)); };
    put32(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER);
    put32(0);
    put(0);
    put(0); put(0); put(100); put(60);
    put(0); put(0);
    for (const wchar_t* p = title; ; ++p) {
        put(static_cast<WORD>(*p));
        if (!*p)
            break;
    }
    put(9);
    for (const wchar_t* p = L"Segoe UI"; ; ++p) {
        put(static_cast<WORD>(*p));
        if (!*p)
            break;
    }
    HGLOBAL h = ::GlobalAlloc(GMEM_FIXED, t.size() * sizeof(WORD));   // GMEM_FIXED: MFC đọc bằng LockResource
    if (!h)
        return -1;
    memcpy(h, t.data(), t.size() * sizeof(WORD));
    if (!dlg.InitModalIndirect(h, owner)) {
        ::GlobalFree(h);
        return -1;
    }
    const INT_PTR r = dlg.DoModal();
    ::GlobalFree(h);
    return r;
}

class CFormDlg : public CDialog {
protected:
    explicit CFormDlg(CWnd* owner) : CDialog(), m_owner(owner) {}

    void BeginForm()
    {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        m_font.CreateFontIndirectW(&lf);
        CClientDC dc(this);
        m_dpi = dc.GetDeviceCaps(LOGPIXELSX);
        m_lx = S(16);
        m_lw = S(130);
        m_ex = m_lx + m_lw + S(8);
        m_ew = S(300);
        m_rowH = S(26);
        m_gap = S(12);
        m_y = S(16);
    }
    int S(int v) const { return ::MulDiv(v, m_dpi, 96); }

    void Label(const wchar_t* text)
    {
        auto s = std::make_unique<CStatic>();
        s->Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(m_lx, m_y, m_lx + m_lw, m_y + m_rowH), this);
        s->SetFont(&m_font);
        m_labels.push_back(std::move(s));
    }
    void Edit(CEdit& e, UINT id)
    {
        e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(m_ex, m_y, m_ex + m_ew, m_y + m_rowH), this, id);
        e.SetFont(&m_font);
    }
    void Combo(CComboBox& c, UINT id, DWORD style = CBS_DROPDOWNLIST)
    {
        c.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | style, CRect(m_ex, m_y, m_ex + m_ew, m_y + S(260)), this, id);
        c.SetFont(&m_font);
    }
    void DateField(CDateTimeCtrl& d, UINT id, int width = 0)
    {
        d.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(m_ex, m_y, m_ex + (width ? width : m_ew), m_y + m_rowH), this, id);
        d.SetFont(&m_font);
        d.SetFormat(L"dd/MM/yyyy");
    }
    void Next() { m_y += m_rowH + m_gap; }
    void EndForm()
    {
        m_y += S(6);
        const int bw = S(96), bh = S(32);
        m_ok.Create(L"Lưu", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(m_ex + m_ew - 2 * bw - S(8), m_y, m_ex + m_ew - bw - S(8), m_y + bh), this, IDOK);
        m_cancel.Create(L"Hủy", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(m_ex + m_ew - bw, m_y, m_ex + m_ew, m_y + bh), this, IDCANCEL);
        m_ok.SetFont(&m_font);
        m_cancel.SetFont(&m_font);
        m_y += bh + S(16);
        CRect wr(0, 0, m_ex + m_ew + S(16), m_y);
        ::AdjustWindowRectEx(&wr, GetStyle(), FALSE, GetExStyle());
        SetWindowPos(nullptr, 0, 0, wr.Width(), wr.Height(), SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow(m_owner);
    }

    CWnd*   m_owner;
    CFont   m_font;
    int     m_dpi = 96, m_lx = 0, m_lw = 0, m_ex = 0, m_ew = 0, m_rowH = 0, m_gap = 0, m_y = 0;
    CButton m_ok, m_cancel;
    std::vector<std::unique_ptr<CStatic>> m_labels;
};

} // namespace one
