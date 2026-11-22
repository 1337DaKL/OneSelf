#include "pch.h"
#include "Modules/DailyQuestion/DailyQView.h"
#include "Modules/DailyQuestion/DailyQRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace dailyq {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kAccentDark = RGB(30, 80, 170);
const int kPad = 8;

std::wstring Trim(std::wstring s)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::wstring::npos)
        return L"";
    const size_t b = s.find_last_not_of(ws);
    return s.substr(a, b - a + 1);
}

std::wstring GetText(const CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    return static_cast<const wchar_t*>(s);
}

std::wstring Display(const std::wstring& iso)
{
    auto d = one::Date::Parse(iso);
    return d ? d->ToDisplay() : iso;
}

std::wstring Flatten(std::wstring s, size_t maxLen)
{
    for (auto& c : s)
        if (c == L'\r' || c == L'\n')
            c = L' ';
    return s.size() <= maxLen ? s : s.substr(0, maxLen) + L"…";
}

// Ô edit nhiều dòng cần \r\n.
std::wstring ToCrLf(const std::wstring& s)
{
    std::wstring out;
    out.reserve(s.size() + 16);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r'))
            out += L'\r';
        out += s[i];
    }
    return out;
}

} // namespace

BEGIN_MESSAGE_MAP(CDailyQView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_WM_SETFOCUS()
    ON_COMMAND(ID_DQ_SAVE, &CDailyQView::OnSave)
    ON_COMMAND(ID_DQ_SKIP, &CDailyQView::OnSkip)
    ON_COMMAND(ID_DQ_TODAY, &CDailyQView::OnToday)
    ON_EN_CHANGE(IDC_DQ_ANSWER, &CDailyQView::OnEdit)
    ON_BN_CLICKED(IDC_DQ_STAR, &CDailyQView::OnStar)
    ON_BN_CLICKED(IDC_DQ_REMIND, &CDailyQView::OnRemind)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_DQ_LIST, &CDailyQView::OnListChanged)
    ON_NOTIFY(LVN_KEYDOWN, IDC_DQ_LIST, &CDailyQView::OnListKey)
END_MESSAGE_MAP()

CDailyQView::CDailyQView(DailyQRepository& repo) : m_repo(repo), m_day(one::Date::Today())
{
}

CDailyQView::~CDailyQView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CDailyQView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto btn = std::make_unique<CButton>();
    btn->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    btn->SetFont(&m_font);
    m_buttons.push_back(std::move(btn));
    return m_buttons.back().get();
}

BOOL CDailyQView::CreateView(CWnd* parent, const one::ViewRequest&)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    NONCLIENTMETRICSW ncm{ sizeof(ncm) };
    ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    m_font.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 12 / 10;
    m_read.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 17 / 10;
    lf.lfWeight = FW_SEMIBOLD;
    m_big.CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 15 / 10;
    m_title.CreateFontIndirectW(&lf);

    auto label = [&](CStatic& s, UINT id, CFont* f) {
        s.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(0, 0, 10, 10), this, id);
        s.SetFont(f);
    };
    label(m_head, IDC_DQ_HEAD, &m_font);
    label(m_text, IDC_DQ_TEXT, &m_big);
    label(m_streak, IDC_DQ_STREAK, &m_font);
    m_answer.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_MULTILINE | ES_WANTRETURN | WS_VSCROLL |
                        ES_AUTOVSCROLL,
                    CRect(0, 0, 10, 10), this, IDC_DQ_ANSWER);
    m_answer.SetFont(&m_read);
    AddButton(ID_DQ_SAVE, L"Lưu câu trả lời", BS_DEFPUSHBUTTON | WS_GROUP);
    AddButton(ID_DQ_SKIP, L"Câu hỏi khác");
    AddButton(ID_DQ_TODAY, L"Về hôm nay");
    m_star.Create(L"⭐ Đáng nhớ (đưa vào Nhìn lại một năm)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                  CRect(0, 0, 10, 10), this, IDC_DQ_STAR);
    m_star.SetFont(&m_font);
    m_remind.Create(L"Nhắc lúc 21:00 nếu chưa trả lời", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                    CRect(0, 0, 10, 10), this, IDC_DQ_REMIND);
    m_remind.SetFont(&m_font);
    m_remind.SetCheck(m_repo.DailyReminderOn() ? BST_CHECKED : BST_UNCHECKED);
    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                  CRect(), this, IDC_DQ_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&m_font);
    m_list.InsertColumn(0, L"Ngày", LVCFMT_LEFT, 110);
    m_list.InsertColumn(1, L"Câu hỏi", LVCFMT_LEFT, 330);
    m_list.InsertColumn(2, L"Trả lời", LVCFMT_LEFT, 420);

    m_repo.Core().Ui().RunGuarded(L"tải câu hỏi mỗi ngày", [&] { LoadAnswers(); });
    ShowQuestion();
    UpdateStreak();
    Layout();

    m_sub = m_repo.Core().Events().Subscribe("dailyq.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    m_answer.SetFocus();
    return TRUE;
}

