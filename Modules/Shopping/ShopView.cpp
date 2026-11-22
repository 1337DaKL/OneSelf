#include "pch.h"
#include "Modules/Shopping/ShopView.h"
#include "Modules/Shopping/ShopRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace shopping {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(190, 80, 30);
const int kPad = 8;
constexpr UINT WM_DEFERRED_REFRESH = WM_APP + 51;

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

COLORREF PriorityColor(int eff)
{
    switch (eff) {
    case 0: return RGB(176, 20, 20);
    case 1: return RGB(214, 110, 0);
    case 3: return RGB(120, 124, 130);
    default: return RGB(26, 100, 200);
    }
}

COLORREF NecessityColor(Necessity n)
{
    switch (n) {
    case Necessity::Need: return RGB(30, 130, 60);
    case Necessity::Want: return RGB(150, 95, 0);
    default: return RGB(26, 100, 200);
    }
}

// Điền combo ưu tiên: 0 Cao, 1 Trung bình, 2 Thấp, 3 "Quan trọng nhất (tự động)".
void FillPriority(CComboBox& c)
{
    c.ResetContent();
    c.AddString(L"Cao");
    c.AddString(L"Trung bình");
    c.AddString(L"Thấp");
    c.AddString(L"Quan trọng nhất (tự động)");
}

void FillNecessity(CComboBox& c)
{
    c.ResetContent();
    c.AddString(L"Cần thiết");
    c.AddString(L"Nên có");
    c.AddString(L"Muốn (không cần)");
}

Necessity NecFromIndex(int i) { return i == 0 ? Necessity::Need : (i == 2 ? Necessity::Want : Necessity::Should); }
int       IndexFromNec(Necessity n) { return n == Necessity::Need ? 0 : (n == Necessity::Want ? 2 : 1); }

// ---------------------------------------------------------------------------
// Hộp thoại sửa một món (dựng trong bộ nhớ, control tạo trong OnInitDialog).
// ---------------------------------------------------------------------------
class CItemDlg : public CDialog {
public:
    CItemDlg(CWnd* owner, ShopRepository& repo, Item item) : CDialog(), m_owner(owner), m_repo(repo), m_item(std::move(item)) {}
    const Item& Result() const { return m_item; }

    INT_PTR Run()
    {
        std::vector<WORD> t;
        auto put = [&](WORD w) { t.push_back(w); };
        auto put32 = [&](DWORD d) { put(LOWORD(d)); put(HIWORD(d)); };
        put32(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_SETFONT | DS_CENTER);
        put32(0);
        put(0);
        put(0); put(0); put(100); put(60);
        put(0); put(0);
        for (const wchar_t* p = m_item.id ? L"Sửa món mua sắm" : L"Thêm món mua sắm"; ; ++p) {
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
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        m_font.CreateFontIndirectW(&lf);
        CClientDC dc(this);
        const int dpi = dc.GetDeviceCaps(LOGPIXELSX);
        auto S = [dpi](int v) { return ::MulDiv(v, dpi, 96); };

        const int lx = S(16), lw = S(120), ex = lx + lw + S(8), ew = S(300), rowH = S(26), gap = S(12);
        int y = S(16);
        auto label = [&](const wchar_t* text) {
            auto s = std::make_unique<CStatic>();
            s->Create(text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(lx, y, lx + lw, y + rowH), this);
            s->SetFont(&m_font);
            m_labels.push_back(std::move(s));
        };
        auto edit = [&](CEdit& e, UINT id, DWORD extra = 0) {
            e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extra, CRect(ex, y, ex + ew, y + rowH), this, id);
            e.SetFont(&m_font);
        };
        auto combo = [&](CComboBox& c, UINT id) {
            c.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(ex, y, ex + ew, y + S(260)), this, id);
            c.SetFont(&m_font);
        };
        label(L"Tên món:");
        edit(m_name, IDC_SH_NAME);
        y += rowH + gap;
        label(L"Danh mục:");
        combo(m_cat, IDC_SH_CATEGORY);
        y += rowH + gap;
        label(L"Số lượng:");
        edit(m_qty, IDC_SH_QTY);
        y += rowH + gap;
        label(L"Mức ưu tiên:");
        combo(m_prio, IDC_SH_PRIORITY);
        y += rowH + gap;
        label(L"Mức cần thiết:");
        combo(m_nec, IDC_SH_NECESSITY);
        y += rowH + gap;
        label(L"Giá dự kiến:");
        edit(m_price, IDC_SH_PRICE);
        y += rowH + gap;
        label(L"Ghi chú:");
        edit(m_note, IDC_SH_NOTE);
        y += rowH + gap;
        m_bought.Create(L"Đã mua", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(ex, y, ex + ew, y + rowH), this, IDC_SH_BOUGHT);
        m_bought.SetFont(&m_font);
        y += rowH + gap + S(6);
        const int bw = S(96), bh = S(32);
        m_ok.Create(L"Lưu", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(ex + ew - 2 * bw - S(8), y, ex + ew - bw - S(8), y + bh), this, IDOK);
        m_cancel.Create(L"Hủy", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(ex + ew - bw, y, ex + ew, y + bh), this, IDCANCEL);
        m_ok.SetFont(&m_font);
        m_cancel.SetFont(&m_font);
        y += bh + S(16);

