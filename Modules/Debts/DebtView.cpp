#include "pch.h"
#include "Modules/Debts/DebtView.h"
#include "Modules/Debts/DebtRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/MoneyEdit.h"
#include <algorithm>

namespace debts {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(10, 110, 100);
const COLORREF kOwe = RGB(197, 34, 31);
const COLORREF kLent = RGB(24, 128, 56);
const COLORREF kWarn = RGB(214, 110, 0);
const int kPad = 8;
constexpr UINT WM_DEFERRED_REFRESH = WM_APP + 61;

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

one::Date GetDtp(CDateTimeCtrl& c)
{
    SYSTEMTIME st{};
    c.GetTime(&st);
    return one::Date(st.wYear, st.wMonth, st.wDay);
}

void SetDtp(CDateTimeCtrl& c, const one::Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    c.SetTime(&st);
}

// Dựng hộp thoại modal từ mẫu rỗng trong bộ nhớ (control tạo trong OnInitDialog).
INT_PTR RunTemplate(CDialog& dlg, const wchar_t* title, CWnd* owner)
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

// Khung chung cho hộp thoại nhập: nhãn bên trái, control bên phải, nút Lưu / Hủy dưới cùng.
class CFormDlg : public CDialog {
protected:
    CFormDlg(CWnd* owner) : CDialog(), m_owner(owner) {}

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
    void Date(CDateTimeCtrl& d, UINT id, int width = 0)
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

// ---------------------------------------------------------------------------
// Thêm / sửa một khoản nợ
// ---------------------------------------------------------------------------
class CDebtDlg : public CFormDlg {
public:
    CDebtDlg(CWnd* owner, DebtRepository& repo, Debt d, std::vector<QuyOption> quy) : CFormDlg(owner), m_repo(repo), m_debt(std::move(d)), m_quy(std::move(quy)) {}
    const Debt& Result() const { return m_debt; }
    INT_PTR Run() { return RunTemplate(*this, m_debt.id ? L"Sửa khoản nợ" : L"Thêm khoản nợ", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        Label(L"Loại:");
        Combo(m_dir, IDC_DB_DIR);
        Next();
        Label(L"Lấy tiền từ quỹ:");
        m_quyLabel = m_labels.back().get();
        Combo(m_quyCombo, IDC_DB_QUY);
        Next();
        Label(L"Người:");
        Combo(m_person, IDC_DB_PERSON, CBS_DROPDOWN | CBS_AUTOHSCROLL);
        Next();
        Label(L"Số tiền (gốc):");
        Edit(m_amount, IDC_DB_AMOUNT);
        one::AttachMoneyFormat(m_amount.GetSafeHwnd());
        Next();
        Label(L"Ngày vay:");
        Date(m_start, IDC_DB_START, S(140));
        Next();
        m_hasDue.Create(L"Có hạn trả:", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(m_lx, m_y, m_lx + m_lw, m_y + m_rowH), this, IDC_DB_HAS_DUE);
        m_hasDue.SetFont(&m_font);
        Date(m_due, IDC_DB_DUE, S(140));
        Next();
        Label(L"Lãi suất (%/năm):");
        Edit(m_rate, IDC_DB_RATE);
        Next();
        Label(L"Ghi chú:");
        Edit(m_note, IDC_DB_NOTE);
        Next();
        EndForm();

        m_dir.AddString(DirectionLabel(Direction::Owe));
        m_dir.AddString(DirectionLabel(Direction::Lent));
        m_dir.SetCurSel(m_debt.direction == Direction::Owe ? 0 : 1);
        UpdateQuy();
        for (const auto& p : m_repo.Persons())
            m_person.AddString(p.c_str());
        m_person.SetWindowTextW(m_debt.person.c_str());
        if (m_debt.principal > 0)
            m_amount.SetWindowTextW(one::FormatMoney(m_debt.principal).c_str());
        SetDtp(m_start, m_debt.startDate.IsValid() ? m_debt.startDate : one::Date::Today());
        m_hasDue.SetCheck(m_debt.dueDate ? BST_CHECKED : BST_UNCHECKED);
        SetDtp(m_due, m_debt.dueDate ? *m_debt.dueDate : one::Date::Today().AddDays(30));
        m_due.EnableWindow(m_debt.dueDate.has_value());
        if (m_debt.ratePct) {
            wchar_t b[32];
            swprintf_s(b, L"%g", *m_debt.ratePct);
            m_rate.SetWindowTextW(b);
        }
        m_rate.SetCueBanner(L"để trống nếu không tính lãi");
        m_amount.SetCueBanner(L"vd: 5000000, 5tr, 500k");
        m_note.SetWindowTextW(m_debt.note.c_str());
        m_person.SetFocus();
        return FALSE;
    }

    afx_msg void OnHasDue() { m_due.EnableWindow(m_hasDue.GetCheck() == BST_CHECKED); }

    // Cho người khác vay: lấy tiền từ một quỹ (mặc định Dự phòng tháng). Mình đi vay: tiền vào quỹ "Chờ chia". Sửa khoản đã có: không đổi.
    void UpdateQuy()
    {
        m_quyCombo.ResetContent();
        const bool lent = m_dir.GetCurSel() == 1;
        if (m_debt.id != 0) {
            m_quyLabel->SetWindowTextW(L"Nguồn tiền:");
            m_quyCombo.AddString(L"(không đổi khi sửa)");
            m_quyCombo.SetCurSel(0);
            m_quyCombo.EnableWindow(FALSE);
        } else if (lent) {
            m_quyLabel->SetWindowTextW(L"Lấy tiền từ quỹ:");
            for (const auto& q : m_quy)
                m_quyCombo.AddString((q.name + L"  (còn " + one::FormatMoney(q.Remaining()) + L")").c_str());
            m_quyCombo.SetCurSel(DefaultQuyIndex(m_quy));
            m_quyCombo.EnableWindow(!m_quy.empty());
        } else {
            m_quyLabel->SetWindowTextW(L"Tiền vay vào:");
            m_quyCombo.AddString(L"Chờ chia (quỹ chưa chia)");
            m_quyCombo.SetCurSel(0);
            m_quyCombo.EnableWindow(FALSE);
        }
    }
    afx_msg void OnDirChanged() { UpdateQuy(); }

    void OnOK() override
    {
        Debt d = m_debt;
        d.direction = m_dir.GetCurSel() == 1 ? Direction::Lent : Direction::Owe;
        d.person = GetText(m_person);
        if (d.person.find_first_not_of(L" \t") == std::wstring::npos) {
            AfxMessageBox(L"Nhập tên người.", MB_ICONINFORMATION);
            m_person.SetFocus();
            return;
        }
        auto amt = one::ParseMoney(GetText(m_amount));
        if (!amt || *amt <= 0) {
            AfxMessageBox(L"Số tiền chưa đúng. Ví dụ: 5000000, 5tr, 500k.", MB_ICONINFORMATION);
            m_amount.SetFocus();
            return;
        }
        d.principal = *amt;
        d.startDate = GetDtp(m_start);
        d.dueDate.reset();
        if (m_hasDue.GetCheck() == BST_CHECKED)
            d.dueDate = GetDtp(m_due);
        d.ratePct.reset();
        std::wstring rate = GetText(m_rate);
        if (rate.find_first_not_of(L" \t") != std::wstring::npos) {
            for (auto& c : rate)
                if (c == L',')
                    c = L'.';
            wchar_t* end = nullptr;
            const double v = wcstod(rate.c_str(), &end);
            if (end == rate.c_str() || v < 0 || v > 1000) {
                AfxMessageBox(L"Lãi suất chưa đúng (0 đến 1000 %/năm).", MB_ICONINFORMATION);
                m_rate.SetFocus();
                return;
            }
            if (v > 0)
                d.ratePct = v;
        }
        d.note = GetText(m_note);
        if (d.dueDate && *d.dueDate < d.startDate) {
            AfxMessageBox(L"Hạn trả không được trước ngày vay.", MB_ICONINFORMATION);
            return;
        }
        if (m_debt.id == 0 && d.direction == Direction::Lent) {
            const int qi = m_quyCombo.GetCurSel();
            if (m_quy.empty() || qi < 0 || qi >= static_cast<int>(m_quy.size())) {
                AfxMessageBox(L"Cho vay phải lấy tiền từ một quỹ.\nChưa có quỹ nào: vào Chia tiêu dùng, bấm \"Thêm khoản quỹ...\" và chia tiền (ví dụ quỹ Dự phòng tháng).", MB_ICONINFORMATION);
                return;
            }
            const QuyOption& q = m_quy[static_cast<size_t>(qi)];
            if (d.principal > q.Remaining()) {
                AfxMessageBox((L"Quỹ \"" + q.name + L"\" tháng này chỉ còn " + one::FormatMoney(q.Remaining()) + L", không đủ " + one::FormatMoney(d.principal) +
                               L".\nChọn quỹ khác hoặc chia thêm tiền vào quỹ này ở Chia tiêu dùng.").c_str(), MB_ICONINFORMATION);
                return;
            }
            d.quyUid = q.uid;
        }
        m_debt = d;
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    DebtRepository& m_repo;
    Debt            m_debt;
    std::vector<QuyOption> m_quy;
    CComboBox       m_quyCombo;
    CStatic*        m_quyLabel = nullptr;
    CComboBox       m_dir, m_person;
    CEdit           m_amount, m_rate, m_note;
    CDateTimeCtrl   m_start, m_due;
    CButton         m_hasDue;
};

BEGIN_MESSAGE_MAP(CDebtDlg, CDialog)
    ON_BN_CLICKED(IDC_DB_HAS_DUE, &CDebtDlg::OnHasDue)
    ON_CBN_SELCHANGE(IDC_DB_DIR, &CDebtDlg::OnDirChanged)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
// Ghi một lần trả / thu tiền
// ---------------------------------------------------------------------------
class CPayDlg : public CFormDlg {
public:
    CPayDlg(CWnd* owner, const DebtRow& row, std::vector<QuyOption> quy, bool all) : CFormDlg(owner), m_row(row), m_quy(std::move(quy)), m_all(all) { m_pay.debtId = row.debt.id; m_pay.date = one::Date::Today(); }
    const Payment& Result() const { return m_pay; }
    INT_PTR Run()
    {
        const bool owe = m_row.debt.direction == Direction::Owe;
        return RunTemplate(*this, owe ? (m_all ? L"Trả toàn bộ nợ" : L"Trả một phần nợ") : (m_all ? L"Họ trả toàn bộ" : L"Họ trả một phần"), m_owner);
    }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        {
            const std::wstring info = std::wstring(DirectionLabel(m_row.debt.direction)) + L" · " + m_row.debt.person + L"\nCòn lại: " + one::FormatMoney(m_row.remaining) +
                                      (m_row.interest > 0 ? L" (lãi tạm tính " + one::FormatMoney(m_row.interest) + L")" : L"");
            auto s = std::make_unique<CStatic>();
            s->Create(info.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 2), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH * 2 + m_gap;
        }
        Label(L"Ngày:");
        Date(m_date, IDC_DB_PAY_DATE, S(140));
        Next();
        Label(L"Số tiền:");
        Edit(m_amount, IDC_DB_PAY_AMOUNT);
        one::AttachMoneyFormat(m_amount.GetSafeHwnd());
        Next();
        if (m_row.debt.direction == Direction::Owe) {
            Label(L"Trả từ quỹ:");
            Combo(m_quyCombo, IDC_DB_QUY);
            Next();
        } else {
            auto s = std::make_unique<CStatic>();
            s->Create(L"Tiền họ trả về thẳng quỹ \"Chờ chia\".", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH + m_gap;
        }
        Label(L"Ghi chú:");
        Edit(m_note, IDC_DB_PAY_NOTE);
        Next();
        EndForm();
        if (m_row.debt.direction == Direction::Owe) {
            for (const auto& q : m_quy)
                m_quyCombo.AddString((q.name + L"  (còn " + one::FormatMoney(q.Remaining()) + L")").c_str());
            m_quyCombo.SetCurSel(DefaultQuyIndex(m_quy));
        }
        if (m_all)
            m_amount.SetReadOnly(TRUE);   // trả toàn bộ: số tiền cố định = số còn lại
        SetDtp(m_date, one::Date::Today());
        m_amount.SetWindowTextW(one::FormatMoney(m_row.remaining).c_str());
        m_amount.SetSel(0, -1);
        m_amount.SetFocus();
        return FALSE;
    }

    void OnOK() override
    {
        auto amt = one::ParseMoney(GetText(m_amount));
        if (!amt || *amt <= 0) {
            AfxMessageBox(L"Số tiền chưa đúng. Ví dụ: 500000, 500k, 1,5tr.", MB_ICONINFORMATION);
            m_amount.SetFocus();
            return;
        }
        if (*amt > m_row.remaining) {
            AfxMessageBox((L"Số tiền lớn hơn số còn lại (" + one::FormatMoney(m_row.remaining) + L").").c_str(), MB_ICONINFORMATION);
            m_amount.SetFocus();
            return;
        }
        if (m_row.debt.direction == Direction::Owe) {
            const int qi = m_quyCombo.GetCurSel();
            if (m_quy.empty() || qi < 0 || qi >= static_cast<int>(m_quy.size())) {
                AfxMessageBox(L"Trả nợ phải lấy tiền từ một quỹ.\nChưa có quỹ nào: vào Chia tiêu dùng, bấm \"Thêm khoản quỹ...\" và chia tiền (ví dụ quỹ Dự phòng tháng).", MB_ICONINFORMATION);
                return;
            }
            const QuyOption& q = m_quy[static_cast<size_t>(qi)];
            if (*amt > q.Remaining()) {
                AfxMessageBox((L"Quỹ \"" + q.name + L"\" tháng này chỉ còn " + one::FormatMoney(q.Remaining()) + L", không đủ " + one::FormatMoney(*amt) +
                               L".\nChọn quỹ khác, trả một phần nhỏ hơn hoặc chia thêm tiền vào quỹ này ở Chia tiêu dùng.").c_str(), MB_ICONINFORMATION);
                return;
            }
            m_pay.quyUid = q.uid;
        }
        m_pay.amount = *amt;
        m_pay.date = GetDtp(m_date);
        m_pay.note = GetText(m_note);
        CDialog::OnOK();
    }

private:
    DebtRow       m_row;
    std::vector<QuyOption> m_quy;
    bool          m_all = false;
    CComboBox     m_quyCombo;
    Payment       m_pay;
    CDateTimeCtrl m_date;
    CEdit         m_amount, m_note;
};

COLORREF DirColor(Direction d) { return d == Direction::Owe ? kOwe : kLent; }

std::wstring DueText(const DebtRow& r)
{
    if (!r.debt.dueDate)
        return L"";
    const std::wstring date = r.debt.dueDate->ToDisplay();
    if (r.closed())
        return date;
    if (r.daysToDue < 0)
        return date + L"  (quá " + std::to_wstring(-r.daysToDue) + L" ngày)";
    if (r.daysToDue == 0)
        return date + L"  (hôm nay)";
    return date + L"  (còn " + std::to_wstring(r.daysToDue) + L" ngày)";
}

} // namespace

BEGIN_MESSAGE_MAP(CDebtView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DEFERRED_REFRESH, &CDebtView::OnDeferredRefresh)
    ON_COMMAND(ID_DB_ADD, &CDebtView::OnAdd)
    ON_COMMAND(ID_DB_EDIT, &CDebtView::OnEdit)
    ON_COMMAND(ID_DB_DELETE, &CDebtView::OnDelete)
    ON_COMMAND(ID_DB_PAY, &CDebtView::OnPay)
    ON_COMMAND(ID_DB_PAY_ALL, &CDebtView::OnPayAll)
    ON_COMMAND(ID_DB_DEL_PAYMENT, &CDebtView::OnDelPayment)
    ON_CBN_SELCHANGE(IDC_DB_F_DIR, &CDebtView::OnFilterChanged)
    ON_CBN_SELCHANGE(IDC_DB_F_STATUS, &CDebtView::OnFilterChanged)
    ON_EN_CHANGE(IDC_DB_SEARCH, &CDebtView::OnSearchChanged)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_DB_LIST, &CDebtView::OnListChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_DB_LIST, &CDebtView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_DB_LIST, &CDebtView::OnListCustomDraw)
END_MESSAGE_MAP()

CDebtView::CDebtView(DebtRepository& repo) : m_repo(repo)
{
}

CDebtView::~CDebtView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CDebtView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CDebtView::CreateView(CWnd* parent, const one::ViewRequest&)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_font.CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 15 / 10;
    m_title.CreateFontIndirectW(&lf);