void CDailyQView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&m_font);
    TEXTMETRICW tm{};
    dc.GetTextMetrics(&tm);
    const int lineH = tm.tmHeight;
    const int btnH = lineH + 12;
    dc.SelectObject(&m_title);
    const int titleH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_big);
    const int bigH = dc.GetTextExtent(L"Ág").cy;
    dc.SelectObject(&m_font);
    m_headerH = 10 + titleH + 2 + lineH + 14;
    const CRect body(kPad, m_headerH + kPad, rc.right - kPad, rc.bottom - kPad);
    auto place = [&](CWnd& w, int l, int t, int wd, int h) { w.MoveWindow(l, t, (std::max)(10, wd), (std::max)(10, h)); };

    int y = body.top;
    place(m_head, body.left, y, body.Width(), lineH + 2);
    y += lineH + 6;
    place(m_text, body.left, y, body.Width(), bigH * 2 + 8);
    y += bigH * 2 + 14;
    const int ansH = (std::max)(100, body.Height() * 28 / 100);
    place(m_answer, body.left, y, body.Width(), ansH);
    y += ansH + 8;
    int bx = body.left;
    for (UINT id : { ID_DQ_SAVE, ID_DQ_SKIP, ID_DQ_TODAY }) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        const int w = dc.GetTextExtent(t).cx + 28;
        GetDlgItem(id)->MoveWindow(bx, y, w, btnH);
        bx += w + 6;
    }
    bx += 10;
    CString t;
    m_star.GetWindowTextW(t);
    const int sw = dc.GetTextExtent(t).cx + 30;
    place(m_star, bx, y, sw, btnH);
    bx += sw + 10;
    m_remind.GetWindowTextW(t);
    place(m_remind, bx, y, (std::max)(120, (std::min)(static_cast<int>(body.right) - bx, static_cast<int>(dc.GetTextExtent(t).cx) + 30)), btnH);
    y += btnH + 6;
    place(m_streak, body.left, y, body.Width(), lineH + 4);
    y += lineH + 10;
    place(m_list, body.left, y, body.Width(), body.bottom - y);
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CDailyQView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CDailyQView::OnSetFocus(CWnd* pOldWnd)
{
    CWnd::OnSetFocus(pOldWnd);
    m_answer.SetFocus();
}

void CDailyQView::OnPaint()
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
    const std::wstring title = L"💬  Câu hỏi mỗi ngày";
    dc.TextOutW(kPad + 4, y, title.c_str(), static_cast<int>(title.size()));
    y += dc.GetTextExtent(L"Ág").cy + 2;
    dc.SelectObject(&m_font);
    dc.SetTextColor(kMuted);
    const std::wstring tag = L"Mỗi ngày một câu hỏi để nhìn lại chính mình. Trả lời ngắn gọn, thật lòng.";
    dc.TextOutW(kPad + 4, y, tag.c_str(), static_cast<int>(tag.size()));
    dc.FillSolidRect(kPad, m_headerH - 6, rc.Width() - 2 * kPad, 1, RGB(218, 220, 224));
    dc.SelectObject(old);
}

HBRUSH CDailyQView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        COLORREF c = kText;
        const int id = pWnd ? pWnd->GetDlgCtrlID() : 0;
        if (id == IDC_DQ_HEAD || id == IDC_DQ_STREAK)
            c = kAccentDark;
        pDC->SetTextColor(c);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

BOOL CDailyQView::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN && (::GetKeyState(VK_CONTROL) & 0x8000)) {
        if (pMsg->wParam == 'S' || (pMsg->wParam == VK_RETURN && pMsg->hwnd == m_answer.GetSafeHwnd())) {
            OnSave();
            return TRUE;
        }
    }
    return CWnd::PreTranslateMessage(pMsg);
}

void CDailyQView::Reload()
{
    if (m_busy)
        return;
    m_repo.Core().Ui().RunGuarded(L"tải lại câu hỏi mỗi ngày", [&] { LoadAnswers(); });
    if (!m_dirty)
        ShowQuestion();
    UpdateStreak();
}