        FillPriority(m_prio);
        FillNecessity(m_nec);
        m_cats = m_repo.Categories();
        int sel = 0;
        for (size_t i = 0; i < m_cats.size(); ++i) {
            m_cat.AddString(m_cats[i].name.c_str());
            if (m_cats[i].id == m_item.categoryId)
                sel = static_cast<int>(i);
        }
        m_cat.SetCurSel(sel);
        m_name.SetWindowTextW(m_item.name.c_str());
        m_qty.SetWindowTextW(m_item.qty.c_str());
        m_prio.SetCurSel(m_item.priority - 1);
        m_nec.SetCurSel(IndexFromNec(m_item.necessity));
        if (m_item.estPrice)
            m_price.SetWindowTextW(std::to_wstring(*m_item.estPrice).c_str());
        m_note.SetWindowTextW(m_item.note.c_str());
        m_bought.SetCheck(m_item.bought ? BST_CHECKED : BST_UNCHECKED);
        SyncPriority();

        CRect wr(0, 0, ex + ew + S(16), y);
        ::AdjustWindowRectEx(&wr, GetStyle(), FALSE, GetExStyle());
        SetWindowPos(nullptr, 0, 0, wr.Width(), wr.Height(), SWP_NOMOVE | SWP_NOZORDER);
        CenterWindow(m_owner);
        m_name.SetFocus();
        return FALSE;
    }

    void SyncPriority()
    {
        const int ci = m_cat.GetCurSel();
        const bool top = ci >= 0 && ci < static_cast<int>(m_cats.size()) && m_cats[static_cast<size_t>(ci)].autoTop;
        if (top) {
            m_prio.SetCurSel(3);
            m_prio.EnableWindow(FALSE);
        } else {
            if (m_prio.GetCurSel() == 3)
                m_prio.SetCurSel(1);
            m_prio.EnableWindow(TRUE);
        }
    }

    afx_msg void OnCategoryChanged()
    {
        SyncPriority();
        const int ci = m_cat.GetCurSel();
        if (ci >= 0 && ci < static_cast<int>(m_cats.size()) && m_cats[static_cast<size_t>(ci)].autoTop)
            m_nec.SetCurSel(0);   // thức ăn: mặc định "cần thiết"
    }

    void OnOK() override
    {
        Item it = m_item;
        it.name = GetText(m_name);
        const int ci = m_cat.GetCurSel();
        if (ci < 0 || ci >= static_cast<int>(m_cats.size())) {
            AfxMessageBox(L"Chưa chọn danh mục.", MB_ICONINFORMATION);
            return;
        }
        it.categoryId = m_cats[static_cast<size_t>(ci)].id;
        it.qty = GetText(m_qty);
        const int pi = m_prio.GetCurSel();
        it.priority = pi >= 0 && pi <= 2 ? pi + 1 : (m_item.priority >= 1 && m_item.priority <= 3 ? m_item.priority : 2);
        it.necessity = NecFromIndex(m_nec.GetCurSel());
        const std::wstring price = GetText(m_price);
        it.estPrice.reset();
        if (!price.empty()) {
            auto p = one::ParseMoney(price);
            if (!p || *p < 0) {
                AfxMessageBox(L"Giá dự kiến chưa đúng. Ví dụ: 50000, 50k, 1,2tr.", MB_ICONINFORMATION);
                m_price.SetFocus();
                return;
            }
            it.estPrice = *p;
        }
        it.note = GetText(m_note);
        it.bought = m_bought.GetCheck() == BST_CHECKED;
        if (it.name.find_first_not_of(L" \t") == std::wstring::npos) {
            AfxMessageBox(L"Nhập tên món cần mua.", MB_ICONINFORMATION);
            m_name.SetFocus();
            return;
        }
        m_item = it;
        CDialog::OnOK();
    }
    DECLARE_MESSAGE_MAP()

