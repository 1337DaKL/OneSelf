#include "pch.h"
#include "Modules/Vault/VaultView.h"
#include "Modules/Vault/VaultRes.h"
#include "Core/Sdk/Errors.h"

namespace vault {

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kRed = RGB(197, 34, 31);
const int kPad = 8;
constexpr UINT_PTR kIdleTimer = 1, kClipTimer = 2;
constexpr int kClipSeconds = 30;
const wchar_t kMask = L'\x25CF';

CFont& MakeFont(CFont& f, int weight, int pct)
{
    if (!f.GetSafeHandle()) {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = weight;
        lf.lfHeight = lf.lfHeight * pct / 100;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}
CFont& Font() { static CFont f; return MakeFont(f, FW_NORMAL, 100); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }
CFont& Mono()
{
    static CFont f;
    if (!f.GetSafeHandle()) {
        LOGFONTW lf{};
        Font().GetLogFont(&lf);
        wcscpy_s(lf.lfFaceName, L"Consolas");
        lf.lfHeight = lf.lfHeight * 110 / 100;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}

std::wstring GetText(CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    std::wstring r = s.GetString();
    if (!s.IsEmpty())
        ::SecureZeroMemory(s.GetBuffer(), s.GetLength() * sizeof(wchar_t));
    return r;
}

void Wipe(std::wstring& s)
{
    if (!s.empty())
        ::SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t));
    s.clear();
}

int AutoLockMinutes(VaultStore& st)
{
    const int64_t m = st.Core().Settings().GetInt("autoLockMinutes", 5);
    return static_cast<int>((std::max<int64_t>)(1, (std::min<int64_t>)(120, m)));
}
} // namespace

BEGIN_MESSAGE_MAP(CVaultView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_TIMER()
    ON_BN_CLICKED(IDC_VV_UNLOCK, &CVaultView::OnUnlock)
    ON_COMMAND_RANGE(ID_VAULT_NEW, ID_VAULT_OPEN_URL, &CVaultView::OnCommandRange)
    ON_EN_CHANGE(IDC_VV_SEARCH, &CVaultView::OnSearch)
    ON_EN_CHANGE(IDC_VV_TITLE, &CVaultView::OnEdit)
    ON_EN_CHANGE(IDC_VV_USER, &CVaultView::OnEdit)
    ON_EN_CHANGE(IDC_VV_PASS, &CVaultView::OnEdit)
    ON_EN_CHANGE(IDC_VV_URL, &CVaultView::OnEdit)
    ON_EN_CHANGE(IDC_VV_CAT, &CVaultView::OnEdit)
    ON_EN_CHANGE(IDC_VV_NOTE, &CVaultView::OnEdit)
    ON_BN_CLICKED(IDC_VV_SHOW, &CVaultView::OnShowPass)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_VV_LIST, &CVaultView::OnListChanged)
END_MESSAGE_MAP()

CVaultView::CVaultView(VaultStore& store) : m_store(store)
{
}

CVaultView::~CVaultView()
{
    m_sub.Reset();
    WipeEntries();
    m_store.Lock();   // đóng tab = khóa kho
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CVaultView::AddButton(UINT id, const wchar_t* text)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

CEdit& CVaultView::MakeEdit(CEdit& e, UINT id, DWORD style)
{
    e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | style, CRect(), this, id);
    e.SetFont(&Font());
    return e;
}