void CDailyQView::LoadAnswers()
{
    m_answers = m_repo.ListAnswers();
    const bool was = m_busy;
    m_busy = true;
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    int sel = -1;
    for (size_t i = 0; i < m_answers.size(); ++i) {
        const Answer& a = m_answers[i];
        if (a.answer.empty())
            continue;
        const int row = m_list.InsertItem(m_list.GetItemCount(), ((a.starred ? L"⭐ " : L"") + Display(a.day)).c_str());
        m_list.SetItemData(row, static_cast<DWORD_PTR>(i));
        m_list.SetItemText(row, 1, a.question.c_str());
        m_list.SetItemText(row, 2, Flatten(a.answer, 160).c_str());
        if (a.day == m_day.ToIsoW())
            sel = row;
    }
    if (sel >= 0) {
        m_list.SetItemState(sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(sel, FALSE);
    }
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();
    m_busy = was;
}

void CDailyQView::UpdateStreak()
{
    const int streak = m_repo.Streak();
    int total = 0;
    for (const auto& a : m_answers)
        if (!a.answer.empty())
            ++total;
    std::wstring t = streak > 0 ? L"🔥 Chuỗi hiện tại: " + std::to_wstring(streak) + L" ngày liên tiếp"
                                : L"Hôm nay là ngày đầu tiên của chuỗi mới — trả lời để bắt đầu.";
    t += L"   ·   Tổng cộng đã trả lời " + std::to_wstring(total) + L" ngày";
    m_streak.SetWindowTextW(t.c_str());
}

void CDailyQView::ShowQuestion()
{
    const bool was = m_busy;
    m_busy = true;
    const one::Date today = one::Date::Today();
    if (m_day > today)
        m_day = today;
    auto a = m_repo.GetAnswer(m_day.ToIsoW());
    m_question = a ? a->question : QuestionFor(m_day, m_repo.QuestionShift(m_day));
    const bool isToday = m_day == today;
    m_head.SetWindowTextW(((isToday ? L"CÂU HỎI HÔM NAY  ·  " : L"CÂU HỎI NGÀY  ") + m_day.ToDisplay()).c_str());
    m_text.SetWindowTextW(m_question.c_str());
    m_answer.SetWindowTextW(ToCrLf(a ? a->answer : L"").c_str());
    m_star.SetCheck(a && a->starred ? BST_CHECKED : BST_UNCHECKED);
    m_dirty = false;
    if (CWnd* w = GetDlgItem(ID_DQ_SKIP))
        w->EnableWindow(isToday && !a);
    if (CWnd* w = GetDlgItem(ID_DQ_TODAY))
        w->EnableWindow(!isToday);
    m_busy = was;
}

bool CDailyQView::SaveIfDirty()
{
    if (!m_dirty)
        return true;
    const std::wstring text = Trim(GetText(m_answer));
    const std::wstring day = m_day.ToIsoW();
    const bool existing = m_repo.GetAnswer(day).has_value();
    if (text.empty() && !existing) {
        m_dirty = false;
        return true;
    }
    m_busy = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"lưu câu trả lời", [&] {
        m_repo.SaveAnswer(day, m_question, text, m_star.GetCheck() == BST_CHECKED);
    });
    m_busy = false;
    if (ok) {
        m_dirty = false;
        LoadAnswers();
        UpdateStreak();
    }
    return ok;
}

void CDailyQView::OnEdit()
{
    if (!m_busy)
        m_dirty = true;
}

void CDailyQView::OnStar()
{
    if (!m_busy)
        m_dirty = true;
}

void CDailyQView::OnSave()
{
    if (Trim(GetText(m_answer)).empty()) {
        AfxMessageBox(L"Chưa có câu trả lời\n\nHãy viết vài chữ — một câu thật lòng là đủ.", MB_ICONINFORMATION);
        m_answer.SetFocus();
        return;
    }
    m_dirty = true;
    if (SaveIfDirty()) {
        ShowQuestion();
        m_repo.Core().Ui().SetStatusText(L"Đã lưu câu trả lời.");
    }
}

void CDailyQView::OnSkip()
{
    if (m_day != one::Date::Today() || m_repo.GetAnswer(m_day.ToIsoW()))
        return;
    m_repo.SetQuestionShift(m_day, m_repo.QuestionShift(m_day) + 1);
    ShowQuestion();
}

void CDailyQView::OnToday()
{
    if (!SaveIfDirty())
        return;
    m_day = one::Date::Today();
    LoadAnswers();
    ShowQuestion();
}

void CDailyQView::OnRemind()
{
    m_repo.Core().Ui().RunGuarded(L"đổi nhắc nhở", [&] { m_repo.SetDailyReminder(m_remind.GetCheck() == BST_CHECKED); });
}

void CDailyQView::OnListChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (m_busy || !(nm->uChanged & LVIF_STATE) || !(nm->uNewState & LVIS_SELECTED))
        return;
    const size_t idx = static_cast<size_t>(m_list.GetItemData(nm->iItem));
    if (idx >= m_answers.size())
        return;
    auto day = one::Date::Parse(m_answers[idx].day);
    if (!day || *day == m_day)
        return;
    if (!SaveIfDirty())
        return;
    m_day = *day;
    LoadAnswers();
    ShowQuestion();
}

void CDailyQView::OnListKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* kd = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);
    if (kd->wVKey != VK_DELETE)
        return;
    const int i = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (i < 0)
        return;
    const size_t idx = static_cast<size_t>(m_list.GetItemData(i));
    if (idx >= m_answers.size())
        return;
    const std::wstring day = m_answers[idx].day;
    const std::wstring msg = L"Xóa câu trả lời ngày " + Display(day) + L"?\n\nCâu trả lời bị xóa không khôi phục được.";
    if (AfxMessageBox(msg.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_busy = true;
    const bool ok = m_repo.Core().Ui().RunGuarded(L"xóa câu trả lời", [&] { m_repo.DeleteAnswer(day); });
    m_busy = false;
    if (ok) {
        m_dirty = false;
        LoadAnswers();
        ShowQuestion();
        UpdateStreak();
    }
}

} // namespace dailyq