private:
    CWnd*           m_owner;
    ShopRepository& m_repo;
    Item            m_item;
    std::vector<Category> m_cats;
    CFont           m_font;
    CEdit           m_name, m_qty, m_price, m_note;
    CComboBox       m_cat, m_prio, m_nec;
    CButton         m_bought, m_ok, m_cancel;
    std::vector<std::unique_ptr<CStatic>> m_labels;
};

BEGIN_MESSAGE_MAP(CItemDlg, CDialog)
    ON_CBN_SELCHANGE(IDC_SH_CATEGORY, &CItemDlg::OnCategoryChanged)
END_MESSAGE_MAP()

} // namespace

BEGIN_MESSAGE_MAP(CShopView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DEFERRED_REFRESH, &CShopView::OnDeferredRefresh)
    ON_COMMAND(ID_SH_ADD, &CShopView::OnAdd)
    ON_COMMAND(ID_SH_EDIT, &CShopView::OnEdit)
    ON_COMMAND(ID_SH_DELETE, &CShopView::OnDelete)
    ON_COMMAND(ID_SH_TOGGLE, &CShopView::OnToggle)
    ON_COMMAND(ID_SH_CLEAR_BOUGHT, &CShopView::OnClearBought)
    ON_COMMAND(ID_SH_CATEGORIES, &CShopView::OnCategories)
    ON_CBN_SELCHANGE(IDC_SH_F_STATUS, &CShopView::OnFilterChanged)
    ON_CBN_SELCHANGE(IDC_SH_F_CATEGORY, &CShopView::OnFilterChanged)
    ON_CBN_SELCHANGE(IDC_SH_F_NECESSITY, &CShopView::OnFilterChanged)
    ON_CBN_SELCHANGE(IDC_SH_CATEGORY, &CShopView::OnQuickCategory)
    ON_EN_CHANGE(IDC_SH_SEARCH, &CShopView::OnSearchChanged)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_SH_LIST, &CShopView::OnListChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_SH_LIST, &CShopView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_SH_LIST, &CShopView::OnListCustomDraw)
END_MESSAGE_MAP()

CShopView::CShopView(ShopRepository& repo) : m_repo(repo)
{
}