BOOL CVaultView::CreateView(CWnd* parent)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    // ---- màn hình khóa
    MakeEdit(m_pw, IDC_VV_PW, ES_AUTOHSCROLL | ES_PASSWORD);
    MakeEdit(m_pw2, IDC_VV_PW2, ES_AUTOHSCROLL | ES_PASSWORD);
    m_unlock.Create(L"Mở kho", WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON, CRect(), this, IDC_VV_UNLOCK);
    m_unlock.SetFont(&Font());
    m_lockInfo.Create(L"", WS_CHILD | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_VV_LOCKINFO);
    m_lockInfo.SetFont(&Font());

    // ---- màn hình quản lý
    AddButton(ID_VAULT_NEW, L"+ Mục mới");
    AddButton(ID_VAULT_SAVE, L"Lưu (Ctrl+S)");
    AddButton(ID_VAULT_DELETE, L"Xóa");
    AddButton(ID_VAULT_COPY_USER, L"Chép tài khoản");
    AddButton(ID_VAULT_COPY_PASS, L"Chép mật khẩu");
    AddButton(ID_VAULT_GENERATE, L"Tạo mật khẩu mạnh");
    AddButton(ID_VAULT_OPEN_URL, L"Mở website");
    AddButton(ID_VAULT_LOCK, L"🔒 Khóa ngay");
    AddButton(ID_VAULT_CHANGE_MASTER, L"Đổi mật khẩu chủ...");
    MakeEdit(m_search, IDC_VV_SEARCH).SetCueBanner(L"Tìm theo tên, tài khoản, nhóm...");
    m_list.Create(WS_CHILD | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                  CRect(), this, IDC_VV_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&Font());
    m_list.InsertColumn(0, L"Tên", LVCFMT_LEFT, 150);
    m_list.InsertColumn(1, L"Tài khoản", LVCFMT_LEFT, 130);
    m_list.InsertColumn(2, L"Nhóm", LVCFMT_LEFT, 80);
    const wchar_t* labels[] = { L"Tên mục *", L"Tài khoản", L"Mật khẩu", L"Website", L"Nhóm", L"Ghi chú" };
    for (int i = 0; i < 6; ++i) {
        auto l = std::make_unique<CStatic>();
        l->Create(labels[i], WS_CHILD | SS_LEFT | SS_CENTERIMAGE, CRect(), this, IDC_VV_LABEL_FIRST + i);
        l->SetFont(&Font());
        m_labels.push_back(std::move(l));
    }
    MakeEdit(m_title, IDC_VV_TITLE);
    MakeEdit(m_user, IDC_VV_USER);
    MakeEdit(m_pass, IDC_VV_PASS, ES_AUTOHSCROLL | ES_PASSWORD);
    m_pass.SetFont(&Mono());
    m_show.Create(L"Hiện", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, CRect(), this, IDC_VV_SHOW);
    m_show.SetFont(&Font());
    m_strength.Create(L"", WS_CHILD | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_VV_STRENGTH);
    m_strength.SetFont(&Font());
    MakeEdit(m_url, IDC_VV_URL).SetCueBanner(L"https://...");
    MakeEdit(m_cat, IDC_VV_CAT).SetCueBanner(L"VD: Email, Ngân hàng, Công việc");
    MakeEdit(m_note, IDC_VV_NOTE, ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL);
    for (CEdit* e : { &m_title, &m_user, &m_pass, &m_url, &m_cat, &m_note, &m_search })
        e->SetLimitText(4000);

    m_sub = m_store.Core().Events().Subscribe("vault.*", [this](const one::Event&) {
        if (GetSafeHwnd() && !m_filling && m_store.IsUnlocked() && !m_dirty)
            FillList(m_hasCurrent ? m_current.id : 0);
    });
    m_lastActivity = ::GetTickCount64();
    SetTimer(kIdleTimer, 5000, nullptr);
    ShowMode();
    return TRUE;
}

void CVaultView::Reload()
{
    ShowMode();
}

bool CVaultView::CanClose()
{
    return SaveIfDirty(true);
}