    auto label = [&](CStatic& s, const wchar_t* t, UINT id, CFont* f) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(), this, id);
        s.SetFont(f);
    };
    auto combo = [&](CComboBox& c, UINT id) {
        c.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 220), this, id);
        c.SetFont(&m_font);
    };
    AddButton(ID_DB_ADD, L"+ Thêm khoản", BS_DEFPUSHBUTTON | WS_GROUP);
    AddButton(ID_DB_PAY_ALL, L"Trả toàn bộ");
    AddButton(ID_DB_PAY, L"Trả một phần...");
    AddButton(ID_DB_EDIT, L"Sửa...");
    AddButton(ID_DB_DELETE, L"Xóa");
    label(m_l1, L"Loại:", IDC_DB_LABEL1, &m_font);
    combo(m_fDir, IDC_DB_F_DIR);
    m_fDir.AddString(L"Tất cả");
    m_fDir.AddString(L"Mình nợ");
    m_fDir.AddString(L"Họ nợ mình");
    m_fDir.SetCurSel(0);
    label(m_l2, L"Trạng thái:", IDC_DB_LABEL2, &m_font);
    combo(m_fStatus, IDC_DB_F_STATUS);
    m_fStatus.AddString(L"Đang nợ");
    m_fStatus.AddString(L"Đã trả hết");
    m_fStatus.AddString(L"Tất cả");
    m_fStatus.SetCurSel(0);
    m_search.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, IDC_DB_SEARCH);
    m_search.SetFont(&m_font);
    m_search.SetCueBanner(L"tìm người, ghi chú...");

    label(m_summary, L"", IDC_DB_SUMMARY, &m_bold);
    label(m_summary2, L"", IDC_DB_SUMMARY + 100, &m_font);
    label(m_payTitle, L"Lịch sử trả / thu của khoản đang chọn", IDC_DB_SUMMARY + 101, &m_bold);
    label(m_personTitle, L"Tổng hợp theo người (đang nợ)", IDC_DB_SUMMARY + 102, &m_bold);
    AddButton(ID_DB_DEL_PAYMENT, L"Xóa lần trả");

    auto list = [&](CListCtrl& l, UINT id) {
        l.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                 CRect(), this, id);
        l.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        l.SetFont(&m_font);
    };
    list(m_list, IDC_DB_LIST);
    m_list.InsertColumn(0, L"Người", LVCFMT_LEFT, 170);
    m_list.InsertColumn(1, L"Loại", LVCFMT_LEFT, 90);
    m_list.InsertColumn(2, L"Gốc", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(3, L"Đã trả / thu", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(4, L"Còn lại", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(5, L"Lãi tạm tính", LVCFMT_RIGHT, 110);
    m_list.InsertColumn(6, L"Hạn trả", LVCFMT_LEFT, 190);
    m_list.InsertColumn(7, L"Ghi chú", LVCFMT_LEFT, 240);
    list(m_payments, IDC_DB_PAYMENTS);
    m_payments.InsertColumn(0, L"Ngày", LVCFMT_LEFT, 100);
    m_payments.InsertColumn(1, L"Số tiền", LVCFMT_RIGHT, 130);
    m_payments.InsertColumn(2, L"Ghi chú", LVCFMT_LEFT, 260);
    list(m_persons, IDC_DB_PERSONS);
    m_persons.InsertColumn(0, L"Người", LVCFMT_LEFT, 170);
    m_persons.InsertColumn(1, L"Số khoản", LVCFMT_RIGHT, 70);
    m_persons.InsertColumn(2, L"Chênh lệch", LVCFMT_RIGHT, 140);
    m_persons.InsertColumn(3, L"", LVCFMT_LEFT, 150);

    Layout();
    Refresh();
    m_sub = m_repo.Core().Events().Subscribe("debts.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    return TRUE;
}

LRESULT CDebtView::OnDeferredRefresh(WPARAM, LPARAM)
{
    Refresh();
    return 0;
}

Filter CDebtView::CurrentFilter()
{
    Filter f;
    const int d = m_fDir.GetCurSel();
    if (d == 1)
        f.direction = Direction::Owe;
    else if (d == 2)
        f.direction = Direction::Lent;
    const int s = m_fStatus.GetCurSel();
    f.status = s == 1 ? Filter::Status::Closed : (s == 2 ? Filter::Status::All : Filter::Status::Open);
    f.search = GetText(m_search);
    return f;
}

void CDebtView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&m_title);
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_font);
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    m_headerH = 10 + titleH + 2 + lineH + 14;
    auto txtW = [&](const wchar_t* t) { return static_cast<int>(dc.GetTextExtent(t).cx); };
    auto place = [&](CWnd& w, int l, int t, int wd, int h) { w.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };

    int y = m_headerH + kPad;
    place(m_summary, kPad, y, rc.Width() - 2 * kPad, lineH + 8);
    y += lineH + 8;
    place(m_summary2, kPad, y, rc.Width() - 2 * kPad, lineH + 6);
    y += lineH + 10;

    int x = kPad;
    for (UINT id : { ID_DB_ADD, ID_DB_PAY_ALL, ID_DB_PAY, ID_DB_EDIT, ID_DB_DELETE }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int bw = txtW(t) + 28;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 4;
    }
    x += 14;
    place(m_l1, x, y, txtW(L"Loại:") + 6, btnH);
    x += txtW(L"Loại:") + 10;
    place(m_fDir, x, y, 120, 220);
    x += 130;
    place(m_l2, x, y, txtW(L"Trạng thái:") + 6, btnH);
    x += txtW(L"Trạng thái:") + 10;
    place(m_fStatus, x, y, 120, 220);
    x += 130;
    place(m_search, x, y, (std::max)(120, static_cast<int>(rc.right) - kPad - x), btnH);
    y += btnH + 8;

    const int remain = rc.bottom - kPad - y;
    const int topH = (std::max)(120, remain * 52 / 100);
    place(m_list, kPad, y, rc.Width() - 2 * kPad, topH);
    y += topH + 8;
    const int half = (rc.Width() - 3 * kPad) * 58 / 100;
    const int right = rc.Width() - 3 * kPad - half;
    place(m_payTitle, kPad, y, half - 110, lineH + 6);
    GetDlgItem(ID_DB_DEL_PAYMENT)->MoveWindow(kPad + half - 100, y - 2, 100, lineH + 8);
    place(m_personTitle, kPad * 2 + half, y, right, lineH + 6);
    y += lineH + 10;
    place(m_payments, kPad, y, half, rc.bottom - kPad - y);
    place(m_persons, kPad * 2 + half, y, right, rc.bottom - kPad - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CDebtView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

int64_t CDebtView::SelectedId()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel < 0 ? 0 : static_cast<int64_t>(m_list.GetItemData(sel));
}

void CDebtView::Refresh()
{
    if (!m_list.GetSafeHwnd())
        return;
    m_repo.Core().Ui().RunGuarded(L"tải công nợ", [&] {
        const int64_t keep = SelectedId();
        m_rows = m_repo.Debts(CurrentFilter());
        m_list.SetRedraw(FALSE);
        m_list.DeleteAllItems();
        int row = 0;
        for (const auto& r : m_rows) {
            const Debt& d = r.debt;
            m_list.InsertItem(row, d.person.c_str());
            m_list.SetItemData(row, static_cast<DWORD_PTR>(d.id));
            m_list.SetItemText(row, 1, DirectionLabel(d.direction));
            m_list.SetItemText(row, 2, one::FormatMoney(d.principal).c_str());
            m_list.SetItemText(row, 3, one::FormatMoney(r.paid).c_str());
            m_list.SetItemText(row, 4, r.closed() ? L"Đã xong" : one::FormatMoney(r.remaining).c_str());
            m_list.SetItemText(row, 5, r.interest > 0 ? one::FormatMoney(r.interest).c_str() : L"");
            m_list.SetItemText(row, 6, DueText(r).c_str());
            m_list.SetItemText(row, 7, d.note.c_str());
            if (d.id == keep)
                m_list.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ++row;
        }
        if (keep == 0 && row > 0)
            m_list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.SetRedraw(TRUE);

        const Totals t = m_repo.Summarize();
        const int64_t net = t.lentRemaining - t.oweRemaining;
        m_summary.SetWindowTextW((L"Mình nợ: " + one::FormatMoney(t.oweRemaining) + L" (" + std::to_wstring(t.oweCount) + L" khoản)   ·   Họ nợ mình: " +
                                  one::FormatMoney(t.lentRemaining) + L" (" + std::to_wstring(t.lentCount) + L" khoản)   ·   Chênh lệch: " +
                                  (net >= 0 ? L"+" : L"−") + one::FormatMoney(std::llabs(net))).c_str());
        std::wstring s2;
        if (t.overdueCount)
            s2 += std::to_wstring(t.overdueCount) + L" khoản quá hạn";
        if (t.dueSoonCount)
            s2 += (s2.empty() ? L"" : L"  ·  ") + std::to_wstring(t.dueSoonCount) + L" khoản đến hạn trong 7 ngày tới";
        if (s2.empty())
            s2 = L"Không có khoản nào quá hạn hay sắp đến hạn";
        s2 += L"  ·  Đã trả / thu trong tháng này: " + one::FormatMoney(t.paidThisMonth);
        m_summary2.SetWindowTextW(s2.c_str());

        m_persons.SetRedraw(FALSE);
        m_persons.DeleteAllItems();
        int pr = 0;
        for (const auto& p : m_repo.PersonNets()) {
            m_persons.InsertItem(pr, p.person.c_str());
            m_persons.SetItemText(pr, 1, std::to_wstring(p.count).c_str());
            m_persons.SetItemText(pr, 2, ((p.net >= 0 ? L"+" : L"−") + one::FormatMoney(std::llabs(p.net))).c_str());
            m_persons.SetItemText(pr, 3, p.net > 0 ? L"họ nợ mình" : (p.net < 0 ? L"mình nợ họ" : L"hòa"));
            ++pr;
        }
        m_persons.SetRedraw(TRUE);
        FillPayments();
    });
    Invalidate(FALSE);
}

void CDebtView::FillPayments()
{
    m_payments.SetRedraw(FALSE);
    m_payments.DeleteAllItems();
    m_pays.clear();
    if (const int64_t id = SelectedId()) {
        m_pays = m_repo.Payments(id);
        int row = 0;
        for (const auto& p : m_pays) {
            m_payments.InsertItem(row, p.date.ToDisplay().c_str());
            m_payments.SetItemData(row, static_cast<DWORD_PTR>(p.id));
            m_payments.SetItemText(row, 1, one::FormatMoney(p.amount).c_str());
            m_payments.SetItemText(row, 2, p.note.c_str());
            ++row;
        }
    }
    m_payments.SetRedraw(TRUE);
}

void CDebtView::OnFilterChanged()
{
    Refresh();
}

void CDebtView::OnSearchChanged()
{
    Refresh();
}

void CDebtView::OnListChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if ((nm->uChanged & LVIF_STATE) && (nm->uNewState & LVIS_SELECTED) && !(nm->uOldState & LVIS_SELECTED)) {
        FillPayments();
        UpdatePayButtons();
    }
}