CShopView::~CShopView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CShopView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CShopView::CreateView(CWnd* parent, const one::ViewRequest&)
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

    auto edit = [&](CEdit& e, UINT id, const wchar_t* cue) {
        e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, id);
        e.SetFont(&m_font);
        e.SetCueBanner(cue);
    };
    auto combo = [&](CComboBox& c, UINT id) {
        c.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 260), this, id);
        c.SetFont(&m_font);
    };
    auto label = [&](CStatic& s, const wchar_t* t, UINT id) {
        s.Create(t, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(), this, id);
        s.SetFont(&m_font);
    };
    edit(m_name, IDC_SH_NAME, L"Món cần mua (Enter để thêm)");
    combo(m_cat, IDC_SH_CATEGORY);
    edit(m_qty, IDC_SH_QTY, L"số lượng");
    combo(m_prio, IDC_SH_PRIORITY);
    combo(m_nec, IDC_SH_NECESSITY);
    edit(m_price, IDC_SH_PRICE, L"giá dự kiến");
    AddButton(ID_SH_ADD, L"Thêm", BS_DEFPUSHBUTTON | WS_GROUP);

    label(m_l1, L"Hiển thị:", IDC_SH_LABEL1);
    combo(m_fStatus, IDC_SH_F_STATUS);
    label(m_l2, L"Danh mục:", IDC_SH_LABEL2);
    combo(m_fCat, IDC_SH_F_CATEGORY);
    label(m_l3, L"Cần thiết:", IDC_SH_LABEL3);
    combo(m_fNec, IDC_SH_F_NECESSITY);
    edit(m_search, IDC_SH_SEARCH, L"tìm...");

    AddButton(ID_SH_TOGGLE, L"Đã mua / chưa mua");
    AddButton(ID_SH_EDIT, L"Sửa...");
    AddButton(ID_SH_DELETE, L"Xóa");
    AddButton(ID_SH_CATEGORIES, L"Danh mục...");
    AddButton(ID_SH_CLEAR_BOUGHT, L"Xóa món đã mua");

    m_summary.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, CRect(), this, IDC_SH_SUMMARY);
    m_summary.SetFont(&m_bold);

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                  CRect(), this, IDC_SH_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_CHECKBOXES);
    m_list.SetFont(&m_font);
    m_list.InsertColumn(0, L"Món", LVCFMT_LEFT, 240);
    m_list.InsertColumn(1, L"Danh mục", LVCFMT_LEFT, 140);
    m_list.InsertColumn(2, L"Số lượng", LVCFMT_LEFT, 80);
    m_list.InsertColumn(3, L"Ưu tiên", LVCFMT_LEFT, 120);
    m_list.InsertColumn(4, L"Mức cần thiết", LVCFMT_LEFT, 130);
    m_list.InsertColumn(5, L"Giá dự kiến", LVCFMT_RIGHT, 110);
    m_list.InsertColumn(6, L"Ghi chú", LVCFMT_LEFT, 260);

    FillPriority(m_prio);
    FillNecessity(m_nec);
    m_fStatus.AddString(L"Cần mua");
    m_fStatus.AddString(L"Đã mua");
    m_fStatus.AddString(L"Tất cả");
    m_fStatus.SetCurSel(0);
    m_fNec.AddString(L"Tất cả");
    m_fNec.AddString(L"Cần thiết");
    m_fNec.AddString(L"Nên có");
    m_fNec.AddString(L"Muốn (không cần)");
    m_fNec.SetCurSel(0);
    m_nec.SetCurSel(0);

    LoadCombos();
    Layout();
    Refresh();

    m_sub = m_repo.Core().Events().Subscribe("shopping.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            PostMessage(WM_DEFERRED_REFRESH);   // không làm mới ngay: có thể đang ở giữa một thông báo của danh sách
    });
    m_name.SetFocus();
    return TRUE;
}

LRESULT CShopView::OnDeferredRefresh(WPARAM, LPARAM)
{
    LoadCombos();
    Refresh();
    return 0;
}

void CShopView::LoadCombos()
{
    const int64_t keepQuick = QuickCategoryId();
    const int keepFilter = m_fCat.GetCurSel();
    const int64_t keepFilterId = keepFilter > 0 && keepFilter <= static_cast<int>(m_cats.size()) ? m_cats[static_cast<size_t>(keepFilter - 1)].id : 0;
    m_cats = m_repo.Categories();
    m_cat.ResetContent();
    m_fCat.ResetContent();
    m_fCat.AddString(L"Tất cả");
    int qsel = 0, fsel = 0;
    for (size_t i = 0; i < m_cats.size(); ++i) {
        m_cat.AddString(m_cats[i].name.c_str());
        m_fCat.AddString(m_cats[i].name.c_str());
        if (m_cats[i].id == keepQuick)
            qsel = static_cast<int>(i);
        if (m_cats[i].id == keepFilterId)
            fsel = static_cast<int>(i) + 1;
    }
    m_cat.SetCurSel(qsel);
    m_fCat.SetCurSel(fsel);
    UpdateQuickPriority();
}

