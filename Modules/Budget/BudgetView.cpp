#include "pch.h"
#include "Modules/Budget/BudgetView.h"
#include "Modules/Budget/BudgetRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/MoneyEdit.h"
#include <algorithm>

namespace budget {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(2, 119, 189);
const COLORREF kOk = RGB(30, 142, 62);
const COLORREF kWarn = RGB(240, 150, 0);
const COLORREF kOver = RGB(217, 48, 37);
const int kPad = 8;
constexpr UINT WM_DEFERRED_REFRESH = WM_APP + 62;

COLORREF LevelColor(Level l) { return l == Level::Over ? kOver : (l == Level::Warn ? kWarn : kOk); }

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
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
// Đặt / sửa một hạn mức
// ---------------------------------------------------------------------------
class CLimitDlg : public CFormDlg {
public:
    CLimitDlg(CWnd* owner, BudgetRepository& repo, Limit l) : CFormDlg(owner), m_repo(repo), m_limit(std::move(l)) {}
    const Limit& Result() const { return m_limit; }
    INT_PTR Run() { return RunTemplate(*this, m_limit.id ? L"Sửa số tiền chia" : L"Chia thêm một khoản", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        Label(L"Hạng mục:");
        Combo(m_item, IDC_BG_ITEM);
        Next();
        Label(L"Được chia trong tháng:");
        Edit(m_amount, IDC_BG_AMOUNT);
        one::AttachMoneyFormat(m_amount.GetSafeHwnd());
        Next();
        Label(L"Nhắc khi dùng tới (%):");
        Edit(m_alert, IDC_BG_ALERT);
        Next();
        {
            auto s = std::make_unique<CStatic>();
            s->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH), this, IDC_BG_HINT);
            s->SetFont(&m_font);
            m_hint = s.get();
            m_labels.push_back(std::move(s));
            m_y += m_rowH + m_gap;
        }
        EndForm();

        const auto limits = m_repo.Limits(m_limit.month);
        auto taken = [&](const std::wstring& uid) {
            for (const auto& l : limits)
                if (l.itemUid == uid && l.id != m_limit.id)
                    return true;
            return false;
        };
        if (m_limit.id && m_limit.itemUid.empty()) {   // chỉ khi sửa một dòng "tổng" đặt riêng từ trước; còn lại dòng tổng luôn tự tính
            m_uids.push_back(L"");
            m_item.AddString(L"Tổng chi tiêu cả tháng");
        }
        for (const auto& c : m_repo.Categories()) {
            if (taken(c.uid))
                continue;
            m_uids.push_back(c.uid);
            m_item.AddString(c.name.c_str());
        }
        int sel = 0;
        for (size_t i = 0; i < m_uids.size(); ++i)
            if (m_uids[i] == m_limit.itemUid)
                sel = static_cast<int>(i);
        m_item.SetCurSel(sel);
        if (m_limit.id)
            m_item.EnableWindow(FALSE);
        if (m_limit.amount > 0)
            m_amount.SetWindowTextW(one::FormatMoney(m_limit.amount).c_str());
        m_amount.SetCueBanner(L"vd: 3000000, 3tr, 500k");
        m_alert.SetWindowTextW(std::to_wstring(m_limit.alertPct).c_str());
        UpdateHint(m_limit.amount <= 0);
        m_amount.SetFocus();
        return FALSE;
    }

    void UpdateHint(bool prefill)
    {
        const int sel = m_item.GetCurSel();
        if (sel < 0 || sel >= static_cast<int>(m_uids.size()))
            return;
        const int64_t avg = m_repo.AverageSpent(m_uids[static_cast<size_t>(sel)], 3);
        m_hint->SetWindowTextW(avg > 0 ? (L"Trung bình 3 tháng gần đây bạn chi: " + one::FormatMoney(avg)).c_str()
                                       : L"Chưa có số liệu chi tiêu những tháng trước.");
        if (prefill && avg > 0) {
            const int64_t round = ((avg + 9999) / 10000) * 10000;   // làm tròn lên chục nghìn
            m_amount.SetWindowTextW(one::FormatMoney(round).c_str());
            m_amount.SetSel(0, -1);
        }
    }

    afx_msg void OnItemChanged() { UpdateHint(true); }