void CVaultView::ShowMode()
{
    const bool open = m_store.IsUnlocked();
    const bool setUp = m_store.IsSetUp();
    const int lockShow = open ? SW_HIDE : SW_SHOW;
    const int openShow = open ? SW_SHOW : SW_HIDE;
    m_pw.ShowWindow(lockShow);
    m_pw2.ShowWindow(!open && !setUp ? SW_SHOW : SW_HIDE);
    m_unlock.ShowWindow(lockShow);
    m_lockInfo.ShowWindow(lockShow);
    for (auto& b : m_buttons)
        b->ShowWindow(openShow);
    for (auto& l : m_labels)
        l->ShowWindow(openShow);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_search, &m_list, &m_title, &m_user, &m_pass, &m_show, &m_strength,
                                                &m_url, &m_cat, &m_note })
        w->ShowWindow(openShow);
    if (!open) {
        m_pw.SetWindowTextW(L"");
        m_pw2.SetWindowTextW(L"");
        m_unlock.SetWindowTextW(setUp ? L"Mở kho" : L"Tạo kho");
        m_pw.SetCueBanner(setUp ? L"Mật khẩu chủ" : L"Mật khẩu chủ mới (ít nhất 8 ký tự)");
        m_pw2.SetCueBanner(L"Nhập lại mật khẩu chủ");
        m_lockInfo.SetWindowTextW(
            setUp ? L"Kho đang khóa. Nhập mật khẩu chủ để xem và sửa các mục.\r\n"
                    L"Dữ liệu trong CSDL được mã hóa AES-256-GCM; khóa chỉ nằm trong bộ nhớ khi kho đang mở."
                  : L"Tạo mật khẩu chủ cho kho. Mọi mục (tên, tài khoản, mật khẩu, ghi chú) sẽ được mã hóa bằng khóa sinh "
                    L"từ mật khẩu này.\r\n⚠ OneSelf KHÔNG lưu mật khẩu chủ và KHÔNG thể khôi phục nếu bạn quên. Hãy chọn câu "
                    L"dài, dễ nhớ (VD: 4–5 từ ghép) và ghi ra giấy cất kỹ.");
        WipeEntries();
        m_hasCurrent = false;
        m_dirty = false;
    } else {
        FillList(0);
    }
    Layout();
    Invalidate(FALSE);
    if (!open)
        m_pw.SetFocus();
}

void CVaultView::OnUnlock()
{
    std::wstring pw = GetText(m_pw);
    std::wstring pw2 = GetText(m_pw2);
    m_pw.SetWindowTextW(L"");
    m_pw2.SetWindowTextW(L"");
    CWaitCursor wait;
    try {
        if (!m_store.IsSetUp()) {
            if (pw != pw2)
                throw one::Error(L"Hai lần nhập mật khẩu chủ không khớp.");
            std::wstring label;
            if (PasswordStrength(pw, label) < 2)
                throw one::Error(L"Mật khẩu chủ " + label + L". Dùng ít nhất 12 ký tự, có chữ hoa, chữ thường, số.");
            m_store.Setup(pw);
        } else if (!m_store.Unlock(pw)) {
            const int wait2 = m_store.SecondsUntilNextAttempt();
            m_lockInfo.SetWindowTextW((L"Sai mật khẩu chủ." +
                                       (wait2 ? L" Đợi " + std::to_wstring(wait2) + L" giây rồi thử lại." : std::wstring()))
                                          .c_str());
            Wipe(pw);
            Wipe(pw2);
            m_pw.SetFocus();
            return;
        }
    } catch (const std::exception& e) {
        m_lockInfo.SetWindowTextW(one::WhatW(e).c_str());
        Wipe(pw);
        Wipe(pw2);
        return;
    }
    Wipe(pw);
    Wipe(pw2);
    m_lastActivity = ::GetTickCount64();
    ShowMode();
}

void CVaultView::WipeEntries()
{
    for (auto& e : m_entries)
        e.Wipe();
    m_entries.clear();
    m_current.Wipe();
    if (m_title.GetSafeHwnd())
        for (CEdit* e : { &m_title, &m_user, &m_pass, &m_url, &m_cat, &m_note })
            e->SetWindowTextW(L"");
    if (m_list.GetSafeHwnd())
        m_list.DeleteAllItems();
}

void CVaultView::LockNow(const wchar_t* reason)
{
    if (!m_store.IsUnlocked())
        return;
    if (m_dirty)
        SaveCurrent();   // không mất dữ liệu đang sửa khi tự khóa
    m_store.Lock();
    ShowMode();
    if (reason)
        m_lockInfo.SetWindowTextW(reason);
}