int64_t CShopView::QuickCategoryId()
{
    const int i = m_cat.GetCurSel();
    return i >= 0 && i < static_cast<int>(m_cats.size()) ? m_cats[static_cast<size_t>(i)].id : 0;
}

void CShopView::UpdateQuickPriority()
{
    const int i = m_cat.GetCurSel();
    const bool top = i >= 0 && i < static_cast<int>(m_cats.size()) && m_cats[static_cast<size_t>(i)].autoTop;
    if (top) {
        m_prio.SetCurSel(3);
        m_prio.EnableWindow(FALSE);
    } else {
        if (m_prio.GetCurSel() == 3 || m_prio.GetCurSel() < 0)
            m_prio.SetCurSel(1);
        m_prio.EnableWindow(TRUE);
    }
}

void CShopView::OnQuickCategory()
{
    UpdateQuickPriority();
    const int i = m_cat.GetCurSel();
    if (i >= 0 && i < static_cast<int>(m_cats.size()) && m_cats[static_cast<size_t>(i)].autoTop)
        m_nec.SetCurSel(0);   // thức ăn: mặc định "cần thiết"
}

Filter CShopView::CurrentFilter()
{
    Filter f;
    const int s = m_fStatus.GetCurSel();
    f.status = s == 1 ? Filter::Status::Bought : (s == 2 ? Filter::Status::All : Filter::Status::Todo);
    const int c = m_fCat.GetCurSel();
    if (c > 0 && c <= static_cast<int>(m_cats.size()))
        f.categoryId = m_cats[static_cast<size_t>(c - 1)].id;
    const int n = m_fNec.GetCurSel();
    if (n > 0)
        f.necessity = NecFromIndex(n - 1);
    f.search = GetText(m_search);
    return f;
}