// Nút trả nợ đổi chữ theo khoản đang chọn: mình nợ người ta ("Trả...") hay họ nợ mình ("Họ trả...").
void CDebtView::UpdatePayButtons()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    const bool lent = row && row->debt.direction == Direction::Lent;
    GetDlgItem(ID_DB_PAY_ALL)->SetWindowTextW(lent ? L"Họ trả toàn bộ" : L"Trả toàn bộ");
    GetDlgItem(ID_DB_PAY)->SetWindowTextW(lent ? L"Họ trả một phần..." : L"Trả một phần...");
    Layout();
}

void CDebtView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    OnEdit();
}

void CDebtView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT:
        *pResult = CDRF_NOTIFYSUBITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        const size_t i = static_cast<size_t>(cd->nmcd.dwItemSpec);
        if (i >= m_rows.size())
            break;
        const DebtRow& r = m_rows[i];
        if (r.closed()) {
            cd->clrText = RGB(150, 154, 160);
        } else if (cd->iSubItem == 1 || cd->iSubItem == 4) {
            cd->clrText = DirColor(r.debt.direction);
        } else if (cd->iSubItem == 6 && r.debt.dueDate) {
            cd->clrText = r.overdue ? kOwe : (r.daysToDue <= 7 ? kWarn : kText);
        } else {
            cd->clrText = kText;
        }
        break;
    }
    default:
        break;
    }
}