    void OnOK() override
    {
        auto amt = one::ParseMoney(GetText(m_amount));
        if (!amt || *amt <= 0) {
            AfxMessageBox(L"Số tiền chưa đúng. Ví dụ: 3000000, 3tr, 500k.", MB_ICONINFORMATION);
            m_amount.SetFocus();
            return;
        }
        const std::wstring a = GetText(m_alert);
        wchar_t* end = nullptr;
        const long pct = wcstol(a.c_str(), &end, 10);
        if (a.empty() || end == a.c_str() || *end != L'\0' || pct < 1 || pct > 100) {
            AfxMessageBox(L"Ngưỡng nhắc phải là số từ 1 đến 100.", MB_ICONINFORMATION);
            m_alert.SetFocus();
            return;
        }
        const int sel = m_item.GetCurSel();
        if (sel < 0 || sel >= static_cast<int>(m_uids.size())) {
            AfxMessageBox(L"Chọn hạng mục.", MB_ICONINFORMATION);
            return;
        }
        m_limit.itemUid = m_uids[static_cast<size_t>(sel)];
        m_limit.amount = *amt;
        m_limit.alertPct = static_cast<int>(pct);
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    BudgetRepository&         m_repo;
    Limit                     m_limit;
    std::vector<std::wstring> m_uids;
    CComboBox                 m_item;
    CEdit                     m_amount, m_alert;
    CStatic*                  m_hint = nullptr;
};

BEGIN_MESSAGE_MAP(CLimitDlg, CDialog)
    ON_CBN_SELCHANGE(IDC_BG_ITEM, &CLimitDlg::OnItemChanged)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
// Chia ví vào các khoản ngân sách
// ---------------------------------------------------------------------------
std::wstring LowerVi(std::wstring s)
{
    if (!s.empty())
        ::CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

bool ContainsAny(const std::wstring& lowered, std::initializer_list<const wchar_t*> keys)
{
    for (const wchar_t* k : keys)
        if (lowered.find(k) != std::wstring::npos)
            return true;
    return false;
}

// Khoản dành cho tiết kiệm: khi thiếu tiền thì được chia SAU các khoản chi tiêu thiết yếu.
bool SavingLike(const std::wstring& name)
{
    return ContainsAny(LowerVi(name), { L"để dành", L"tiết kiệm", L"tích lũy", L"tích luỹ" });
}

// Khoản "rảnh rỗi" nhận phần tiền còn dư.
bool SpareLike(const std::wstring& name)
{
    return ContainsAny(LowerVi(name), { L"linh tinh", L"rảnh", L"giải trí", L"vớ vẩn", L"vặt" });
}

// Số tiền hiển thị dễ nhìn: 1.000.000đ
std::wstring Pretty(int64_t v)
{
    return one::FormatMoney(v);
}

class CSplitDlg : public CFormDlg {
public:
    CSplitDlg(CWnd* owner, BudgetRepository& repo, const one::Date& month) : CFormDlg(owner), m_repo(repo), m_month(month.FirstOfMonth()), m_monthKey(MonthKey(month)) {}
    const std::wstring& SourceKey() const { return m_sourceKey; }
    int64_t Pool() const { return m_pool; }
    const std::wstring& SurplusUid() const { return m_surplusUid; }
    const std::vector<std::pair<std::wstring, int64_t>>& Amounts() const { return m_amounts; }
    INT_PTR Run() { return RunTemplate(*this, (L"Chia tiêu dùng tháng " + std::to_wstring(m_month.m) + L"/" + std::to_wstring(m_month.y)).c_str(), m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        m_lw = S(290);
        m_ex = m_lx + m_lw + S(8);
        m_ew = S(220);
        m_gap = S(6);
        auto info = [&](CStatic*& slot, UINT id, int lines) {
            auto s = std::make_unique<CStatic>();
            s->Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * lines), this, id);
            s->SetFont(&m_font);
            slot = s.get();
            m_labels.push_back(std::move(s));
            m_y += m_rowH * lines + m_gap;
        };

        Label(L"Lấy tiền từ:");
        Combo(m_fund, IDC_BG_FUND);
        Next();
        Label(L"Số tiền chia thêm (từ Chờ chia):");
        Edit(m_total, IDC_BG_TOTAL);
        one::AttachMoneyFormat(m_total.GetSafeHwnd());
        Next();
        Label(L"Phần dư cho khoản:");
        Combo(m_surplus, IDC_BG_SURPLUS);
        Next();
        info(m_hint, IDC_BG_HINT, 1);
        m_auto.Create(L"Chia tự động theo thứ tự ưu tiên", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                      CRect(m_ex, m_y, m_ex + m_ew, m_y + S(30)), this, IDC_BG_AUTO);
        m_auto.SetFont(&m_font);
        m_y += S(30) + m_gap;

        m_carry = m_repo.CarryIn(m_month);
        m_sources = m_repo.Sources(m_month);
        const auto current = m_repo.CurrentSource(m_month);
        const auto period = m_repo.PeriodOf(m_monthKey);
        const std::wstring wantKey = period && !period->source.empty() ? period->source : (current ? current->Key() : std::wstring());
        int sel = 0;
        for (size_t i = 0; i < m_sources.size(); ++i) {
            const Source& src = m_sources[i];
            m_fund.AddString((src.salary ? L"Lương · " + src.name + L"  (" + Pretty(src.amount) + L"/tháng)" : src.name).c_str());
            if (!wantKey.empty() && wantKey == src.Key())
                sel = static_cast<int>(i);
        }
        m_fund.SetCurSel(m_sources.empty() ? -1 : sel);
        if (!m_sources.empty())
            m_total.SetWindowTextW(Pretty(DefaultTotal(m_sources[static_cast<size_t>(sel)])).c_str());   // = phần đang chờ chia

        m_cats = m_repo.Categories();
        if (m_cats.size() > 25)
            m_cats.resize(25);
        for (const auto& c : m_cats)
            m_saving.push_back(c.saving || SavingLike(c.name));   // quỹ Tiết kiệm: xếp sau khi chia tự động
        const auto limits = m_repo.Limits(m_monthKey);
        const std::wstring savedSurplus = m_repo.SurplusItemUid();
        int surplusSel = -1;
        for (size_t i = 0; i < m_cats.size(); ++i) {
            m_surplus.AddString(m_cats[i].name.c_str());
            if (!savedSurplus.empty() && m_cats[i].uid == savedSurplus)
                surplusSel = static_cast<int>(i);
        }
        if (surplusSel < 0)
            for (size_t i = 0; i < m_cats.size(); ++i)
                if (SpareLike(m_cats[i].name))
                    surplusSel = static_cast<int>(i);
        if (surplusSel < 0 && !m_cats.empty())
            surplusSel = static_cast<int>(m_cats.size()) - 1;
        m_surplus.SetCurSel(surplusSel);

        for (size_t i = 0; i < m_cats.size(); ++i) {
            const int64_t have = [&] {
                for (const auto& l : limits)
                    if (l.itemUid == m_cats[i].uid)
                        return l.amount;
                return static_cast<int64_t>(0);
            }();
            Label((m_cats[i].name + (have > 0 ? L"  (đã có " + Pretty(have) + L")" : L"")).c_str());
            auto e = std::make_unique<CEdit>();
            Edit(*e, IDC_BG_SPLIT_FIRST + static_cast<UINT>(i));
            one::AttachMoneyFormat(e->GetSafeHwnd());
            int64_t v = 0;
            for (const auto& l : limits)
                if (l.itemUid == m_cats[i].uid)
                    v = l.amount;
            m_existing.push_back(v);
            e->SetCueBanner(L"để trống = không chia thêm");
            m_edits.push_back(std::move(e));
            Next();
        }
        info(m_sum, IDC_BG_SPLIT_SUM, 3);
        EndForm();
        m_ready = true;
        ApplySurplusReadOnly();
        AutoSplit();   // đề xuất sẵn: bù cho các khoản còn thiếu so với mức thường dùng
        UpdateSums();
        m_auto.SetFocus();
        return FALSE;
    }

    int64_t TotalToSplit(bool& ok)
    {
        const std::wstring t = GetText(m_total);
        auto p = one::ParseMoney(t);
        ok = p && *p >= 0;
        return ok ? *p : 0;
    }

    // Số tiền mặc định cho mỗi khoản: tháng trước đã chia bao nhiêu; chưa có thì định mức cũ trong Tài chính; chưa có nữa thì trung bình chi 3 tháng.
    int64_t NeedOf(const Category& c)
    {
        int64_t v = m_repo.PreviousAmount(c.uid, m_monthKey);
        if (v <= 0)
            v = m_repo.PlannedAmount(c.uid);
        if (v <= 0)
            v = ((m_repo.AverageSpent(c.uid, 3) + 9999) / 10000) * 10000;
        return v;
    }

    // Số tiền cần chia mặc định: ví = số dư hiện có (đã gồm phần dư tháng trước); lương = lương tháng này + dư (hoặc - vượt) tháng trước.
    int64_t DefaultTotal(const Source& s) const
    {
        return (std::max)(static_cast<int64_t>(0), s.amount + (s.salary ? m_carry : 0));
    }

    size_t SurplusIndex() const
    {
        const int sel = m_surplus.GetCurSel();
        return (sel >= 0 && sel < static_cast<int>(m_cats.size())) ? static_cast<size_t>(sel) : m_cats.size();
    }

    void ApplySurplusReadOnly()
    {
        const size_t si = SurplusIndex();
        for (size_t i = 0; i < m_edits.size(); ++i)
            m_edits[i]->SetReadOnly(i == si);
    }

    // Ô của "khoản nhận phần dư" luôn = số tiền cần chia - tổng các ô còn lại (không âm). Cập nhật ngay khi có thay đổi.
    void RecomputeSurplus()
    {
        const size_t si = SurplusIndex();
        bool ok = false;
        const int64_t total = TotalToSplit(ok);
        if (si >= m_edits.size() || !ok)
            return;
        int64_t others = 0;
        for (size_t i = 0; i < m_edits.size(); ++i) {
            if (i == si)
                continue;
            if (auto p = one::ParseMoney(GetText(*m_edits[i])); p && *p > 0)
                others += *p;
        }
        const int64_t left = (std::max)(static_cast<int64_t>(0), total - others);
        m_updating = true;
        m_edits[si]->SetWindowTextW(left > 0 ? Pretty(left).c_str() : L"");
        m_updating = false;
        m_excluded.erase(si);
    }

    // Chia lần lượt theo thứ tự ưu tiên (khoản chi tiêu theo thứ tự trong Tài chính, khoản tiết kiệm sau cùng) cho tới hết tiền.
    // Ô nào bạn để trống thì bỏ qua. Phần còn dư tự chảy vào "khoản rảnh rỗi".
    void AutoSplit()
    {
        bool ok = false;
        int64_t remaining = TotalToSplit(ok);
        if (!ok || m_cats.empty())
            return;
        const size_t si = SurplusIndex();
        std::vector<size_t> order;
        for (size_t i = 0; i < m_cats.size(); ++i)
            if (i != si && !m_excluded.count(i) && !m_saving[i])
                order.push_back(i);
        for (size_t i = 0; i < m_cats.size(); ++i)
            if (i != si && !m_excluded.count(i) && m_saving[i])
                order.push_back(i);
        std::vector<int64_t> give(m_cats.size(), 0);
        for (size_t i : order) {
            const int64_t g = (std::min)(remaining, (std::max)(static_cast<int64_t>(0), NeedOf(m_cats[i]) - m_existing[i]));
            give[i] = g;
            remaining -= g;
        }
        m_updating = true;
        for (size_t i = 0; i < m_cats.size(); ++i)
            if (i != si)
                m_edits[i]->SetWindowTextW(give[i] > 0 ? Pretty(give[i]).c_str() : L"");
        m_updating = false;
        RecomputeSurplus();
    }

    bool ReadAmounts(std::vector<std::pair<std::wstring, int64_t>>& out, bool quiet)
    {
        out.clear();
        for (size_t i = 0; i < m_cats.size(); ++i) {
            const std::wstring t = GetText(*m_edits[i]);
            int64_t v = 0;
            if (t.find_first_not_of(L" \t") != std::wstring::npos) {
                auto p = one::ParseMoney(t);
                if (!p || *p < 0) {
                    if (!quiet) {
                        AfxMessageBox((L"Số tiền của \"" + m_cats[i].name + L"\" chưa đúng. Ví dụ: 2000000, 2tr, 500k.").c_str(), MB_ICONINFORMATION);
                        m_edits[i]->SetFocus();
                    }
                    return false;
                }
                v = *p;
            }
            out.push_back({ m_cats[i].uid, v });
        }
        return true;
    }

    void UpdateSums()
    {
        if (!m_sum || !m_hint || m_edits.size() != m_cats.size())
            return;
        const int fs = m_fund.GetCurSel();
        const bool has = fs >= 0 && fs < static_cast<int>(m_sources.size());
        std::wstring hint = L"Chưa có ví / nguồn lương nào trong module Tài chính.";
        if (has) {
            const Source& src = m_sources[static_cast<size_t>(fs)];
            if (src.salary) {
                hint = L"Lương: " + Pretty(src.amount) + (src.received ? L" (đã nhận)" : L" (theo mức lương)") + L"  " + (m_carry >= 0 ? L"+ dư tháng trước: " : L"− vượt tháng trước: ") +
                       Pretty(std::llabs(m_carry));
            } else {
                hint = L"Đang chờ chia: " + Pretty(src.amount) + L" (các quỹ đã chia không tính lại)";
            }
        }
        m_hint->SetWindowTextW(hint.c_str());
        bool ok = false;
        const int64_t total = TotalToSplit(ok);
        std::vector<std::pair<std::wstring, int64_t>> a;
        int64_t sum = 0;
        if (ReadAmounts(a, true))
            for (const auto& kv : a)
                sum += kv.second;
        (void)sum;
        const size_t si = SurplusIndex();
        int64_t others = 0, surplus = 0;
        for (size_t i = 0; i < a.size(); ++i) {
            if (i == si)
                surplus = a[i].second;
            else
                others += a[i].second;
        }
        std::wstring t = L"Chia thêm cho các khoản: " + Pretty(others);
        if (si < m_cats.size())
            t += L"\nPhần dư vào \"" + m_cats[si].name + L"\": " + Pretty(surplus);
        if (ok) {
            if (others > total)
                t += L"\nVƯỢT số tiền chờ chia " + Pretty(total) + L" thêm " + Pretty(others - total) + L": giảm bớt các khoản";
            else
                t += L"\nSố tiền chia thêm tối đa: " + Pretty(total);
        }
        m_sum->SetWindowTextW(t.c_str());
    }

    // Rời ô nhập: định dạng lại cho dễ nhìn (1.000.000đ).
    void Reformat(CEdit& e)
    {
        const std::wstring t = GetText(e);
        if (t.find_first_not_of(L" \t") == std::wstring::npos)
            return;
        if (auto p = one::ParseMoney(t); p && *p >= 0)
            e.SetWindowTextW(Pretty(*p).c_str());
    }

    afx_msg void OnFundChanged()
    {
        if (!m_ready)
            return;
        const int fs = m_fund.GetCurSel();
        if (fs >= 0 && fs < static_cast<int>(m_sources.size()))
            m_total.SetWindowTextW(Pretty(DefaultTotal(m_sources[static_cast<size_t>(fs)])).c_str());   // kéo theo OnTotalChanged
        RecomputeSurplus();
        UpdateSums();
    }
    afx_msg void OnSurplusChanged()
    {
        if (!m_ready)
            return;
        ApplySurplusReadOnly();
        RecomputeSurplus();
        UpdateSums();
    }
    afx_msg void OnTotalChanged()
    {
        if (!m_ready)
            return;
        RecomputeSurplus();
        UpdateSums();
    }
    afx_msg void OnAuto()
    {
        Reformat(m_total);
        AutoSplit();
        UpdateSums();
    }
    afx_msg void OnAmountChanged(UINT id)
    {
        if (m_updating || !m_ready)
            return;
        const size_t i = static_cast<size_t>(id - IDC_BG_SPLIT_FIRST);
        if (i < m_edits.size()) {
            if (GetText(*m_edits[i]).find_first_not_of(L" \t") == std::wstring::npos)
                m_excluded.insert(i);   // để trống = bỏ khoản này khỏi chia tự động
            else
                m_excluded.erase(i);
        }
        RecomputeSurplus();
        UpdateSums();
    }
    afx_msg void OnAmountKillFocus(UINT id)
    {
        const size_t i = static_cast<size_t>(id - IDC_BG_SPLIT_FIRST);
        if (i < m_edits.size())
            Reformat(*m_edits[i]);
    }
    afx_msg void OnTotalKillFocus() { Reformat(m_total); }

    void OnOK() override
    {
        const int fs = m_fund.GetCurSel();
        if (fs < 0 || fs >= static_cast<int>(m_sources.size())) {
            AfxMessageBox(L"Chọn ví hoặc nguồn lương để lấy tiền chia.", MB_ICONINFORMATION);
            return;
        }
        std::vector<std::pair<std::wstring, int64_t>> a;
        if (!ReadAmounts(a, false))
            return;
        int64_t sum = 0;
        for (const auto& kv : a)
            sum += kv.second;
        bool ok = false;
        const int64_t total = TotalToSplit(ok);
        const Source& src = m_sources[static_cast<size_t>(fs)];
        if (ok && sum > total &&
            AfxMessageBox((L"Tổng chia (" + Pretty(sum) + L") lớn hơn số tiền cần chia (" + Pretty(total) + L").\nVẫn lưu?").c_str(),
                          MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
        m_sourceKey = src.Key();
        m_pool = sum;   // phần chia thêm; phần không chia vẫn nằm ở Chờ chia
        const int ss = m_surplus.GetCurSel();
        m_surplusUid = (ss >= 0 && ss < static_cast<int>(m_cats.size())) ? m_cats[static_cast<size_t>(ss)].uid : L"";
        m_amounts = std::move(a);
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    BudgetRepository&                   m_repo;
    std::vector<Source>                 m_sources;
    std::vector<int64_t>                m_existing;   // số đã chia sẵn cho từng khoản trong tháng
    std::vector<bool>                   m_saving;   // khoản kiểu tiết kiệm (xếp sau khi chia tự động)
    one::Date                           m_month;
    std::wstring                        m_monthKey;
    int64_t                             m_carry = 0;   // dư (+) / vượt (-) từ tháng trước
    int64_t                             m_pool = 0;
    std::vector<Category>               m_cats;
    CComboBox                           m_fund, m_surplus;
    CEdit                               m_total;
    CButton                             m_auto;
    std::set<size_t>                    m_excluded;   // khoản bị để trống: không chia tự động vào
    bool                                m_updating = false;
    bool                                m_ready = false;   // đã dựng xong hộp thoại (tránh xử lý sự kiện lúc đang khởi tạo)
    std::vector<std::unique_ptr<CEdit>> m_edits;
    CStatic*                            m_hint = nullptr;
    CStatic*                            m_sum = nullptr;
    std::wstring                        m_sourceKey, m_surplusUid;
    std::vector<std::pair<std::wstring, int64_t>> m_amounts;
};

BEGIN_MESSAGE_MAP(CSplitDlg, CDialog)
    ON_CBN_SELCHANGE(IDC_BG_FUND, &CSplitDlg::OnFundChanged)
    ON_CBN_SELCHANGE(IDC_BG_SURPLUS, &CSplitDlg::OnSurplusChanged)
    ON_BN_CLICKED(IDC_BG_AUTO, &CSplitDlg::OnAuto)
    ON_EN_CHANGE(IDC_BG_TOTAL, &CSplitDlg::OnTotalChanged)
    ON_CONTROL_RANGE(EN_CHANGE, IDC_BG_SPLIT_FIRST, IDC_BG_SPLIT_FIRST + 199, &CSplitDlg::OnAmountChanged)
    ON_CONTROL_RANGE(EN_KILLFOCUS, IDC_BG_SPLIT_FIRST, IDC_BG_SPLIT_FIRST + 199, &CSplitDlg::OnAmountKillFocus)
    ON_EN_KILLFOCUS(IDC_BG_TOTAL, &CSplitDlg::OnTotalKillFocus)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
// Nhập tên một khoản chi tiêu
// ---------------------------------------------------------------------------
class CNameDlg : public CFormDlg {
public:
    CNameDlg(CWnd* owner, std::wstring name, bool saving) : CFormDlg(owner), m_name(std::move(name)), m_saving(saving) {}
    const std::wstring& Name() const { return m_name; }
    bool Saving() const { return m_saving; }
    INT_PTR Run(const wchar_t* title) { return RunTemplate(*this, title, m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        Label(L"Tên quỹ:");
        Edit(m_edit, IDC_BG_ITEMNAME);
        Next();
        Label(L"Loại quỹ:");
        Combo(m_kind, IDC_BG_ITEMKIND);
        Next();
        {
            auto s = std::make_unique<CStatic>();
            s->Create(L"Chi tiêu: dùng để chi hằng ngày, tổng các quỹ này là Ví chính.\nTiết kiệm: tiền chuyển sang module Tiết kiệm, không tính vào Ví chính.",
                      WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 2), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH * 2 + m_gap;
        }
        EndForm();
        m_kind.AddString(L"Chi tiêu");
        m_kind.AddString(L"Tiết kiệm");
        m_kind.SetCurSel(m_saving ? 1 : 0);
        m_edit.SetWindowTextW(m_name.c_str());
        m_edit.SetCueBanner(L"vd: Tiền trọ, Tiền ăn, Dự phòng");
        m_edit.SetFocus();
        m_edit.SetSel(0, -1);
        return FALSE;
    }
    void OnOK() override
    {
        m_name = GetText(m_edit);
        if (m_name.find_first_not_of(L" \t") == std::wstring::npos) {
            AfxMessageBox(L"Nhập tên quỹ.", MB_ICONINFORMATION);
            m_edit.SetFocus();
            return;
        }
        m_saving = m_kind.GetCurSel() == 1;
        CDialog::OnOK();
    }

private:
    CEdit        m_edit;
    CComboBox    m_kind;
    std::wstring m_name;
    bool         m_saving = false;
};

// ---------------------------------------------------------------------------
// Quản lý các khoản chi tiêu (thêm / đổi tên / xóa / sắp xếp); thay đổi được lưu ngay
// ---------------------------------------------------------------------------
class CItemsDlg : public CFormDlg {
public:
    CItemsDlg(CWnd* owner, BudgetRepository& repo) : CFormDlg(owner), m_repo(repo) {}
    INT_PTR Run() { return RunTemplate(*this, L"Các khoản quỹ", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        m_ex = m_lx;
        const int listW = S(300), btnW = S(110);
        m_ew = listW + S(10) + btnW;
        {
            auto s = std::make_unique<CStatic>();
            s->Create(L"Các khoản quỹ dùng để chia tiền mỗi tháng. Khi ghi một khoản chi bên Thu-Chi, bạn chọn quỹ trong danh sách này.",
                      WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 2), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH * 2 + S(6);
        }
        m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_BORDER | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, CRect(m_lx, m_y, m_lx + listW, m_y + S(260)), this, IDC_BG_ITEMLIST);
        m_list.SetFont(&m_font);
        int by = m_y;
        auto btn = [&](CButton& b, UINT id, const wchar_t* t) {
            b.Create(t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(m_lx + listW + S(10), by, m_lx + listW + S(10) + btnW, by + S(30)), this, id);
            b.SetFont(&m_font);
            by += S(36);
        };
        btn(m_add, IDC_BG_ITEM_ADD, L"+ Thêm...");
        btn(m_rename, IDC_BG_ITEM_RENAME, L"Sửa...");
        btn(m_del, IDC_BG_ITEM_DEL, L"Xóa");
        btn(m_up, IDC_BG_ITEM_UP, L"Lên");
        btn(m_down, IDC_BG_ITEM_DOWN, L"Xuống");
        m_y += S(260) + m_gap;
        EndForm();
        m_ok.SetWindowTextW(L"Đóng");
        m_cancel.ShowWindow(SW_HIDE);
        Fill(0);
        return TRUE;
    }

    void Fill(int64_t keepId)
    {
        m_items = m_repo.Items();
        m_list.ResetContent();
        int sel = m_items.empty() ? -1 : 0;
        for (size_t i = 0; i < m_items.size(); ++i) {
            m_list.AddString((m_items[i].name + (m_items[i].saving ? L"   [Tiết kiệm]" : L"   [Chi tiêu]")).c_str());
            if (m_items[i].id == keepId)
                sel = static_cast<int>(i);
        }
        if (sel >= 0)
            m_list.SetCurSel(sel);
    }
    int64_t Current() const
    {
        const int s = m_list.GetCurSel();
        return s >= 0 && s < static_cast<int>(m_items.size()) ? m_items[static_cast<size_t>(s)].id : 0;
    }
    template <class Fn>
    void Run(const wchar_t* what, Fn fn)
    {
        try {
            fn();
        } catch (const std::exception& ex) {
            AfxMessageBox((std::wstring(L"Không thể ") + what + L".\n\n" + one::WhatW(ex)).c_str(), MB_ICONWARNING);
        }
    }

    afx_msg void OnAdd()
    {
        CNameDlg d(this, L"", false);
        if (d.Run(L"Thêm khoản quỹ") != IDOK)
            return;
        int64_t id = 0;
        Run(L"thêm khoản", [&] { Item it; it.name = d.Name(); it.saving = d.Saving(); id = m_repo.SaveItem(it); });
        Fill(id);
    }
    afx_msg void OnRename()
    {
        const int64_t id = Current();
        if (!id)
            return;
        std::wstring cur;
        bool curSaving = false;
        for (const auto& i : m_items)
            if (i.id == id) {
                cur = i.name;
                curSaving = i.saving;
            }
        CNameDlg d(this, cur, curSaving);
        if (d.Run(L"Sửa quỹ") != IDOK)
            return;
        Run(L"sửa quỹ", [&] { Item it; it.id = id; it.name = d.Name(); it.saving = d.Saving(); m_repo.SaveItem(it); });
        Fill(id);
    }
    afx_msg void OnDel()
    {
        const int64_t id = Current();
        if (!id)
            return;
        std::wstring cur;
        for (const auto& i : m_items)
            if (i.id == id)
                cur = i.name;
        if (AfxMessageBox((L"Xóa quỹ \"" + cur + L"\"?\nSố tiền đã chia cho quỹ này ở mọi tháng cũng bị xóa. Các khoản chi đã ghi bên Thu-Chi vẫn còn.").c_str(),
                          MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
        Run(L"xóa khoản", [&] { m_repo.DeleteItem(id); });
        Fill(0);
    }
    afx_msg void OnUp()
    {
        const int64_t id = Current();
        if (id) {
            Run(L"sắp xếp", [&] { m_repo.MoveItem(id, -1); });
            Fill(id);
        }
    }
    afx_msg void OnDown()
    {
        const int64_t id = Current();
        if (id) {
            Run(L"sắp xếp", [&] { m_repo.MoveItem(id, 1); });
            Fill(id);
        }
    }
    afx_msg void OnDblClk() { OnRename(); }
    void OnOK() override { CDialog::OnOK(); }
    void OnCancel() override { CDialog::OnOK(); }
    DECLARE_MESSAGE_MAP()

private:
    BudgetRepository& m_repo;
    std::vector<Item> m_items;
    CListBox          m_list;
    CButton           m_add, m_rename, m_del, m_up, m_down;
};

BEGIN_MESSAGE_MAP(CItemsDlg, CDialog)
    ON_BN_CLICKED(IDC_BG_ITEM_ADD, &CItemsDlg::OnAdd)
    ON_BN_CLICKED(IDC_BG_ITEM_RENAME, &CItemsDlg::OnRename)
    ON_BN_CLICKED(IDC_BG_ITEM_DEL, &CItemsDlg::OnDel)
    ON_BN_CLICKED(IDC_BG_ITEM_UP, &CItemsDlg::OnUp)
    ON_BN_CLICKED(IDC_BG_ITEM_DOWN, &CItemsDlg::OnDown)
    ON_LBN_DBLCLK(IDC_BG_ITEMLIST, &CItemsDlg::OnDblClk)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
// Làm lại từ đầu
// ---------------------------------------------------------------------------
class CResetDlg : public CFormDlg {
public:
    explicit CResetDlg(CWnd* owner) : CFormDlg(owner) {}
    int64_t Amount() const { return m_amount; }
    INT_PTR Run() { return RunTemplate(*this, L"Làm lại chia tiêu dùng", m_owner); }

protected:
    BOOL OnInitDialog() override
    {
        CDialog::OnInitDialog();
        BeginForm();
        {
            auto s = std::make_unique<CStatic>();
            s->Create(L"Xóa toàn bộ thông tin chia của các tháng trước và của tháng này.\nChi tiêu đã ghi trong Thu-Chi được giữ nguyên, nhưng chỉ tính từ hôm nay.\nNhập số tiền tháng này còn lại (chưa chia).",
                      WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(m_lx, m_y, m_ex + m_ew, m_y + m_rowH * 3), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
            m_y += m_rowH * 3 + m_gap;
        }
        Label(L"Còn lại tháng này:");
        Edit(m_edit, IDC_BG_AMOUNT);
        one::AttachMoneyFormat(m_edit.GetSafeHwnd());
        Next();
        EndForm();
        m_edit.SetCueBanner(L"vd: 8164000, 8,164tr");
        m_edit.SetFocus();
        return FALSE;
    }
    void OnOK() override
    {
        auto v = one::ParseMoney(GetText(m_edit));
        if (!v || *v < 0) {
            AfxMessageBox(L"Số tiền chưa đúng. Ví dụ: 8164000.", MB_ICONINFORMATION);
            m_edit.SetFocus();
            return;
        }
        m_amount = *v;
        CDialog::OnOK();
    }

private:
    CEdit   m_edit;
    int64_t m_amount = 0;
};

std::wstring MonthTitle(const one::Date& m)
{
    return L"Tháng " + std::to_wstring(m.m) + L"/" + std::to_wstring(m.y);
}

std::wstring StatusText(const LimitRow& r)
{
    switch (r.level) {
    case Level::Over: return L"Đã vượt " + one::FormatMoney(-r.remaining);
    case Level::Warn: return L"Gần chạm hạn mức";
    default:          return L"Ổn";
    }
}

} // namespace

// ===========================================================================
// Trang thống kê
// ===========================================================================
BEGIN_MESSAGE_MAP(CBudgetStatsPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_VSCROLL()
    ON_WM_MOUSEWHEEL()
END_MESSAGE_MAP()

BOOL CBudgetStatsPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!CWnd::Create(cls, L"", WS_CHILD | WS_VSCROLL, CRect(), parent, id))
        return FALSE;
    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_body.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 85 / 100;
    m_small.CreateFontIndirectW(&lf);
    lf = ncm.lfMessageFont;
    lf.lfWeight = FW_SEMIBOLD;
    m_bold.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    m_big.CreateFontIndirectW(&lf);
    return TRUE;
}

void CBudgetStatsPanel::SetData(Data d)
{
    m_data = std::move(d);
    UpdateScroll();
    Invalidate();
}

int CBudgetStatsPanel::Draw(CDC& dc, int width, bool measure)
{
    const COLORREF kText = RGB(32, 33, 36), kMuted = RGB(95, 99, 104), kBlue = RGB(2, 119, 189), kOrange = RGB(240, 150, 0), kRed = RGB(217, 48, 37), kGreen = RGB(30, 142, 62);
    const int left = 14;
    int y = 10 - m_scroll;
    dc.SetBkMode(TRANSPARENT);
    auto text = [&](CFont& f, COLORREF c, const std::wstring& s, int x, int yy, int w = 3000, UINT fmt = DT_LEFT) {
        CFont* old = dc.SelectObject(&f);
        CRect r(x, yy, x + w, yy + 400);
        dc.DrawTextW(s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        if (fmt & DT_RIGHT)
            r = CRect(x, yy, x + w, yy + r.Height());
        if (!measure) {
            dc.SetTextColor(c);
            dc.DrawTextW(s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
        dc.SelectObject(old);
        return r.Height();
    };
    const int lineH = text(m_body, kText, L"Ág", 0, -1000);
    const int smallH = text(m_small, kMuted, L"Ág", 0, -1000);
    const int innerW = (std::max)(300, width - 2 * left);
    const one::Date today = one::Date::Today();

    y += text(m_big, kBlue, L"Thống kê tháng " + std::to_wstring(m_data.month.m) + L"/" + std::to_wstring(m_data.month.y), left, y) + 10;

    // ---- Thẻ số liệu
    struct Kpi {
        std::wstring title, value, sub;
        COLORREF     accent;
    };
    int over = 0, warn = 0;
    for (const auto& r : m_data.rows) {
        if (r.saving)
            continue;
        if (r.allocated > 0 && r.spent >= r.allocated)
            ++over;
        else if (r.allocated > 0 && r.spent * 100 >= r.allocated * r.alertPct)
            ++warn;
    }
    const int dim = one::Date::DaysInMonth(m_data.month.y, m_data.month.m);
    const int elapsed = m_data.current ? (std::max)(1, today.d) : dim;
    const int64_t perDay = m_data.spent / elapsed;
    std::vector<Kpi> kpis;
    kpis.push_back({ L"Đã chi", one::FormatMoney(m_data.spent), L"mọi khoản trong tháng", kOrange });
    kpis.push_back({ L"Đã chia", one::FormatMoney(m_data.allocated), L"vào các khoản quỹ", kBlue });
    {
        const int pct = m_data.allocated > 0 ? static_cast<int>(m_data.spent * 100 / m_data.allocated) : 0;
        kpis.push_back({ L"Đã chi / đã chia", std::to_wstring(pct) + L"%", m_data.allocated > 0 ? L"còn " + one::FormatMoney(m_data.allocated - m_data.spent) : std::wstring(L"chưa chia"), pct >= 100 ? kRed : kGreen });
    }
    kpis.push_back({ L"Chi trung bình mỗi ngày", one::FormatMoney(perDay), std::to_wstring(elapsed) + L" ngày đã tính", RGB(128, 134, 139) });
    if (m_data.current && today.d >= 7)
        {
            const int64_t rem = m_data.allocated - perDay * dim;
            kpis.push_back({ L"Dự kiến còn lại cuối tháng", (rem < 0 ? std::wstring(L"−") : std::wstring()) + one::FormatMoney(std::llabs(rem)), L"nếu giữ nhịp chi hiện tại", rem < 0 ? kRed : kGreen });
        }
    else if (m_data.current)
        kpis.push_back({ L"Dự kiến còn lại cuối tháng", L"chưa đủ dữ liệu", L"ước tính từ ngày thứ 7 của tháng", RGB(128, 134, 139) });
    kpis.push_back({ L"Quỹ vượt / gần ngưỡng", std::to_wstring(over) + L" / " + std::to_wstring(warn), L"trong các quỹ chi tiêu", over > 0 ? kRed : (warn > 0 ? kOrange : kGreen) });
    const int gap = 12, cardH = lineH * 3 + 26;
    const int perRow = (std::max)(1, (innerW + gap) / (200 + gap));
    const int cardW = (std::min)(250, (innerW - (perRow - 1) * gap) / perRow);
    for (size_t i = 0; i < kpis.size(); ++i) {
        const int col = static_cast<int>(i) % perRow, row = static_cast<int>(i) / perRow;
        const int x = left + col * (cardW + gap), yy = y + row * (cardH + gap);
        if (!measure) {
            dc.FillSolidRect(x, yy, cardW, cardH, RGB(246, 248, 250));
            dc.FillSolidRect(x, yy, 4, cardH, kpis[i].accent);
        }
        text(m_small, kMuted, kpis[i].title, x + 14, yy + 8, cardW - 20);
        text(m_bold, kText, kpis[i].value, x + 14, yy + 10 + smallH, cardW - 20);
        text(m_small, kMuted, kpis[i].sub, x + 14, yy + cardH - smallH - 8, cardW - 20);
    }
    y += ((static_cast<int>(kpis.size()) + perRow - 1) / perRow) * (cardH + gap) + 8;

    // ---- Từng quỹ: được chia (nền xám) và đã chi (màu theo mức)
    y += text(m_bold, kText, L"Từng quỹ: đã chi so với được chia", left, y) + 8;
    std::vector<Row> rows;
    for (const auto& r : m_data.rows)
        if (!r.saving && r.allocated > 0)
            rows.push_back(r);
    if (rows.empty()) {
        y += text(m_body, kMuted, L"Chưa chia quỹ chi tiêu nào trong tháng này.", left, y) + 14;
    } else {
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.allocated > b.allocated; });
        if (rows.size() > 14)
            rows.resize(14);
        const int labelW = (std::min)(200, innerW / 3), valueW = 190;
        const int barMax = (std::max)(80, innerW - labelW - valueW - 16);
        int64_t top = 1;
        for (const auto& r : rows)
            top = (std::max)(top, (std::max)(r.allocated, r.spent));
        for (const auto& r : rows) {
            text(m_body, kText, r.name, left, y, labelW);
            const int bx = left + labelW + 8;
            const int aw = static_cast<int>(static_cast<double>(barMax) * static_cast<double>(r.allocated) / static_cast<double>(top));
            const int sw = static_cast<int>(static_cast<double>(barMax) * static_cast<double>(r.spent) / static_cast<double>(top));
            const bool isOver = r.spent >= r.allocated;
            const COLORREF col = isOver ? kRed : (r.spent * 100 >= r.allocated * r.alertPct ? kOrange : kGreen);
            if (!measure) {
                dc.FillSolidRect(bx, y + 2, (std::max)(2, aw), lineH - 4, RGB(220, 226, 232));
                dc.FillSolidRect(bx, y + 5, (std::max)(sw > 0 ? 2 : 0, sw), lineH - 10, col);
            }
            const int pct = r.allocated > 0 ? static_cast<int>(r.spent * 100 / r.allocated) : 0;
            text(m_body, isOver ? kRed : kMuted, one::FormatMoneyShort(r.spent) + L" / " + one::FormatMoneyShort(r.allocated) + L"  (" + std::to_wstring(pct) + L"%)", bx + barMax + 8, y, valueW);
            y += lineH + 6;
        }
        y += 12;
    }

    // ---- 6 tháng gần đây
    y += text(m_bold, kText, L"6 tháng gần đây: đã chia và đã chi", left, y) + 8;
    {
        bool any = false;
        int64_t top = 1;
        for (const auto& h : m_data.history) {
            top = (std::max)(top, (std::max)(h.allocated, h.spent));
            if (h.allocated > 0 || h.spent > 0)
                any = true;
        }
        if (!any) {
            y += text(m_body, kMuted, L"Chưa có dữ liệu các tháng trước.", left, y) + 14;
        } else {
            const int n = static_cast<int>(m_data.history.size());
            const int chartH = 160, colGap = 6, groupGap = 22;
            const int groupW = (std::max)(44, (innerW - (n - 1) * groupGap) / (std::max)(1, n));
            const int colW = (groupW - colGap) / 2;
            for (int i = 0; i < n; ++i) {
                const auto& h = m_data.history[static_cast<size_t>(i)];
                const int gx = left + i * (groupW + groupGap);
                const int ha = static_cast<int>(static_cast<double>(chartH) * static_cast<double>(h.allocated) / static_cast<double>(top));
                const int hs = static_cast<int>(static_cast<double>(chartH) * static_cast<double>(h.spent) / static_cast<double>(top));
                if (!measure) {
                    dc.FillSolidRect(gx, y + chartH - ha, colW, ha, RGB(150, 190, 225));
                    dc.FillSolidRect(gx + colW + colGap, y + chartH - hs, colW, hs, h.spent > h.allocated && h.allocated > 0 ? kRed : kOrange);
                }
                if (h.allocated > 0)
                    text(m_small, kMuted, one::FormatMoneyShort(h.allocated), gx - 8, y + chartH - ha - smallH - 2, colW + 16, DT_CENTER);
                if (h.spent > 0)
                    text(m_small, kMuted, one::FormatMoneyShort(h.spent), gx + colW + colGap - 8, y + chartH - hs - smallH - 2, colW + 16, DT_CENTER);
                wchar_t b[16];
                swprintf_s(b, L"%02d/%02d", h.month.m, h.month.y % 100);
                text(m_small, kText, b, gx, y + chartH + 4, groupW, DT_CENTER);
            }
            y += chartH + smallH + 14;
            if (!measure) {
                dc.FillSolidRect(left, y + 3, 12, 12, RGB(150, 190, 225));
            }
            text(m_small, kMuted, L"Đã chia", left + 18, y, 80);
            if (!measure)
                dc.FillSolidRect(left + 100, y + 3, 12, 12, kOrange);
            text(m_small, kMuted, L"Đã chi", left + 118, y, 80);
            y += smallH + 10;
        }
    }
    return y + m_scroll + 16;
}

void CBudgetStatsPanel::UpdateScroll()
{
    if (!GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    m_height = Draw(dc, rc.Width(), true);
    m_scroll = (std::max)(0, (std::min)(m_scroll, m_height - rc.Height()));
    SCROLLINFO si{ sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, (std::max)(0, m_height), static_cast<UINT>(rc.Height()), m_scroll };
    SetScrollInfo(SB_VERT, &si, TRUE);
}

void CBudgetStatsPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    Draw(dc, rc.Width(), false);
}

void CBudgetStatsPanel::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    UpdateScroll();
    Invalidate();
}

void CBudgetStatsPanel::OnVScroll(UINT nSBCode, UINT nPos, CScrollBar*)
{
    CRect rc;
    GetClientRect(&rc);
    int pos = m_scroll;
    switch (nSBCode) {
    case SB_LINEUP: pos -= 30; break;
    case SB_LINEDOWN: pos += 30; break;
    case SB_PAGEUP: pos -= rc.Height(); break;
    case SB_PAGEDOWN: pos += rc.Height(); break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: pos = static_cast<int>(nPos); break;
    default: break;
    }
    pos = (std::max)(0, (std::min)(pos, m_height - rc.Height()));
    if (pos != m_scroll) {
        m_scroll = pos;
        SetScrollPos(SB_VERT, pos);
        Invalidate();
    }
}

BOOL CBudgetStatsPanel::OnMouseWheel(UINT, short zDelta, CPoint)
{
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    OnVScroll(zDelta > 0 ? SB_LINEUP : SB_LINEDOWN, 0, nullptr);
    return TRUE;
}

BEGIN_MESSAGE_MAP(CBudgetView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DEFERRED_REFRESH, &CBudgetView::OnDeferredRefresh)
    ON_COMMAND(ID_BG_ADD, &CBudgetView::OnAdd)
    ON_COMMAND(ID_BG_EDIT, &CBudgetView::OnEdit)
    ON_COMMAND(ID_BG_DELETE, &CBudgetView::OnDelete)
    ON_COMMAND(ID_BG_PREV, &CBudgetView::OnPrev)
    ON_COMMAND(ID_BG_NEXT, &CBudgetView::OnNext)
    ON_COMMAND(ID_BG_THIS, &CBudgetView::OnThisMonth)
    ON_COMMAND(ID_BG_SPLIT, &CBudgetView::OnSplit)
    ON_COMMAND(ID_BG_RESET, &CBudgetView::OnReset)
    ON_COMMAND(ID_BG_ITEMS, &CBudgetView::OnItems)
    ON_COMMAND(IDC_BG_PAGE_TABLE, &CBudgetView::OnPageTable)
    ON_COMMAND(IDC_BG_PAGE_STATS, &CBudgetView::OnPageStats)
    ON_NOTIFY(NM_DBLCLK, IDC_BG_LIST, &CBudgetView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_BG_LIST, &CBudgetView::OnListCustomDraw)
END_MESSAGE_MAP()

CBudgetView::CBudgetView(BudgetRepository& repo) : m_repo(repo), m_month(one::Date::Today().FirstOfMonth())
{
}

CBudgetView::~CBudgetView()
{
    m_sub.Reset();
    m_subFin.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CBudgetView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CBudgetView::CreateView(CWnd* parent, const one::ViewRequest&)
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

    auto label = [&](CStatic& s, const wchar_t* t, UINT id, CFont* f, DWORD extra = 0) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | extra, CRect(), this, id);
        s.SetFont(f);
    };
    AddButton(IDC_BG_PAGE_TABLE, L"Bảng chia", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    AddButton(IDC_BG_PAGE_STATS, L"Thống kê", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_BG_ITEMS, L"Thêm khoản quỹ...", BS_DEFPUSHBUTTON);
    AddButton(ID_BG_SPLIT, L"Chia quỹ");
    AddButton(ID_BG_EDIT, L"Sửa...");
    AddButton(ID_BG_DELETE, L"Xóa");
    AddButton(ID_BG_PREV, L"◀");
    label(m_monthLabel, L"", IDC_BG_MONTH, &m_bold, SS_CENTER);
    AddButton(ID_BG_NEXT, L"▶");
    AddButton(ID_BG_THIS, L"Tháng này");
    label(m_summary, L"", IDC_BG_SUMMARY, &m_bold);
    label(m_summary2, L"", IDC_BG_SUMMARY + 100, &m_font);
    label(m_summary3, L"", IDC_BG_SUMMARY + 102, &m_bold);
    label(m_uncappedTitle, L"Chi tiêu chưa được chia trong tháng này", IDC_BG_SUMMARY + 101, &m_bold);

    auto list = [&](CListCtrl& l, UINT id) {
        l.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                 CRect(), this, id);
        l.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        l.SetFont(&m_font);
    };
    list(m_list, IDC_BG_LIST);
    m_list.InsertColumn(0, L"Hạng mục", LVCFMT_LEFT, 200);
    m_list.InsertColumn(1, L"Được chia", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(2, L"Đã chi", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(3, L"Còn lại", LVCFMT_RIGHT, 120);
    m_list.InsertColumn(4, L"Tiến độ", LVCFMT_LEFT, 240);
    m_list.InsertColumn(5, L"Dự kiến còn lại cuối tháng", LVCFMT_RIGHT, 170);
    m_list.InsertColumn(6, L"Trạng thái", LVCFMT_LEFT, 170);
    list(m_uncapped, IDC_BG_UNCAPPED);
    m_uncapped.InsertColumn(0, L"Hạng mục", LVCFMT_LEFT, 240);
    m_uncapped.InsertColumn(1, L"Đã chi", LVCFMT_RIGHT, 130);
    m_uncapped.InsertColumn(2, L"% tổng chi", LVCFMT_RIGHT, 100);

    m_stats.Create(this, IDC_BG_STATS);
    SetPage(0);
    m_sub = m_repo.Core().Events().Subscribe("budget.changed", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    m_subFin = m_repo.Core().Events().Subscribe("finance.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);
    });
    return TRUE;
}

LRESULT CBudgetView::OnDeferredRefresh(WPARAM, LPARAM)
{
    Refresh();
    return 0;
}

void CBudgetView::Layout()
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
    y += lineH + 6;
    place(m_summary3, kPad, y, rc.Width() - 2 * kPad, lineH + 6);
    y += lineH + 10;

    int x = kPad;
    for (UINT id : { IDC_BG_PAGE_TABLE, IDC_BG_PAGE_STATS, ID_BG_ITEMS, ID_BG_SPLIT, ID_BG_EDIT, ID_BG_DELETE }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int bw = txtW(t) + 28;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 4;
    }
    x += 24;
    GetDlgItem(ID_BG_PREV)->MoveWindow(x, y, btnH + 10, btnH);
    x += btnH + 14;
    place(m_monthLabel, x, y, txtW(L"Tháng 12/2026") + 24, btnH);
    x += txtW(L"Tháng 12/2026") + 28;
    GetDlgItem(ID_BG_NEXT)->MoveWindow(x, y, btnH + 10, btnH);
    x += btnH + 14;
    GetDlgItem(ID_BG_THIS)->MoveWindow(x, y, txtW(L"Tháng này") + 28, btnH);
    y += btnH + 8;

    place(m_stats, kPad, y, rc.Width() - 2 * kPad, rc.bottom - kPad - y);
    const int remain = rc.bottom - kPad - y;
    const int topH = (std::max)(120, remain * 60 / 100);
    place(m_list, kPad, y, rc.Width() - 2 * kPad, topH);
    y += topH + 8;
    place(m_uncappedTitle, kPad, y, rc.Width() - 2 * kPad, lineH + 6);
    y += lineH + 10;
    place(m_uncapped, kPad, y, (std::min)(520, static_cast<int>(rc.Width()) - 2 * kPad), rc.bottom - kPad - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CBudgetView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

int64_t CBudgetView::SelectedId()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel < 0 ? 0 : static_cast<int64_t>(m_list.GetItemData(sel));
}

void CBudgetView::Refresh()
{
    if (!m_list.GetSafeHwnd())
        return;
    m_repo.Core().Ui().RunGuarded(L"tải ngân sách", [&] {
        const int64_t keep = SelectedId();
        m_ov = m_repo.Compute(m_month);
        m_monthLabel.SetWindowTextW(MonthTitle(m_month).c_str());

        m_list.SetRedraw(FALSE);
        m_list.DeleteAllItems();
        int row = 0;
        for (const auto& r : m_ov.rows) {
            m_list.InsertItem(row, r.name.c_str());
            m_list.SetItemData(row, static_cast<DWORD_PTR>(r.limit.id));
            m_list.SetItemText(row, 1, one::FormatMoney(r.limit.amount).c_str());
            m_list.SetItemText(row, 2, one::FormatMoney(r.spent).c_str());
            m_list.SetItemText(row, 3, ((r.remaining < 0 ? L"−" : L"") + one::FormatMoney(std::llabs(r.remaining))).c_str());
            m_list.SetItemText(row, 4, r.saving ? L"" : (std::to_wstring(r.percent) + L"%").c_str());   // quỹ tiết kiệm không có thanh tiến độ
            {
                // Dự kiến cuối tháng = phần CÒN LẠI sau khi tiêu theo nhịp hiện tại (âm = dự kiến vượt)
                std::wstring fc;
                if (!r.saving && r.projected > 0) {
                    const int64_t rem = r.limit.amount - r.projected;
                    fc = (rem < 0 ? L"−" : L"") + one::FormatMoney(std::llabs(rem));
                }
                m_list.SetItemText(row, 5, fc.c_str());
            }
            m_list.SetItemText(row, 6, r.saving ? L"Tiết kiệm" : StatusText(r).c_str());
            if (r.limit.id == keep)
                m_list.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ++row;
        }
        if (keep == 0 && row > 0)
            m_list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.SetRedraw(TRUE);

        std::wstring s1 = L"Đã chi trong tháng: " + one::FormatMoney(m_ov.totalSpent);
        if (const LimitRow* t = m_ov.TotalRow())
            s1 += L"   ·   Tổng cả tháng được chia: " + one::FormatMoney(t->limit.amount) + (t->remaining >= 0 ? L" (còn " : L" (vượt ") +
                  one::FormatMoney(std::llabs(t->remaining)) + L")";
        m_summary.SetWindowTextW(s1.c_str());
        std::wstring s2;
        if (m_ov.financeMissing) {
            s2 = L"Module Tài chính chưa bật hoặc chưa có dữ liệu: bật Tài chính để ngân sách lấy số liệu chi tiêu.";
        } else if (m_ov.rows.empty()) {
            s2 = L"Tháng này chưa chia ngân sách. Bấm \"Chia quỹ\" để chia lương hoặc ví chính cho từng khoản.";
        } else {
            if (m_ov.overCount)
                s2 += std::to_wstring(m_ov.overCount) + L" hạng mục đã vượt hạn mức";
            if (m_ov.warnCount)
                s2 += (s2.empty() ? L"" : L"  ·  ") + std::to_wstring(m_ov.warnCount) + L" hạng mục gần chạm hạn mức";
            if (s2.empty())
                s2 = L"Mọi hạng mục đều trong hạn mức";
            if (m_ov.daysLeft > 0)
                s2 += L"  ·  Còn " + std::to_wstring(m_ov.daysLeft) + L" ngày nữa hết tháng";
        }
        m_summary2.SetWindowTextW(s2.c_str());
        const bool locked = MonthKey(m_month) != MonthKey(one::Date::Today());   // chỉ tháng hiện tại mới chia / sửa được
        const bool future = MonthKey(m_month) > MonthKey(one::Date::Today());
        if (locked) {
            int64_t alloc = 0, spent = 0;
            for (const auto& r : m_ov.rows)
                if (!r.total() && !r.saving) {
                    alloc += r.limit.amount;
                    spent += r.spent;
                }
            const int64_t diff = alloc - spent;
            m_summary3.SetWindowTextW((std::wstring(future ? L"🔒 Tháng chưa đến: chỉ chia quỹ cho tháng hiện tại" : L"🔒 Tháng đã khóa, số liệu không sửa được") + L"  ·  Đã chia: " + one::FormatMoney(alloc) + L"  ·  Đã chi: " + one::FormatMoney(spent) + L"  ·  " +
                                       (diff >= 0 ? L"Dư đã chuyển về Chờ chia: " : L"Vượt đã trừ khỏi Chờ chia: ") + one::FormatMoney(std::llabs(diff))).c_str());
        } else {
            std::wstring t = L"Chờ chia: " + one::FormatMoney(m_ov.pending) + L"  ·  Ví chính (tổng quỹ chi tiêu): " + one::FormatMoney(m_ov.remainingSum) +
                             L"  ·  Tiết kiệm (sang module Tiết kiệm): " + one::FormatMoney(m_ov.savingTotal) + L"  ·  Tổng tiền đang có: " + one::FormatMoney(m_ov.cash);
            if (m_ov.allocated > 0)
                t += L"  ·  Đã chia: " + one::FormatMoney(m_ov.allocated) + L"  ·  Đã chi: " + one::FormatMoney(m_ov.totalSpent);
            else
                t += L"  ·  Tháng này chưa chia";
            m_summary3.SetWindowTextW(t.c_str());
        }
        for (UINT id : { ID_BG_SPLIT, ID_BG_EDIT, ID_BG_DELETE })
            GetDlgItem(id)->EnableWindow(!locked);   // tháng trước khóa: không chia lại, sửa, xóa
        m_uncapped.SetRedraw(FALSE);
        m_uncapped.DeleteAllItems();
        int ur = 0;
        for (const auto& u : m_ov.uncapped) {
            m_uncapped.InsertItem(ur, u.name.c_str());
            m_uncapped.SetItemText(ur, 1, one::FormatMoney(u.spent).c_str());
            const int pct = m_ov.totalSpent > 0 ? static_cast<int>(u.spent * 100 / m_ov.totalSpent) : 0;
            m_uncapped.SetItemText(ur, 2, (std::to_wstring(pct) + L"%").c_str());
            ++ur;
        }
        m_uncapped.SetRedraw(TRUE);

        CBudgetStatsPanel::Data sd;
        sd.month = m_month;
        sd.current = MonthKey(m_month) == MonthKey(one::Date::Today());
        sd.daysLeft = m_ov.daysLeft;
        sd.spent = m_ov.totalSpent;
        sd.allocated = m_ov.allocated;
        for (const auto& r : m_ov.rows)
            if (!r.total()) {
                CBudgetStatsPanel::Row sr;
                sr.name = r.name;
                sr.allocated = r.limit.amount;
                sr.spent = r.spent;
                sr.alertPct = r.limit.alertPct;
                sr.saving = r.saving;
                sd.rows.push_back(std::move(sr));
            }
        sd.history = m_repo.History(m_month, 6);
        m_stats.SetData(std::move(sd));
    });
    Invalidate(FALSE);
}

void CBudgetView::OnPrev()
{
    m_month = m_month.AddMonths(-1);
    Refresh();
}

void CBudgetView::OnNext()
{
    m_month = m_month.AddMonths(1);
    Refresh();
}

void CBudgetView::OnThisMonth()
{
    m_month = one::Date::Today().FirstOfMonth();
    Refresh();
}

void CBudgetView::OnSplit()
{
    if (m_repo.Sources(m_month).empty()) {
        AfxMessageBox(L"Chưa có ví hoặc nguồn lương nào trong module Tài chính.\nTạo ví và nguồn thu lương trong Tài chính trước, rồi quay lại chia vào ngân sách.", MB_ICONINFORMATION);
        return;
    }
    if (m_repo.Categories().empty()) {
        AfxMessageBox(L"Chưa có khoản quỹ nào để chia.\nBấm \"Thêm khoản quỹ...\" để thêm (Tiền trọ, Tiền ăn, Xăng xe...), rồi chia.", MB_ICONINFORMATION);
        return;
    }
    CSplitDlg dlg(this, m_repo, m_month);
    if (dlg.Run() != IDOK)
        return;
    const std::wstring key = dlg.SourceKey(), surplus = dlg.SurplusUid();
    const int64_t pool = dlg.Pool();
    const auto amounts = dlg.Amounts();
    m_repo.Core().Ui().RunGuarded(L"chia vào ngân sách", [&] { m_repo.SaveAllocation(MonthKey(m_month), key, pool, amounts, surplus); });
}

void CBudgetView::SetPage(int page)
{
    m_page = page;
    static_cast<CButton*>(GetDlgItem(IDC_BG_PAGE_TABLE))->SetCheck(page == 0 ? BST_CHECKED : BST_UNCHECKED);
    static_cast<CButton*>(GetDlgItem(IDC_BG_PAGE_STATS))->SetCheck(page == 1 ? BST_CHECKED : BST_UNCHECKED);
    m_list.ShowWindow(page == 0 ? SW_SHOW : SW_HIDE);
    m_uncapped.ShowWindow(page == 0 ? SW_SHOW : SW_HIDE);
    m_uncappedTitle.ShowWindow(page == 0 ? SW_SHOW : SW_HIDE);
    m_stats.ShowWindow(page == 1 ? SW_SHOW : SW_HIDE);
    Layout();
    Refresh();
}

void CBudgetView::OnPageTable() { SetPage(0); }
void CBudgetView::OnPageStats() { SetPage(1); }

void CBudgetView::OnItems()
{
    CItemsDlg dlg(this, m_repo);
    dlg.Run();
    Refresh();
}

void CBudgetView::OnReset()
{
    CResetDlg dlg(this);
    if (dlg.Run() != IDOK)
        return;
    const int64_t pool = dlg.Amount();
    if (AfxMessageBox((L"Xóa hết thông tin chia của các tháng trước và tháng này, đặt tháng này còn " + one::FormatMoney(pool) + L" và chưa chia?\nViệc này không thể hoàn tác.").c_str(),
                      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_month = one::Date::Today().FirstOfMonth();
    m_repo.Core().Ui().RunGuarded(L"làm lại chia tiêu dùng", [&] { m_repo.ResetFresh(MonthKey(m_month), pool); });
}

void CBudgetView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    OnEdit();
}

void CBudgetView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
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
        const int i = static_cast<int>(cd->nmcd.dwItemSpec);
        if (i < 0 || i >= static_cast<int>(m_ov.rows.size()))
            break;
        const LimitRow& r = m_ov.rows[static_cast<size_t>(i)];
        if (cd->iSubItem == 4) {   // thanh tiến độ vẽ tay
            CRect cell;
            m_list.GetSubItemRect(i, 4, LVIR_BOUNDS, cell);
            CDC* dc = CDC::FromHandle(cd->nmcd.hdc);
            const bool selected = (m_list.GetItemState(i, LVIS_SELECTED) & LVIS_SELECTED) != 0;
            dc->FillSolidRect(cell, selected ? RGB(226, 236, 252) : ::GetSysColor(COLOR_WINDOW));
            if (r.saving) {   // quỹ tiết kiệm: không vẽ thanh tiến độ
                *pResult = CDRF_SKIPDEFAULT;
                break;
            }
            CRect bar = cell;
            bar.DeflateRect(8, (cell.Height() - 12) / 2);
            bar.right -= 52;
            if (bar.Width() > 10) {
                dc->FillSolidRect(bar, RGB(232, 234, 237));
                CRect fill = bar;
                const double ratio = (std::min)(1.0, r.percent / 100.0);
                fill.right = fill.left + static_cast<int>(bar.Width() * ratio);
                dc->FillSolidRect(fill, LevelColor(r.level));
                const int mark = bar.left + bar.Width() * r.limit.alertPct / 100;   // vạch đánh dấu ngưỡng nhắc
                dc->FillSolidRect(mark, bar.top - 2, 1, bar.Height() + 4, RGB(120, 124, 130));
            }
            dc->SetBkMode(TRANSPARENT);
            dc->SetTextColor(LevelColor(r.level));
            CFont* old = dc->SelectObject(&m_bold);
            CRect tr = cell;
            tr.left = bar.right + 6;
            tr.right -= 4;
            const std::wstring pct = std::to_wstring(r.percent) + L"%";
            dc->DrawTextW(pct.c_str(), static_cast<int>(pct.size()), tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            dc->SelectObject(old);
            *pResult = CDRF_SKIPDEFAULT;
            break;
        }
        if (cd->iSubItem == 2 || cd->iSubItem == 6)
            cd->clrText = LevelColor(r.level);
        else if (cd->iSubItem == 3 && r.remaining < 0)
            cd->clrText = kOver;
        else if (cd->iSubItem == 5 && r.projected > r.limit.amount)
            cd->clrText = kOver;   // dự kiến còn lại âm
        else
            cd->clrText = kText;
        break;
    }
    default:
        break;
    }
}

void CBudgetView::OnAdd()
{
    Limit l;
    l.alertPct = 80;
    l.month = MonthKey(m_month);
    CLimitDlg dlg(this, m_repo, l);
    if (dlg.Run() != IDOK)
        return;
    Limit nl = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"đặt hạn mức", [&] { m_repo.Save(nl); });
}

void CBudgetView::OnEdit()
{
    const int64_t id = SelectedId();
    if (id == 0 && m_list.GetNextItem(-1, LVNI_SELECTED) >= 0) {
        AfxMessageBox(L"Đây là dòng mặc định: tổng chi tiêu cả tháng, tự tính từ tất cả các khoản. Không sửa trực tiếp được.", MB_ICONINFORMATION);
        return;
    }
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    CLimitDlg dlg(this, m_repo, *row);
    if (dlg.Run() != IDOK)
        return;
    Limit nl = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"lưu hạn mức", [&] { m_repo.Save(nl); });
}

void CBudgetView::OnDelete()
{
    const int64_t id = SelectedId();
    if (id == 0 && m_list.GetNextItem(-1, LVNI_SELECTED) >= 0) {
        AfxMessageBox(L"Đây là dòng mặc định: tổng chi tiêu cả tháng, tự tính từ tất cả các khoản. Không xóa được.", MB_ICONINFORMATION);
        return;
    }
    auto row = id ? m_repo.Get(id) : std::nullopt;
    if (!row)
        return;
    const std::wstring q = L"Xóa hạn mức \"" + m_repo.NameOf(row->itemUid) + L" · " + one::FormatMoney(row->amount) +
                           L"\"?\nChi tiêu đã ghi trong Tài chính không bị ảnh hưởng.";
    if (AfxMessageBox(q.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa hạn mức", [&] { m_repo.Delete(id); });
}

BOOL CBudgetView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && ::GetFocus() == m_list.GetSafeHwnd()) {
        OnDelete();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CBudgetView::OnPaint()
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
    const wchar_t* title = L"🎯  Chia tiêu dùng";
    dc.TextOutW(kPad + 4, y, title, static_cast<int>(wcslen(title)));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const wchar_t* tag = L"Mỗi tháng chia riêng: chia lương / ví chính cho từng khoản, chi tiêu ghi trong Tài chính. Dư thì cộng sang tháng sau, vượt thì trừ vào tháng sau.";
    dc.TextOutW(kPad + 4, y, tag, static_cast<int>(wcslen(tag)));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CBudgetView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd) {
            const UINT id = static_cast<UINT>(pWnd->GetDlgCtrlID());
            if (id == IDC_BG_SUMMARY)
                c = kAccentDark;
            else if (id == IDC_BG_SUMMARY + 100)
                c = kMuted;
            else if (id == IDC_BG_SUMMARY + 102)
                c = m_ov.pending < 0 ? kOver : kAccentDark;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace budget