void CShopView::Layout()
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
    auto txtW = [&](const wchar_t* t) { return dc.GetTextExtent(t).cx; };
    auto place = [&](CWnd& w, int l, int t, int wd, int h) { w.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };

    int y = m_headerH + kPad;
    // hàng thêm nhanh: tên co giãn, phần còn lại cố định
    const int fixed = 150 + 70 + 150 + 150 + 100 + 70 + 5 * 4;
    const int nameW = (std::max)(160, rc.Width() - 2 * kPad - fixed);
    int x = kPad;
    place(m_name, x, y, nameW, btnH);
    x += nameW + 4;
    place(m_cat, x, y, 150, 260);
    x += 154;
    place(m_qty, x, y, 70, btnH);
    x += 74;
    place(m_prio, x, y, 150, 260);
    x += 154;
    place(m_nec, x, y, 150, 260);
    x += 154;
    place(m_price, x, y, 100, btnH);
    x += 104;
    GetDlgItem(ID_SH_ADD)->MoveWindow(x, y, 70, btnH);
    y += btnH + 8;

    // hàng bộ lọc
    x = kPad;
    place(m_l1, x, y, txtW(L"Hiển thị:") + 6, btnH);
    x += txtW(L"Hiển thị:") + 10;
    place(m_fStatus, x, y, 110, 220);
    x += 120;
    place(m_l2, x, y, txtW(L"Danh mục:") + 6, btnH);
    x += txtW(L"Danh mục:") + 10;
    place(m_fCat, x, y, 160, 260);
    x += 170;
    place(m_l3, x, y, txtW(L"Cần thiết:") + 6, btnH);
    x += txtW(L"Cần thiết:") + 10;
    place(m_fNec, x, y, 150, 220);
    x += 160;
    place(m_search, x, y, (std::max)(120, static_cast<int>(rc.right) - kPad - x), btnH);
    y += btnH + 8;

    // hàng nút
    x = kPad;
    for (UINT id : { ID_SH_TOGGLE, ID_SH_EDIT, ID_SH_DELETE, ID_SH_CATEGORIES, ID_SH_CLEAR_BOUGHT }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int bw = dc.GetTextExtent(t).cx + 28;
        if (id == ID_SH_CATEGORIES)
            x += 12;
        GetDlgItem(id)->MoveWindow(x, y, bw, btnH);
        x += bw + 4;
    }
    y += btnH + 6;
    place(m_summary, kPad, y, rc.Width() - 2 * kPad, lineH + 8);
    y += lineH + 12;
    place(m_list, kPad, y, rc.Width() - 2 * kPad, rc.bottom - kPad - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CShopView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CShopView::Refresh()
{
    if (!m_list.GetSafeHwnd())
        return;
    m_repo.Core().Ui().RunGuarded(L"tải danh sách mua sắm", [&] {
        const int64_t keep = SelectedId();
        m_rows = m_repo.Items(CurrentFilter());
        m_filling = true;
        m_list.SetRedraw(FALSE);
        m_list.DeleteAllItems();
        int row = 0;
        for (const auto& r : m_rows) {
            const Item& it = r.item;
            m_list.InsertItem(row, it.name.c_str());
            m_list.SetItemData(row, static_cast<DWORD_PTR>(it.id));
            m_list.SetCheck(row, it.bought);
            m_list.SetItemText(row, 1, r.categoryName.c_str());
            m_list.SetItemText(row, 2, it.qty.c_str());
            m_list.SetItemText(row, 3, PriorityLabel(r.EffectivePriority()));
            m_list.SetItemText(row, 4, NecessityLabel(it.necessity));
            m_list.SetItemText(row, 5, it.estPrice ? one::FormatMoney(*it.estPrice).c_str() : L"");
            m_list.SetItemText(row, 6, it.note.c_str());
            if (it.id == keep)
                m_list.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ++row;
        }
        m_list.SetRedraw(TRUE);
        m_filling = false;

        const Summary s = m_repo.Summarize();
        std::wstring text = L"Cần mua: " + std::to_wstring(s.todoCount) + L" món";
        if (s.todoCount > 0) {
            text += L"  ·  dự kiến " + one::FormatMoney(s.todoTotal);
            if (s.noPriceCount)
                text += L" (" + std::to_wstring(s.noPriceCount) + L" món chưa có giá)";
            if (s.wantCount)
                text += L"  ·  " + std::to_wstring(s.wantCount) + L" món chỉ là \"muốn\"" +
                        (s.wantTotal > 0 ? L", bỏ đi tiết kiệm được " + one::FormatMoney(s.wantTotal) : L"");
        }
        m_summary.SetWindowTextW(text.c_str());
    });
}

int64_t CShopView::SelectedId()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel < 0 ? 0 : static_cast<int64_t>(m_list.GetItemData(sel));
}

void CShopView::OnFilterChanged()
{
    Refresh();
}

void CShopView::OnSearchChanged()
{
    Refresh();
}

void CShopView::OnAdd()
{
    Item it;
    it.name = GetText(m_name);
    it.categoryId = QuickCategoryId();
    it.qty = GetText(m_qty);
    const int pi = m_prio.GetCurSel();
    it.priority = pi >= 0 && pi <= 2 ? pi + 1 : 2;   // danh mục tự động: giá trị lưu là Cao, hiển thị luôn là "Quan trọng nhất"
    it.necessity = NecFromIndex(m_nec.GetCurSel());
    const std::wstring price = GetText(m_price);
    if (!price.empty()) {
        auto p = one::ParseMoney(price);
        if (!p || *p < 0) {
            AfxMessageBox(L"Giá dự kiến chưa đúng. Ví dụ: 50000, 50k, 1,2tr.", MB_ICONINFORMATION);
            m_price.SetFocus();
            return;
        }
        it.estPrice = *p;
    }
    if (it.name.find_first_not_of(L" \t") == std::wstring::npos) {
        AfxMessageBox(L"Nhập tên món cần mua.", MB_ICONINFORMATION);
        m_name.SetFocus();
        return;
    }
    if (m_repo.Core().Ui().RunGuarded(L"thêm món mua sắm", [&] { m_repo.SaveItem(it); })) {
        m_name.SetWindowTextW(L"");
        m_qty.SetWindowTextW(L"");
        m_price.SetWindowTextW(L"");
        m_name.SetFocus();
    }
}