void CVaultView::FillList(int64_t selectId)
{
    for (auto& e : m_entries)
        e.Wipe();
    m_entries.clear();
    if (!m_store.Core().Ui().RunGuarded(L"mở các mục trong kho", [&] { m_entries = m_store.List(); }))
        return;
    std::wstring f = GetText(m_search);
    ::CharLowerBuffW(f.data(), static_cast<DWORD>(f.size()));
    m_filling = true;
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    int row = 0, sel = -1;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const VaultEntry& e = m_entries[i];
        if (!f.empty()) {
            std::wstring hay = e.title + L" " + e.user + L" " + e.category + L" " + e.url;
            ::CharLowerBuffW(hay.data(), static_cast<DWORD>(hay.size()));
            const bool hit = hay.find(f) != std::wstring::npos;
            Wipe(hay);
            if (!hit)
                continue;
        }
        m_list.InsertItem(row, e.title.c_str());
        m_list.SetItemData(row, static_cast<DWORD_PTR>(i));
        m_list.SetItemText(row, 1, e.user.c_str());
        m_list.SetItemText(row, 2, e.category.c_str());
        if (e.id == selectId)
            sel = row;
        ++row;
    }
    if (sel < 0 && row > 0 && !(m_hasCurrent && m_current.id == 0))
        sel = 0;
    if (sel >= 0)
        m_list.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    m_list.SetRedraw(TRUE);
    m_filling = false;
    if (!m_dirty)
        ShowEntry(sel >= 0 ? &m_entries[static_cast<size_t>(m_list.GetItemData(sel))] : nullptr);
    m_store.Core().Ui().SetStatusText(L"Kho mật khẩu: " + std::to_wstring(m_entries.size()) + L" mục (tự khóa sau " +
                                      std::to_wstring(AutoLockMinutes(m_store)) + L" phút không thao tác)");
}

void CVaultView::ShowEntry(const VaultEntry* e)
{
    m_filling = true;
    m_current.Wipe();
    m_hasCurrent = e != nullptr;
    m_current = e ? *e : VaultEntry{};
    m_title.SetWindowTextW(m_current.title.c_str());
    m_user.SetWindowTextW(m_current.user.c_str());
    m_pass.SetWindowTextW(m_current.password.c_str());
    m_url.SetWindowTextW(m_current.url.c_str());
    m_cat.SetWindowTextW(m_current.category.c_str());
    m_note.SetWindowTextW(m_current.note.c_str());
    m_show.SetCheck(BST_UNCHECKED);
    m_pass.SetPasswordChar(kMask);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_title, &m_user, &m_pass, &m_url, &m_cat, &m_note, &m_show })
        w->EnableWindow(m_hasCurrent);
    m_filling = false;
    m_dirty = false;
    UpdateStrength();
    for (UINT id : { ID_VAULT_DELETE, ID_VAULT_COPY_USER, ID_VAULT_COPY_PASS, ID_VAULT_GENERATE, ID_VAULT_OPEN_URL })
        GetDlgItem(id)->EnableWindow(m_hasCurrent);
    GetDlgItem(ID_VAULT_SAVE)->EnableWindow(FALSE);
}

void CVaultView::UpdateStrength()
{
    std::wstring pw = GetText(m_pass), label;
    if (pw.empty()) {
        m_strength.SetWindowTextW(L"");
        return;
    }
    PasswordStrength(pw, label);
    m_strength.SetWindowTextW((L"Độ mạnh: " + label + L" · " + std::to_wstring(pw.size()) + L" ký tự").c_str());
    Wipe(pw);
}

void CVaultView::SaveCurrent()
{
    if (!m_hasCurrent)
        return;
    VaultEntry e;
    e.id = m_current.id;
    e.uid = m_current.uid;
    e.title = GetText(m_title);
    e.user = GetText(m_user);
    e.password = GetText(m_pass);
    e.url = GetText(m_url);
    e.category = GetText(m_cat);
    e.note = GetText(m_note);
    int64_t id = 0;
    m_filling = true;
    const bool ok = m_store.Core().Ui().RunGuarded(L"lưu mục", [&] { id = m_store.Save(e); });
    m_filling = false;
    e.Wipe();
    if (!ok)
        return;
    m_dirty = false;
    m_hasCurrent = false;
    FillList(id);
}