void CDebtView::OnAdd()
{
    Debt d;
    d.startDate = one::Date::Today();
    CDebtDlg dlg(this, m_repo, d, m_repo.Quy());
    if (dlg.Run() != IDOK)
        return;
    Debt nd = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"thêm khoản nợ", [&] { m_repo.Save(nd); });
}

void CDebtView::OnEdit()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    CDebtDlg dlg(this, m_repo, row->debt, m_repo.Quy());
    if (dlg.Run() != IDOK)
        return;
    Debt nd = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"lưu khoản nợ", [&] { m_repo.Save(nd); });
}

void CDebtView::OnDelete()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    const std::wstring q = L"Xóa khoản \"" + row->debt.person + L" · " + one::FormatMoney(row->debt.principal) + L"\"?\n" +
                           (row->paid > 0 ? L"Cả " + std::to_wstring(m_pays.size()) + L" lần trả đã ghi cũng sẽ bị xóa.\n" : L"") + L"Việc này không thể hoàn tác.";
    if (AfxMessageBox(q.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa khoản nợ", [&] { m_repo.Delete(id); });
}

void CDebtView::OnPay() { PayDialog(false); }
void CDebtView::OnPayAll() { PayDialog(true); }

void CDebtView::PayDialog(bool all)
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    if (row->closed()) {
        AfxMessageBox(L"Khoản này đã trả hết.", MB_ICONINFORMATION);
        return;
    }
    CPayDlg dlg(this, *row, m_repo.Quy(), all);
    if (dlg.Run() != IDOK)
        return;
    Payment p = dlg.Result();
    if (m_repo.Core().Ui().RunGuarded(L"ghi lần trả", [&] { m_repo.AddPayment(p); })) {
        const auto after = m_repo.Get(id);
        if (after && after->closed())
            m_repo.Core().Ui().SetStatusText(L"Đã trả hết khoản của " + after->debt.person + L".");
    }
}