void CShopView::OnEdit()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.GetItem(id) : std::nullopt;
    if (!row)
        return;
    CItemDlg dlg(this, m_repo, row->item);
    if (dlg.Run() != IDOK)
        return;
    Item it = dlg.Result();
    m_repo.Core().Ui().RunGuarded(L"lưu món mua sắm", [&] { m_repo.SaveItem(it); });
}

void CShopView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    // Nhấp đúp vào ô tích thì để mặc định; còn lại mở hộp thoại sửa.
    CPoint pt;
    ::GetCursorPos(&pt);
    m_list.ScreenToClient(&pt);
    UINT flags = 0;
    const int hit = m_list.HitTest(pt, &flags);
    if (hit >= 0 && !(flags & LVHT_ONITEMSTATEICON))
        OnEdit();
}

void CShopView::OnDelete()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.GetItem(id) : std::nullopt;
    if (!row)
        return;
    if (AfxMessageBox((L"Xóa món \"" + row->item.name + L"\" khỏi danh sách?").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    m_repo.Core().Ui().RunGuarded(L"xóa món mua sắm", [&] { m_repo.DeleteItem(id); });
}

void CShopView::OnToggle()
{
    const int64_t id = SelectedId();
    auto row = id ? m_repo.GetItem(id) : std::nullopt;
    if (!row)
        return;
    m_repo.Core().Ui().RunGuarded(L"đánh dấu đã mua", [&] { m_repo.SetBought(id, !row->item.bought); });
}

void CShopView::OnClearBought()
{
    if (AfxMessageBox(L"Xóa tất cả các món đã mua khỏi danh sách?\nViệc này không thể hoàn tác.", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    int n = 0;
    if (m_repo.Core().Ui().RunGuarded(L"xóa món đã mua", [&] { n = m_repo.DeleteBought(); }))
        m_repo.Core().Ui().SetStatusText(L"Đã xóa " + std::to_wstring(n) + L" món đã mua.");
}

void CShopView::OnCategories()
{
    m_repo.Core().Ui().EditLookup(m_repo.CategoryLookup());
}

void CShopView::OnListChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    if (m_filling)
        return;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (!(nm->uChanged & LVIF_STATE) || nm->iItem < 0)
        return;
    if (((nm->uNewState ^ nm->uOldState) & LVIS_STATEIMAGEMASK) == 0)
        return;
    const bool checked = ((nm->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
    const int64_t id = static_cast<int64_t>(m_list.GetItemData(nm->iItem));
    m_repo.Core().Ui().RunGuarded(L"đánh dấu đã mua", [&] { m_repo.SetBought(id, checked); });
}

void CShopView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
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
        const ItemRow& r = m_rows[i];
        if (r.item.bought) {
            cd->clrText = RGB(150, 154, 160);
        } else if (cd->iSubItem == 3) {
            cd->clrText = PriorityColor(r.EffectivePriority());
        } else if (cd->iSubItem == 4) {
            cd->clrText = NecessityColor(r.item.necessity);
        } else {
            cd->clrText = kText;
        }
        break;
    }
    default:
        break;
    }
}

BOOL CShopView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) {
        const HWND f = ::GetFocus();
        if (f == m_name.GetSafeHwnd() || f == m_qty.GetSafeHwnd() || f == m_price.GetSafeHwnd()) {
            OnAdd();
            return TRUE;
        }
    }
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_DELETE && ::GetFocus() == m_list.GetSafeHwnd()) {
        OnDelete();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CShopView::OnPaint()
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
    dc.TextOutW(kPad + 4, y, L"🛒  Mua sắm", static_cast<int>(wcslen(L"🛒  Mua sắm")));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const std::wstring tag = L"Ghi đồ cần mua, phân loại theo danh mục, mức ưu tiên và mức cần thiết. Thức ăn luôn được ưu tiên cao nhất.";
    dc.TextOutW(kPad + 4, y, tag.c_str(), static_cast<int>(tag.size()));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CShopView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd && pWnd->GetDlgCtrlID() == IDC_SH_SUMMARY)
            c = kAccentDark;
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace shopping