bool CVaultView::SaveIfDirty(bool ask)
{
    if (!m_dirty || !m_store.IsUnlocked())
        return true;
    if (ask) {
        const int r = AfxMessageBox(L"Mục đang sửa chưa lưu. Lưu lại?", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL)
            return false;
        if (r == IDNO) {
            m_dirty = false;
            return true;
        }
    }
    SaveCurrent();
    return !m_dirty;
}

void CVaultView::CopyToClipboard(const std::wstring& text, const wchar_t* what)
{
    if (text.empty() || !OpenClipboard())
        return;
    ::EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        memcpy(::GlobalLock(h), text.c_str(), bytes);
        ::GlobalUnlock(h);
        ::SetClipboardData(CF_UNICODETEXT, h);
        // Không đưa vào lịch sử clipboard / đồng bộ clipboard của Windows.
        const UINT excl = ::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
        if (HGLOBAL h2 = ::GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD)))
            ::SetClipboardData(excl, h2);
    }
    ::CloseClipboard();
    m_clipSeq = ::GetClipboardSequenceNumber();
    SetTimer(kClipTimer, kClipSeconds * 1000, nullptr);
    m_store.Core().Ui().SetStatusText(std::wstring(L"Đã chép ") + what + L" — clipboard tự xóa sau " +
                                      std::to_wstring(kClipSeconds) + L" giây.");
}

void CVaultView::OnTimer(UINT_PTR id)
{
    if (id == kClipTimer) {
        KillTimer(kClipTimer);
        if (::GetClipboardSequenceNumber() == m_clipSeq && OpenClipboard()) {
            ::EmptyClipboard();
            ::CloseClipboard();
            m_store.Core().Ui().SetStatusText(L"Đã xóa mật khẩu khỏi clipboard.");
        }
        return;
    }
    if (id == kIdleTimer && m_store.IsUnlocked()) {
        const ULONGLONG idle = ::GetTickCount64() - m_lastActivity;
        if (idle >= static_cast<ULONGLONG>(AutoLockMinutes(m_store)) * 60000ULL)
            LockNow(L"Kho đã tự khóa vì không có thao tác. Nhập mật khẩu chủ để mở lại.");
        return;
    }
    CWnd::OnTimer(id);
}