void CDebtView::OnDelPayment()
{
    const int sel = m_payments.GetNextItem(-1, LVNI_SELECTED);
    if (sel < 0)
        return;
    const int64_t pid = static_cast<int64_t>(m_payments.GetItemData(sel));
    if (AfxMessageBox(L"Xóa lần trả này?\nSố còn lại của khoản nợ sẽ được tính lại.", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa lần trả", [&] { m_repo.DeletePayment(pid); });
}

BOOL CDebtView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && ::GetFocus() == m_list.GetSafeHwnd()) {
        OnDelete();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CDebtView::OnPaint()
{
    CPaintDC paintDC(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(paintDC, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    int y = 10;
    CFont* old = dc.SelectObject(&m_title);
    dc.SetTextColor(kAccentDark);
    const std::wstring title = L"🤝  Công nợ";
    dc.TextOutW(kPad + 4, y, title.c_str(), static_cast<int>(title.size()));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const std::wstring tag = L"Ghi tiền mình nợ và tiền người khác nợ mình: trả từng phần, hạn trả, lãi, nhắc nhở và tổng hợp theo người.";
    dc.TextOutW(kPad + 4, y, tag.c_str(), static_cast<int>(tag.size()));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CDebtView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd) {
            const UINT id = static_cast<UINT>(pWnd->GetDlgCtrlID());
            if (id == IDC_DB_SUMMARY)
                c = kAccentDark;
            else if (id == IDC_DB_SUMMARY + 100)
                c = kMuted;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace debts