BOOL CVaultView::PreTranslateMessage(MSG* pMsg)
{
    if ((pMsg->message >= WM_KEYFIRST && pMsg->message <= WM_KEYLAST) ||
        (pMsg->message >= WM_MOUSEFIRST && pMsg->message <= WM_MOUSELAST && pMsg->message != WM_MOUSEMOVE))
        m_lastActivity = ::GetTickCount64();
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN && !m_store.IsUnlocked() &&
        (pMsg->hwnd == m_pw.GetSafeHwnd() || pMsg->hwnd == m_pw2.GetSafeHwnd())) {
        OnUnlock();
        return TRUE;
    }
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == 'S' && (::GetKeyState(VK_CONTROL) & 0x8000) && m_store.IsUnlocked()) {
        SaveCurrent();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CVaultView::OnCommandRange(UINT id)
{
    if (!m_store.IsUnlocked())
        return;
    switch (id) {
    case ID_VAULT_NEW: {
        if (!SaveIfDirty(false))
            return;
        m_list.SetItemState(-1, 0, LVIS_SELECTED);
        VaultEntry e;
        ShowEntry(&e);
        m_title.SetFocus();
        break;
    }
    case ID_VAULT_SAVE: SaveCurrent(); break;
    case ID_VAULT_DELETE:
        if (m_hasCurrent && m_current.id &&
            AfxMessageBox((L"Xóa mục \"" + m_current.title + L"\" khỏi kho?").c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
            const int64_t did = m_current.id;
            m_dirty = false;
            m_store.Core().Ui().RunGuarded(L"xóa mục", [&] { m_store.Delete(did); });
            m_hasCurrent = false;
            FillList(0);
        } else if (m_hasCurrent && !m_current.id) {
            m_dirty = false;
            FillList(0);
        }
        break;
    case ID_VAULT_COPY_USER: {
        std::wstring t = GetText(m_user);
        CopyToClipboard(t, L"tài khoản");
        Wipe(t);
        break;
    }
    case ID_VAULT_COPY_PASS: {
        std::wstring t = GetText(m_pass);
        CopyToClipboard(t, L"mật khẩu");
        Wipe(t);
        break;
    }
    case ID_VAULT_GENERATE: {
        std::wstring pw = GeneratePassword(20, true);
        m_pass.SetWindowTextW(pw.c_str());
        Wipe(pw);
        m_show.SetCheck(BST_CHECKED);
        OnShowPass();
        break;
    }
    case ID_VAULT_OPEN_URL: {
        std::wstring url = GetText(m_url);
        if (url.rfind(L"http://", 0) == 0 || url.rfind(L"https://", 0) == 0)
            ::ShellExecuteW(m_hWnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        else if (!url.empty())
            AfxMessageBox(L"Chỉ mở được địa chỉ bắt đầu bằng http:// hoặc https://", MB_ICONINFORMATION);
        break;
    }
    case ID_VAULT_LOCK: LockNow(L"Đã khóa kho."); break;
    case ID_VAULT_CHANGE_MASTER: {
        if (!SaveIfDirty(false))
            return;
        // Hộp thoại đơn giản: đọc 3 ô khi bấm OK.
        class CChangeDlg : public CDialogEx {
        public:
            explicit CChangeDlg(CWnd* p) : CDialogEx(IDD_VAULT_CHANGE, p) {}
            std::wstring oldPw, newPw, confirm;
        protected:
            void OnOK() override
            {
                oldPw = GetText(*GetDlgItem(IDC_VC_OLD));
                newPw = GetText(*GetDlgItem(IDC_VC_NEW));
                confirm = GetText(*GetDlgItem(IDC_VC_CONFIRM));
                CDialogEx::OnOK();
            }
        } change(this);
        if (change.DoModal() != IDOK)
            break;
        std::wstring label;
        if (change.newPw != change.confirm)
            AfxMessageBox(L"Hai lần nhập mật khẩu mới không khớp.", MB_ICONWARNING);
        else if (PasswordStrength(change.newPw, label) < 2)
            AfxMessageBox((L"Mật khẩu chủ mới " + label + L". Dùng ít nhất 12 ký tự, có chữ hoa, chữ thường, số.").c_str(),
                          MB_ICONWARNING);
        else {
            CWaitCursor wait;
            if (m_store.Core().Ui().RunGuarded(L"đổi mật khẩu chủ", [&] { m_store.ChangeMaster(change.oldPw, change.newPw); }))
                AfxMessageBox(L"Đã đổi mật khẩu chủ và mã hóa lại toàn bộ kho.", MB_ICONINFORMATION);
            if (!m_store.IsUnlocked())
                ShowMode();
        }
        Wipe(change.oldPw);
        Wipe(change.newPw);
        Wipe(change.confirm);
        break;
    }
    default: break;
    }
}

void CVaultView::OnSearch()
{
    if (m_store.IsUnlocked() && SaveIfDirty(false))
        FillList(m_hasCurrent ? m_current.id : 0);
}

void CVaultView::OnEdit()
{
    if (m_filling || !m_hasCurrent)
        return;
    if (!m_dirty) {
        m_dirty = true;
        GetDlgItem(ID_VAULT_SAVE)->EnableWindow(TRUE);
    }
    if (GetFocus() == &m_pass)
        UpdateStrength();
}

void CVaultView::OnShowPass()
{
    m_pass.SetPasswordChar(m_show.GetCheck() == BST_CHECKED ? 0 : kMask);
    m_pass.Invalidate();
}

void CVaultView::OnListChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_filling || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED) || (nm->uOldState & LVIS_SELECTED))
        return;
    const size_t idx = static_cast<size_t>(m_list.GetItemData(nm->iItem));
    if (idx >= m_entries.size())
        return;
    const int64_t id = m_entries[idx].id;
    if (m_dirty) {
        SaveCurrent();
        if (m_dirty)
            return;
        for (int i = 0; i < m_list.GetItemCount(); ++i)
            if (m_entries[static_cast<size_t>(m_list.GetItemData(i))].id == id) {
                m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ShowEntry(&m_entries[static_cast<size_t>(m_list.GetItemData(i))]);
            }
        return;
    }
    ShowEntry(&m_entries[idx]);
}

void CVaultView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Big());
    m_headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
    dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;

    // màn hình khóa: căn giữa
    const int boxW = (std::min)(460, rc.Width() - 2 * kPad);
    const int bx = (rc.Width() - boxW) / 2;
    int y = m_headerH + 40;
    m_lockInfo.MoveWindow(bx, y, boxW, 5 * lineH);
    y += 5 * lineH + 8;
    m_pw.MoveWindow(bx, y, boxW, btnH + 2);
    y += btnH + 8;
    if (m_pw2.IsWindowVisible()) {
        m_pw2.MoveWindow(bx, y, boxW, btnH + 2);
        y += btnH + 8;
    }
    m_unlock.MoveWindow(bx + boxW - 120, y, 120, btnH + 2);

    // màn hình quản lý
    int x = kPad;
    y = m_headerH;
    for (auto& b : m_buttons) {
        CString t;
        b->GetWindowTextW(t);
        const UINT id = static_cast<UINT>(b->GetDlgCtrlID());
        if (id == ID_VAULT_COPY_USER || id == ID_VAULT_LOCK)
            x += 12;
        const int w = dc.GetTextExtent(t).cx + 24;
        b->MoveWindow(x, y, w, btnH);
        x += w + 4;
    }
    y += btnH + 8;
    const int listW = (std::min)(380, rc.Width() / 2);
    m_search.MoveWindow(kPad, y, listW, btnH);
    m_list.MoveWindow(kPad, y + btnH + 6, listW, (std::max)(10, static_cast<int>(rc.bottom) - kPad - (y + btnH + 6)));
    const int lx = kPad + listW + 12, labW = 80;
    const int ex = lx + labW, ew = (std::max)(100, static_cast<int>(rc.right) - kPad - ex);
    int yy = y;
    CEdit* edits[] = { &m_title, &m_user, &m_pass, &m_url, &m_cat };
    for (int i = 0; i < 5; ++i) {
        m_labels[static_cast<size_t>(i)]->MoveWindow(lx, yy, labW, btnH);
        if (i == 2) {
            edits[i]->MoveWindow(ex, yy, ew - 70, btnH);
            m_show.MoveWindow(ex + ew - 62, yy, 62, btnH);
            yy += btnH + 2;
            m_strength.MoveWindow(ex, yy, ew, lineH + 2);
            yy += lineH + 6;
            continue;
        }
        edits[i]->MoveWindow(ex, yy, ew, btnH);
        yy += btnH + 6;
    }
    m_labels[5]->MoveWindow(lx, yy, labW, btnH);
    m_note.MoveWindow(ex, yy, ew, (std::max)(40, static_cast<int>(rc.bottom) - kPad - yy));
    dc.SelectObject(old);
}

void CVaultView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CVaultView::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    CFont* old = dc.SelectObject(&Big());
    dc.SetTextColor(kText);
    dc.TextOutW(kPad + 4, 6, m_store.IsUnlocked() ? L"Kho mật khẩu  🔓" : L"Kho mật khẩu  🔒");
    dc.SelectObject(old);
}

HBRUSH CVaultView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        if (pWnd == &m_strength)
            c = kMuted;
        else if (pWnd == &m_lockInfo) {
            CString t;
            m_lockInfo.GetWindowTextW(t);
            c = t.Left(3) == L"Sai" || t.Find(L"⚠") >= 0 ? kRed : kMuted;
        }
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace vault
