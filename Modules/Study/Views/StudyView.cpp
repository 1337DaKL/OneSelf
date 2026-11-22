#include "pch.h"
#include "Modules/Study/Views/StudyView.h"
#include "Modules/Study/Views/StudyDialogs.h"
#include "Modules/Study/StudyRes.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace study {

namespace {

const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kOrange = RGB(227, 116, 0);
const COLORREF kRed = RGB(217, 48, 37);
const int kPad = 8;
const COLORREF kPalette[] = { RGB(26, 115, 232), RGB(227, 116, 0), RGB(24, 128, 56), RGB(147, 52, 230),
                              RGB(217, 48, 37), RGB(0, 137, 123) };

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
CFont& Bold() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 100); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }
CFont& Huge() { static CFont f; return MakeFont(f, FW_BOLD, 260); }

COLORREF HeatColor(int seconds, int minSeconds)
{
    if (seconds <= 0) return RGB(235, 237, 240);
    if (seconds < (std::max)(minSeconds, 30 * 60)) return RGB(198, 228, 139);
    if (seconds < 60 * 60) return RGB(123, 201, 111);
    if (seconds < 120 * 60) return RGB(35, 154, 59);
    return RGB(25, 97, 39);
}

} // namespace

// ===========================================================================
// CStatsPanel
// ===========================================================================

BEGIN_MESSAGE_MAP(CStatsPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

BOOL CStatsPanel::Create(CWnd* parent, UINT id)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::Create(cls, L"", WS_CHILD, CRect(), parent, id);
}

void CStatsPanel::SetData(Data d)
{
    m_data = std::move(d);
    Invalidate();
}

void CStatsPanel::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, RGB(248, 249, 250));
    dc.SetBkMode(TRANSPARENT);
    int y = 10;
    const int x = 14;
    auto text = [&](CFont& f, COLORREF c, const std::wstring& s, int xx, int yy) {
        CFont* old = dc.SelectObject(&f);
        dc.SetTextColor(c);
        dc.TextOutW(xx, yy, s.c_str(), static_cast<int>(s.size()));
        const int h = dc.GetTextExtent(L"Ág").cy;
        dc.SelectObject(old);
        return h;
    };
    const StreakInfo& s = m_data.streak;
    y += text(Bold(), kMuted, L"Chuỗi ngày học", x, y) + 2;
    y += text(Huge(), s.current > 0 ? kOrange : kMuted, std::to_wstring(s.current) + L" ngày", x, y);
    std::wstring sub = L"Dài nhất: " + std::to_wstring(s.best) + L" ngày";
    if (!s.studiedToday && s.current > 0 && s.missedNow >= m_data.maxMissed)
        sub += L"  ·  hôm nay chưa học: sẽ mất chuỗi!";
    else if (!s.studiedToday)
        sub += L"  ·  hôm nay chưa học";
    y += text(Font(), !s.studiedToday && s.missedNow >= m_data.maxMissed && s.current > 0 ? kRed : kMuted, sub, x, y) + 8;
    y += text(Font(), kText,
              L"Hôm nay " + FormatDuration(s.todaySeconds) + L"   ·   Tuần này " + FormatDuration(m_data.weekSeconds) +
                  L"   ·   tháng này " + FormatDuration(m_data.monthSeconds),
              x, y) + 12;

    // ---- lịch nhiệt 20 tuần: cột = tuần (T2..CN), mới nhất bên phải
    y += text(Bold(), kMuted, L"20 tuần gần đây", x, y) + 4;
    const int cell = 13, gap = 3;
    const Date today = Date::Today();
    const int dow = (today.DayOfWeek() + 6) % 7;   // 0 = Thứ Hai
    const int64_t lastMonday = today.ToSerial() - dow;
    const int weeks = 20;
    const wchar_t* dayNames[] = { L"T2", L"", L"T4", L"", L"T6", L"", L"CN" };
    for (int r = 0; r < 7; ++r)
        text(Font(), kMuted, dayNames[r], x, y + r * (cell + gap) - 1);
    const int gx = x + 24;
    for (int w = 0; w < weeks; ++w) {
        const int64_t monday = lastMonday - static_cast<int64_t>(weeks - 1 - w) * 7;
        for (int r = 0; r < 7; ++r) {
            const int64_t day = monday + r;
            if (day > today.ToSerial())
                continue;
            auto f = m_data.heat.find(day);
            const int secs = f == m_data.heat.end() ? 0 : f->second;
            const int cx = gx + w * (cell + gap), cy = y + r * (cell + gap);
            dc.FillSolidRect(cx, cy, cell, cell, HeatColor(secs, 1));
            if (day == today.ToSerial()) {
                CBrush b(RGB(32, 33, 36));
                dc.FrameRect(CRect(cx - 1, cy - 1, cx + cell + 1, cy + cell + 1), &b);
            }
        }
    }
    y += 7 * (cell + gap) + 6;
    // chú thích màu
    int lx = gx;
    text(Font(), kMuted, L"Ít", lx - 20, y - 2);
    for (int m : { 0, 15, 45, 90, 150 }) {   // phút, đổi sang giây khi tô màu
        dc.FillSolidRect(lx, y, cell, cell, HeatColor(m * 60, 1));
        lx += cell + 3;
    }
    text(Font(), kMuted, L"Nhiều", lx + 4, y - 2);
    y += cell + 16;

    // ---- theo môn trong tháng
    if (!m_data.subjects.empty()) {
        y += text(Bold(), kMuted, L"Tháng này theo môn", x, y) + 4;
        int maxM = 1;
        for (const auto& r : m_data.subjects)
            maxM = (std::max)(maxM, r.seconds);
        const int barW = (std::max)(60, rc.Width() - x - 170);
        for (const auto& r : m_data.subjects) {
            text(Font(), kText, r.name, x, y);
            dc.FillSolidRect(x + 90, y + 4, barW, 8, RGB(232, 234, 237));
            dc.FillSolidRect(x + 90, y + 4, static_cast<int>(static_cast<long long>(barW) * r.seconds / maxM), 8, one::RgbIntToColorRef(r.color));
            text(Font(), kMuted, FormatDuration(r.seconds), x + 96 + barW, y);
            y += 20;
        }
    }

    // ---- học vào giờ nào (90 ngày gần nhất): cột theo giờ + tóm tắt theo buổi trong ngày
    y += 12;
    y += text(Bold(), kMuted, L"Giờ học trong ngày (90 ngày)", x, y) + 4;
    const HourStats& hs = m_data.hours;
    int maxH = 0, total = 0;
    for (int v : hs.seconds) {
        maxH = (std::max)(maxH, v);
        total += v;
    }
    if (total == 0) {
        y += text(Font(), kMuted, L"Chưa có dữ liệu giờ học. Dùng đồng hồ học hoặc nhập ô \"lúc\" khi ghi buổi học.", x, y);
    } else {
        const int chartH = 64;
        const int cw = (std::max)(6, (rc.Width() - 2 * x) / 24);
        int bestHour = 0;
        for (int h = 0; h < 24; ++h)
            if (hs.seconds[h] > hs.seconds[bestHour])
                bestHour = h;
        for (int h = 0; h < 24; ++h) {
            const int bh = hs.seconds[h] ? (std::max)(2, static_cast<int>(static_cast<long long>(chartH) * hs.seconds[h] / maxH)) : 0;
            dc.FillSolidRect(x + h * cw, y, cw - 1, chartH, RGB(236, 238, 241));
            if (bh)
                dc.FillSolidRect(x + h * cw, y + chartH - bh, cw - 1, bh, h == bestHour ? kOrange : RGB(26, 115, 232));
        }
        y += chartH + 2;
        for (int h : { 0, 6, 12, 18, 23 }) {
            wchar_t b[8];
            swprintf_s(b, L"%dh", h);
            text(Font(), kMuted, b, x + h * cw, y);
        }
        y += dc.GetTextExtent(L"Ág").cy + 6;
        auto part = [&](int from, int to) {
            int sum = 0;
            for (int h = from; h < to; ++h)
                sum += hs.seconds[h];
            return sum;
        };
        const int sang = part(5, 12), chieu = part(12, 18), toi = part(18, 23), dem = part(23, 24) + part(0, 5);
        auto pct = [&](int v) { return std::to_wstring(static_cast<int>(100.0 * v / total + 0.5)) + L"%"; };
        y += text(Font(), kText,
                  L"Sáng (5-12h) " + pct(sang) + L"  ·  Chiều (12-18h) " + pct(chieu) + L"  ·  Tối (18-23h) " + pct(toi) +
                      L"  ·  Đêm (23-5h) " + pct(dem),
                  x, y) + 2;
        y += text(Font(), kText, L"Học nhiều nhất lúc " + std::to_wstring(bestHour) + L"h-" + std::to_wstring((bestHour + 1) % 24) + L"h (" +
                                     FormatDuration(hs.seconds[bestHour]) + L")",
                  x, y) + 2;
        if (hs.unknownSeconds > 0)
            y += text(Font(), kMuted, L"Chưa có giờ bắt đầu: " + FormatDuration(hs.unknownSeconds) + L" (buổi ghi tay không nhập giờ)", x, y);
    }
}

// ===========================================================================
// CStudyView
// ===========================================================================

BEGIN_MESSAGE_MAP(CStudyView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_BN_CLICKED(IDC_SV_PAGE_LOG, &CStudyView::OnPageLog)
    ON_BN_CLICKED(IDC_SV_PAGE_EXAMS, &CStudyView::OnPageExams)
    ON_COMMAND_RANGE(ID_ST_LOG, ID_ST_TIMER_START, &CStudyView::OnCommandRange)
    ON_CBN_SELCHANGE(IDC_SV_EXAM_COMBO, &CStudyView::OnExamChange)
    ON_NOTIFY_RANGE(NM_DBLCLK, IDC_SV_SESSIONS, IDC_SV_ATTEMPTS, &CStudyView::OnListDblClk)
    ON_NOTIFY_RANGE(LVN_ITEMCHANGED, IDC_SV_SESSIONS, IDC_SV_ATTEMPTS, &CStudyView::OnListChanged)
    ON_NOTIFY_RANGE(NM_CUSTOMDRAW, IDC_SV_SESSIONS, IDC_SV_ATTEMPTS, &CStudyView::OnListCustomDraw)
END_MESSAGE_MAP()

CStudyView::CStudyView(StudyService& svc, StudyTimer& timer) : m_svc(svc), m_timer(timer)
{
}

CStudyView::~CStudyView()
{
    m_sub.Reset();
    m_logChart.reset();
    m_examChart.reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CStudyView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

BOOL CStudyView::CreateView(CWnd* parent, const one::ViewRequest& request)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;

    AddButton(IDC_SV_PAGE_LOG, L"Nhật ký", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP);
    AddButton(IDC_SV_PAGE_EXAMS, L"Kỳ thi && điểm", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
    AddButton(ID_ST_SUBJECTS, L"Môn học...", BS_PUSHBUTTON | WS_GROUP);
    AddButton(ID_ST_HISTORY, L"Lịch sử");
    AddButton(ID_ST_LOG, L"Ghi");
    AddButton(ID_ST_SESSION_EDIT, L"Sửa...");
    AddButton(ID_ST_SESSION_DELETE, L"Xóa");
    AddButton(ID_ST_EXAM_ADD, L"+ Kỳ thi");
    AddButton(ID_ST_EXAM_EDIT, L"Sửa kỳ thi...");
    AddButton(ID_ST_EXAM_DELETE, L"Xóa kỳ thi");
    AddButton(ID_ST_ATTEMPT_ADD, L"+ Nhập điểm");
    AddButton(ID_ST_ATTEMPT_EDIT, L"Sửa điểm...");
    AddButton(ID_ST_ATTEMPT_DELETE, L"Xóa điểm");
    AddButton(ID_ST_TIMER_START, L"▶ Bắt đầu");

    m_qLabel.Create(L"Ghi buổi học:", WS_CHILD | SS_CENTERIMAGE, CRect(), this, IDC_SV_Q_LABEL);
    m_qLabel.SetFont(&Bold());
    m_qDate.Create(WS_CHILD | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(), this, IDC_SV_Q_DATE);
    m_qDate.SetFont(&Font());
    m_qDate.SetFormat(L"dd/MM/yyyy");
    m_qSubject.Create(WS_CHILD | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this, IDC_SV_Q_SUBJECT);
    m_qSubject.SetFont(&Font());
    m_qMinutes.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, IDC_SV_Q_MINUTES);
    m_qMinutes.SetFont(&Font());
    m_qMinutes.SetCueBanner(L"45, 30s, 1h30");
    m_qTime.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, IDC_SV_Q_TIME);
    m_qTime.SetFont(&Font());
    m_qTime.SetCueBanner(L"lúc 20:30");
    m_qNote.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, IDC_SV_Q_NOTE);
    m_qNote.SetFont(&Font());
    m_qNote.SetCueBanner(L"ghi chú (tùy chọn)");
    m_tLabel.Create(L"Đồng hồ học:", WS_CHILD | SS_CENTERIMAGE, CRect(), this, IDC_SV_T_LABEL);
    m_tLabel.SetFont(&Bold());
    m_tMinutes.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"25", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this, IDC_SV_T_MINUTES);
    m_tMinutes.SetFont(&Font());
    m_tMinutes.SetCueBanner(L"25, 90s, 1h");
    m_tStatus.Create(L"Dùng môn và ghi chú ở hàng trên. Hết giờ tự cộng thời gian vào nhật ký; thông báo Windows tự tắt và bật lại.",
                     WS_CHILD | SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX | SS_CENTERIMAGE, CRect(), this, IDC_SV_T_STATUS);
    m_tStatus.SetFont(&Font());
    m_examCombo.Create(WS_CHILD | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this, IDC_SV_EXAM_COMBO);
    m_examCombo.SetFont(&Font());
    m_examInfo.Create(L"", WS_CHILD | SS_LEFT | SS_ENDELLIPSIS | SS_NOPREFIX, CRect(), this, IDC_SV_EXAM_INFO);
    m_examInfo.SetFont(&Font());

    m_stats.Create(this, IDC_SV_STATS);
    m_logChart = m_svc.Core().Ui().CreateChart(this, IDC_SV_LOG_CHART);
    m_examChart = m_svc.Core().Ui().CreateChart(this, IDC_SV_EXAM_CHART);
    m_logChart->SetEmptyText(L"Chưa có buổi học nào trong 30 ngày qua.");
    m_examChart->SetEmptyText(L"Chưa có điểm thi. Bấm \"+ Nhập điểm\".");

    auto list = [&](CListCtrl& l, UINT id) {
        l.Create(WS_CHILD | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                 CRect(), this, id);
        l.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        l.SetFont(&Font());
    };
    list(m_sessions, IDC_SV_SESSIONS);
    m_sessions.InsertColumn(0, L"Ngày", LVCFMT_LEFT, 90);
    m_sessions.InsertColumn(1, L"Lúc", LVCFMT_LEFT, 52);
    m_sessions.InsertColumn(2, L"Môn", LVCFMT_LEFT, 110);
    m_sessions.InsertColumn(3, L"Thời gian", LVCFMT_RIGHT, 80);
    m_sessions.InsertColumn(4, L"Ghi chú", LVCFMT_LEFT, 280);
    list(m_attempts, IDC_SV_ATTEMPTS);

    m_sub = m_svc.Core().Events().Subscribe("study.*", [this](const one::Event&) {
        if (GetSafeHwnd())
            Reload();
    });
    SetPage(false);
    Reload();
    Navigate(request);
    return TRUE;
}

void CStudyView::SetPage(bool exams)
{
    m_examsPage = exams;
    static_cast<CButton*>(GetDlgItem(IDC_SV_PAGE_LOG))->SetCheck(exams ? BST_UNCHECKED : BST_CHECKED);
    static_cast<CButton*>(GetDlgItem(IDC_SV_PAGE_EXAMS))->SetCheck(exams ? BST_CHECKED : BST_UNCHECKED);
    const int logShow = exams ? SW_HIDE : SW_SHOW, exShow = exams ? SW_SHOW : SW_HIDE;
    const UINT always[] = { IDC_SV_PAGE_LOG, IDC_SV_PAGE_EXAMS, ID_ST_SUBJECTS, ID_ST_HISTORY };
    const UINT logIds[] = { ID_ST_LOG, ID_ST_SESSION_EDIT, ID_ST_SESSION_DELETE, ID_ST_TIMER_START };
    const UINT examIds[] = { ID_ST_EXAM_ADD, ID_ST_EXAM_EDIT, ID_ST_EXAM_DELETE, ID_ST_ATTEMPT_ADD, ID_ST_ATTEMPT_EDIT, ID_ST_ATTEMPT_DELETE };
    for (UINT id : always)
        GetDlgItem(id)->ShowWindow(SW_SHOW);
    for (UINT id : logIds)
        GetDlgItem(id)->ShowWindow(logShow);
    for (UINT id : examIds)
        GetDlgItem(id)->ShowWindow(exShow);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_qLabel, &m_qDate, &m_qSubject, &m_qMinutes, &m_qTime, &m_qNote, &m_tLabel, &m_tMinutes, &m_tStatus, &m_stats, &m_sessions,
                                                m_logChart->GetWnd() })
        w->ShowWindow(logShow);
    for (CWnd* w : std::initializer_list<CWnd*>{ &m_examCombo, &m_examInfo, &m_attempts, m_examChart->GetWnd() })
        w->ShowWindow(exShow);
    Layout();
    UpdateButtons();
}

void CStudyView::Layout()
{
    if (!m_sessions.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Big());
    m_headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
    dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    auto width = [&](UINT id) {
        CString t;
        GetDlgItem(id)->GetWindowTextW(t);
        return dc.GetTextExtent(t).cx + 24;
    };
    int x = kPad, y = m_headerH;
    for (UINT id : { IDC_SV_PAGE_LOG, IDC_SV_PAGE_EXAMS }) {
        GetDlgItem(id)->MoveWindow(x, y, width(id), btnH);
        x += width(id) + 2;
    }
    x += 16;
    for (UINT id : { static_cast<UINT>(ID_ST_SUBJECTS), static_cast<UINT>(ID_ST_HISTORY) }) {
        GetDlgItem(id)->MoveWindow(x, y, width(id), btnH);
        x += width(id) + 4;
    }
    y += btnH + 8;

    if (!m_examsPage) {
        x = kPad;
        m_qLabel.MoveWindow(x, y, 100, btnH);
        x += 102;
        m_qDate.MoveWindow(x, y, 110, btnH);
        x += 114;
        m_qSubject.MoveWindow(x, y, 140, 300);
        x += 144;
        m_qMinutes.MoveWindow(x, y, 110, btnH);
        x += 114;
        m_qTime.MoveWindow(x, y, 84, btnH);
        x += 88;
        m_qNote.MoveWindow(x, y, 240, btnH);
        x += 244;
        for (UINT id : { ID_ST_LOG, ID_ST_SESSION_EDIT, ID_ST_SESSION_DELETE }) {
            if (id == ID_ST_SESSION_EDIT)
                x += 16;
            GetDlgItem(id)->MoveWindow(x, y, width(id), btnH);
            x += width(id) + 4;
        }
        y += btnH + 6;
        // Hàng đồng hồ đếm ngược
        x = kPad;
        m_tLabel.MoveWindow(x, y, 100, btnH);
        x += 102;
        m_tMinutes.MoveWindow(x, y, 110, btnH);
        x += 114;
        GetDlgItem(ID_ST_TIMER_START)->MoveWindow(x, y, width(ID_ST_TIMER_START), btnH);
        x += width(ID_ST_TIMER_START) + 10;
        m_tStatus.MoveWindow(x, y, (std::max)(50, static_cast<int>(rc.right) - kPad - x), btnH);
        y += btnH + 8;
        const int statsW = 380;
        const CRect body(kPad, y, rc.right - kPad, rc.bottom - kPad);
        m_stats.MoveWindow(body.left, body.top, statsW, body.Height());
        const int rx = body.left + statsW + kPad;
        const int chartH = body.Height() * 45 / 100;
        m_logChart->GetWnd()->MoveWindow(rx, body.top, body.right - rx, chartH);
        m_sessions.MoveWindow(rx, body.top + chartH + kPad, body.right - rx, body.Height() - chartH - kPad);
    } else {
        x = kPad;
        m_examCombo.MoveWindow(x, y, 220, 300);
        x += 226;
        for (UINT id : { ID_ST_EXAM_ADD, ID_ST_EXAM_EDIT, ID_ST_EXAM_DELETE, ID_ST_ATTEMPT_ADD, ID_ST_ATTEMPT_EDIT, ID_ST_ATTEMPT_DELETE }) {
            if (id == ID_ST_ATTEMPT_ADD)
                x += 16;
            GetDlgItem(id)->MoveWindow(x, y, width(id), btnH);
            x += width(id) + 4;
        }
        y += btnH + 6;
        m_examInfo.MoveWindow(kPad, y, rc.Width() - 2 * kPad, lineH + 4);
        y += lineH + 8;
        const CRect body(kPad, y, rc.right - kPad, rc.bottom - kPad);
        const int chartH = body.Height() * 58 / 100;
        m_examChart->GetWnd()->MoveWindow(body.left, body.top, body.Width(), chartH);
        m_attempts.MoveWindow(body.left, body.top + chartH + kPad, body.Width(), body.Height() - chartH - kPad);
    }
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CStudyView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CStudyView::OnPaint()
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
    dc.TextOutW(kPad + 4, 6, L"Học tập");
    dc.SelectObject(old);
}

HBRUSH CStudyView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(pWnd == &m_examInfo || pWnd == &m_tStatus ? kMuted : kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

void CStudyView::OnPageLog() { SetPage(false); }
void CStudyView::OnPageExams() { SetPage(true); }

BOOL CStudyView::PreTranslateMessage(MSG* pMsg)
{
    // Enter trong ô ghi nhanh -> ghi buổi học.
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN &&
        (pMsg->hwnd == m_qMinutes.GetSafeHwnd() || pMsg->hwnd == m_qTime.GetSafeHwnd() || pMsg->hwnd == m_qNote.GetSafeHwnd())) {
        QuickLog();
        return TRUE;
    }
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN && pMsg->hwnd == m_tMinutes.GetSafeHwnd()) {
        StartTimer();
        return TRUE;
    }
    return CWnd::PreTranslateMessage(pMsg);
}

// ===========================================================================
// Dữ liệu
// ===========================================================================

void CStudyView::Reload()
{
    m_svc.Core().Ui().RunGuarded(L"tải dữ liệu học tập", [&] {
        FillQuickSubjects();
        FillLog();
        FillExams();
    });
    UpdateButtons();
}

void CStudyView::FillQuickSubjects()
{
    const auto keep = SubjectComboId(m_qSubject);
    FillSubjectCombo(m_qSubject, m_svc.Subjects(false), keep);
    if (!m_qDate.GetSafeHwnd())
        return;
    SYSTEMTIME st{};
    if (m_qDate.GetTime(&st) != GDT_VALID || st.wYear < 2000)
        SetDtpDate(&m_qDate, Date::Today());
}

void CStudyView::FillLog()
{
    const Date today = Date::Today();
    const auto subjects = m_svc.Subjects(true);
    auto subject = [&](int64_t id) -> const Subject* {
        for (const auto& s : subjects)
            if (s.id == id)
                return &s;
        return nullptr;
    };

    // ---- thống kê
    CStatsPanel::Data d;
    d.streak = m_svc.Streak();
    d.maxMissed = m_svc.MaxMissedDays();
    d.heat = m_svc.SecondsByDay(today.AddDays(-7 * 21), today);
    // "Tuần này": từ thứ Hai của tuần hiện tại đến hôm nay (DayOfWeek: 0 = Chủ nhật)
    for (const auto& kv : m_svc.SecondsByDay(today.AddDays(-((today.DayOfWeek() + 6) % 7)), today))
        d.weekSeconds += kv.second;
    for (const auto& kv : m_svc.SecondsByDay(today.FirstOfMonth(), today))
        d.monthSeconds += kv.second;
    for (const auto& kv : m_svc.SecondsBySubject(today.FirstOfMonth(), today))
        if (const Subject* s = subject(kv.first))
            d.subjects.push_back({ s->name, s->color, kv.second });
    std::sort(d.subjects.begin(), d.subjects.end(), [](const auto& a, const auto& b) { return a.seconds > b.seconds; });
    d.hours = m_svc.SecondsByHour(today.AddDays(-89), today);
    m_stats.SetData(std::move(d));

    // ---- biểu đồ 30 ngày: cột theo môn
    one::ChartModel m;
    m.title = L"Thời gian học 30 ngày qua";
    m.xAxis = one::AxisKind::Date;
    m.yFormat = one::ValueFmt::Seconds;
    const Date from = today.AddDays(-29);
    std::map<int64_t, std::map<int64_t, int>> bySubjectDay;
    int dailyGoal = 0;
    for (const auto& s : m_svc.Sessions(from, today))
        bySubjectDay[s.subjectId][s.date.ToSerial()] += s.seconds;
    for (const auto& s : subjects)
        if (!s.archived && s.dailyGoal)
            dailyGoal += *s.dailyGoal;
    for (const auto& [sid, days] : bySubjectDay) {
        const Subject* s = subject(sid);
        one::ChartSeries series;
        series.name = s ? s->name : L"?";
        series.color = s ? one::RgbIntToColorRef(s->color) : RGB(128, 128, 128);
        series.kind = one::SeriesKind::Bar;
        for (const auto& [day, secs] : days)
            series.points.push_back({ static_cast<double>(day), static_cast<double>(secs), L"", false });
        m.series.push_back(std::move(series));
    }
    if (dailyGoal > 0)
        m.targets.push_back({ static_cast<double>(dailyGoal) * 60.0, L"Mục tiêu " + FormatDuration(dailyGoal * 60) + L"/ngày", RGB(217, 48, 37) });   // mục tiêu môn tính bằng phút
    m.markers.push_back({ static_cast<double>(from.ToSerial()) - 0.5, L"", RGB(255, 255, 255) });
    m.markers.push_back({ static_cast<double>(today.ToSerial()) + 0.5, L"", RGB(255, 255, 255) });
    m_logChart->SetModel(m);

    // ---- danh sách buổi học
    const int64_t keep = SelectedId(m_sessions);
    m_sessions.SetRedraw(FALSE);
    m_sessions.DeleteAllItems();
    int row = 0;
    for (const auto& s : m_svc.Sessions(today.AddDays(-365), std::nullopt)) {
        const Subject* sub = subject(s.subjectId);
        m_sessions.InsertItem(row, s.date.ToDisplay().c_str());
        m_sessions.SetItemData(row, static_cast<DWORD_PTR>(s.id));
        m_sessions.SetItemText(row, 1, s.startMinute ? FormatClock(*s.startMinute).c_str() : L"");
        m_sessions.SetItemText(row, 2, sub ? sub->name.c_str() : L"?");
        m_sessions.SetItemText(row, 3, FormatDuration(s.seconds).c_str());
        m_sessions.SetItemText(row, 4, s.note.c_str());
        if (s.id == keep)
            m_sessions.SetItemState(row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        if (++row >= 500)
            break;
    }
    m_sessions.SetRedraw(TRUE);
}

std::optional<Exam> CStudyView::CurrentExam()
{
    const int s = m_examCombo.GetCurSel();
    if (s < 0 || s >= static_cast<int>(m_exams.size()))
        return std::nullopt;
    return m_exams[static_cast<size_t>(s)];
}

void CStudyView::FillExams()
{
    const auto keep = CurrentExam();
    m_exams = m_svc.Exams(true);
    m_examCombo.ResetContent();
    int sel = m_exams.empty() ? -1 : 0;
    for (size_t i = 0; i < m_exams.size(); ++i) {
        m_examCombo.AddString((m_exams[i].name + (m_exams[i].archived ? L" (ngừng)" : L"")).c_str());
        if (keep && keep->id == m_exams[i].id)
            sel = static_cast<int>(i);
    }
    m_examCombo.SetCurSel(sel);
    OnExamChange();
}

void CStudyView::OnExamChange()
{
    const auto exam = CurrentExam();
    // cột danh sách theo kỹ năng của kỳ thi
    while (m_attempts.GetHeaderCtrl() && m_attempts.GetHeaderCtrl()->GetItemCount() > 0)
        m_attempts.DeleteColumn(0);
    m_attempts.DeleteAllItems();
    one::ChartModel m;
    if (!exam) {
        m_examInfo.SetWindowTextW(L"Chưa có kỳ thi nào. Bấm \"+ Kỳ thi\" hoặc nạp dữ liệu mẫu.");
        m_examChart->SetModel(m);
        UpdateButtons();
        return;
    }
    int col = 0;
    m_attempts.InsertColumn(col++, L"Ngày", LVCFMT_LEFT, 90);
    m_attempts.InsertColumn(col++, L"Loại", LVCFMT_LEFT, 70);
    for (const auto& k : exam->skills)
        m_attempts.InsertColumn(col++, k.name.c_str(), LVCFMT_RIGHT, 80);
    m_attempts.InsertColumn(col++, L"Tổng", LVCFMT_RIGHT, 70);
    m_attempts.InsertColumn(col++, L"So với mục tiêu", LVCFMT_RIGHT, 110);
    m_attempts.InsertColumn(col++, L"Nguồn / ghi chú", LVCFMT_LEFT, 260);

    const auto attempts = m_svc.Attempts(exam->id);
    m.title = exam->name;
    m.xAxis = one::AxisKind::Date;
    m.yFormat = one::ValueFmt::Score;
    m.yMin = exam->totalMin;
    m.yMax = exam->totalMax;
    one::ChartSeries total;
    total.name = L"Tổng";
    total.color = RGB(32, 33, 36);
    std::vector<one::ChartSeries> skillSeries;
    // Tổng là cộng điểm: kỹ năng có thang khác tổng -> vẽ kỹ năng sẽ làm biểu đồ khó đọc; chỉ vẽ kỹ năng khi cùng thang.
    const bool sameScale = exam->mode != TotalMode::Sum;
    for (size_t i = 0; i < exam->skills.size(); ++i) {
        one::ChartSeries s;
        s.name = exam->skills[i].name;
        s.color = kPalette[i % std::size(kPalette)];
        s.dashed = true;
        skillSeries.push_back(std::move(s));
    }
    std::optional<double> latest;
    int row = 0;
    for (const auto& a : attempts) {
        const auto t = ComputeTotal(*exam, a);
        const double x = static_cast<double>(a.date.ToSerial());
        const std::wstring lbl = KindLabel(a.kind) + (a.source.empty() ? L"" : L" · " + a.source);
        if (t) {
            total.points.push_back({ x, *t, lbl, a.kind == AttemptKind::Mock });
            latest = t;
        }
        for (size_t i = 0; i < exam->skills.size(); ++i) {
            auto f = a.scores.find(exam->skills[i].id);
            if (f != a.scores.end())
                skillSeries[i].points.push_back({ x, f->second, lbl, a.kind == AttemptKind::Mock });
        }
        // danh sách (mới nhất ở trên)
        m_attempts.InsertItem(0, a.date.ToDisplay().c_str());
        m_attempts.SetItemData(0, static_cast<DWORD_PTR>(a.id));
        int c = 1;
        m_attempts.SetItemText(0, c++, KindLabel(a.kind).c_str());
        for (const auto& k : exam->skills) {
            auto f = a.scores.find(k.id);
            m_attempts.SetItemText(0, c++, f != a.scores.end() ? FormatScore(f->second).c_str() : L"");
        }
        m_attempts.SetItemText(0, c++, t ? FormatScore(*t).c_str() : L"?");
        if (t && exam->target) {
            const double diff = *t - *exam->target;
            m_attempts.SetItemText(0, c, ((diff >= 0 ? L"+" : L"") + FormatScore(diff)).c_str());
        }
        ++c;
        std::wstring note = a.source;
        if (!a.note.empty())
            note += (note.empty() ? L"" : L" — ") + a.note;
        m_attempts.SetItemText(0, c, note.c_str());
        ++row;
    }
    m.series.push_back(std::move(total));
    if (sameScale)
        for (auto& s : skillSeries)
            m.series.push_back(std::move(s));
    if (exam->target)
        m.targets.push_back({ *exam->target, L"Mục tiêu " + FormatScore(*exam->target), RGB(217, 48, 37) });
    if (exam->targetDate)
        m.markers.push_back({ static_cast<double>(exam->targetDate->ToSerial()), L"Hạn " + exam->targetDate->ToDisplay(),
                              RGB(217, 48, 37) });
    m.markers.push_back({ static_cast<double>(Date::Today().ToSerial()), L"Hôm nay", RGB(95, 99, 104) });
    m_examChart->SetModel(m);

    std::wstring info = ModeLabel(exam->mode) + L" · thang " + FormatScore(exam->totalMin) + L"–" + FormatScore(exam->totalMax);
    if (exam->target)
        info += L" · mục tiêu " + FormatScore(*exam->target);
    if (exam->targetDate) {
        const int64_t days = exam->targetDate->ToSerial() - Date::Today().ToSerial();
        info += L" trước " + exam->targetDate->ToDisplay() + (days >= 0 ? L" (còn " + std::to_wstring(days) + L" ngày)" : L" (đã qua)");
    }
    if (latest && exam->target)
        info += L" · gần nhất " + FormatScore(*latest) + (*latest >= *exam->target ? L" ✓ đạt" : L" — còn thiếu " +
                                                                                       FormatScore(*exam->target - *latest));
    info += L" · " + std::to_wstring(attempts.size()) + L" lần thi" + (sameScale ? L"" : L" (biểu đồ hiện điểm tổng; điểm kỹ năng ở bảng)");
    m_examInfo.SetWindowTextW(info.c_str());
    UpdateButtons();
}

int64_t CStudyView::SelectedId(CListCtrl& list)
{
    if (!list.GetSafeHwnd())
        return 0;
    const int s = list.GetNextItem(-1, LVNI_SELECTED);
    return s >= 0 ? static_cast<int64_t>(list.GetItemData(s)) : 0;
}

void CStudyView::UpdateButtons()
{
    auto enable = [&](UINT id, bool on) {
        if (CWnd* w = GetDlgItem(id))
            w->EnableWindow(on);
    };
    enable(ID_ST_SESSION_EDIT, SelectedId(m_sessions) != 0);
    enable(ID_ST_SESSION_DELETE, SelectedId(m_sessions) != 0);
    const bool hasExam = CurrentExam().has_value();
    enable(ID_ST_EXAM_EDIT, hasExam);
    enable(ID_ST_EXAM_DELETE, hasExam);
    enable(ID_ST_ATTEMPT_ADD, hasExam);
    enable(ID_ST_ATTEMPT_EDIT, SelectedId(m_attempts) != 0);
    enable(ID_ST_ATTEMPT_DELETE, SelectedId(m_attempts) != 0);
}

void CStudyView::Navigate(const one::ViewRequest& request)
{
    if (!request.args.is_object())
        return;
    if (one::JsonGetWString(request.args, "page") == L"exams") {
        const std::wstring uid = one::JsonGetWString(request.args, "select");
        for (size_t i = 0; i < m_exams.size(); ++i)
            if (m_exams[i].uid == uid)
                m_examCombo.SetCurSel(static_cast<int>(i));
        OnExamChange();
        SetPage(true);
    }
}

void CStudyView::OnListDblClk(UINT id, NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (id == IDC_SV_SESSIONS)
        EditSession();
    else
        EditAttempt(false);
}

void CStudyView::OnListChanged(UINT, NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    UpdateButtons();
}

void CStudyView::OnListCustomDraw(UINT id, NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && id == IDC_SV_ATTEMPTS) {
        if (m_attempts.GetItemText(static_cast<int>(cd->nmcd.dwItemSpec), 1) == KindLabel(AttemptKind::Official).c_str())
            cd->clrText = RGB(24, 128, 56);
    }
}

// ===========================================================================
// Lệnh
// ===========================================================================

void CStudyView::OnCommandRange(UINT id)
{
    switch (id) {
    case ID_ST_LOG: QuickLog(); break;
    case ID_ST_TIMER_START: StartTimer(); break;
    case ID_ST_SESSION_EDIT: EditSession(); break;
    case ID_ST_SESSION_DELETE: DeleteSession(); break;
    case ID_ST_SUBJECTS: m_svc.Core().Ui().EditLookup(m_svc.SubjectLookup()); break;
    case ID_ST_HISTORY: {
        one::ChangeQuery q;
        q.moduleId = kModuleId;
        m_svc.Core().Ui().ShowHistory(L"Lịch sử — Học tập", q, m_svc.HistoryDescriber());
        break;
    }
    case ID_ST_EXAM_ADD: EditExam(true); break;
    case ID_ST_EXAM_EDIT: EditExam(false); break;
    case ID_ST_EXAM_DELETE: DeleteExam(); break;
    case ID_ST_ATTEMPT_ADD: EditAttempt(true); break;
    case ID_ST_ATTEMPT_EDIT: EditAttempt(false); break;
    case ID_ST_ATTEMPT_DELETE: DeleteAttempt(); break;
    default: break;
    }
    UpdateButtons();
}

void CStudyView::QuickLog()
{
    CString t;
    m_qMinutes.GetWindowTextW(t);
    auto seconds = ParseDuration(t.GetString());
    if (!seconds) {
        AfxMessageBox(L"Nhập thời gian học, ví dụ 45 (phút), 30s, 1p30s, 1h30.", MB_ICONINFORMATION);
        m_qMinutes.SetFocus();
        return;
    }
    const auto subject = SubjectComboId(m_qSubject);
    if (!subject) {
        AfxMessageBox(L"Chưa có môn học. Bấm \"Môn học...\" để thêm.", MB_ICONINFORMATION);
        return;
    }
    CString clock;
    m_qTime.GetWindowTextW(clock);
    clock.Trim();
    std::optional<int> startMinute;
    if (!clock.IsEmpty()) {
        startMinute = ParseClock(clock.GetString());
        if (!startMinute) {
            AfxMessageBox(L"Giờ bắt đầu chưa đúng. Nhập dạng 20:30, 20h30 hoặc để trống nếu không nhớ.", MB_ICONINFORMATION);
            m_qTime.SetFocus();
            return;
        }
    }
    Session s;
    s.startMinute = startMinute;
    s.date = GetDtpDate(&m_qDate);
    s.subjectId = *subject;
    s.seconds = *seconds;
    CString note;
    m_qNote.GetWindowTextW(note);
    note.Trim();
    s.note = note.GetString();
    if (m_svc.Core().Ui().RunGuarded(L"ghi buổi học", [&] { m_svc.SaveSession(s); })) {
        m_qMinutes.SetWindowTextW(L"");
        m_qTime.SetWindowTextW(L"");
        m_qNote.SetWindowTextW(L"");
        const StreakInfo st = m_svc.Streak();
        m_svc.Core().Ui().SetStatusText(L"Đã ghi " + FormatDuration(*seconds) + L". Hôm nay: " + FormatDuration(st.todaySeconds) +
                                        L" · chuỗi " + std::to_wstring(st.current) + L" ngày.");
        m_qMinutes.SetFocus();
    }
}

void CStudyView::StartTimer()
{
    CString t;
    m_tMinutes.GetWindowTextW(t);
    auto seconds = ParseDuration(t.GetString());
    if (!seconds) {
        AfxMessageBox(L"Nhập thời gian đếm ngược, ví dụ 25 (phút), 90s, 1p30s, 1h30.", MB_ICONINFORMATION);
        m_tMinutes.SetFocus();
        return;
    }
    const auto subject = SubjectComboId(m_qSubject);
    if (!subject) {
        AfxMessageBox(L"Chưa có môn học. Bấm \"Môn học...\" để thêm.", MB_ICONINFORMATION);
        return;
    }
    CString note;
    m_qNote.GetWindowTextW(note);
    note.Trim();
    if (m_timer.Start(*subject, *seconds, note.GetString()))
        m_qNote.SetWindowTextW(L"");
}

void CStudyView::EditSession()
{
    auto s = m_svc.GetSession(SelectedId(m_sessions));
    if (!s)
        return;
    CSessionDlg dlg(m_svc, *s, this);
    dlg.DoModal();
}

void CStudyView::DeleteSession()
{
    auto s = m_svc.GetSession(SelectedId(m_sessions));
    if (!s)
        return;
    if (AfxMessageBox((L"Xóa buổi học " + s->date.ToDisplay() + L" (" + FormatDuration(s->seconds) + L")?").c_str(),
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa buổi học", [&] { m_svc.DeleteSession(s->id); });
}

void CStudyView::EditExam(bool create)
{
    Exam e;
    if (!create) {
        auto cur = CurrentExam();
        if (!cur)
            return;
        e = *cur;
    }
    CExamDlg dlg(m_svc, e, this);
    if (dlg.DoModal() == IDOK) {
        for (size_t i = 0; i < m_exams.size(); ++i)
            if (m_exams[i].id == e.id) {
                m_examCombo.SetCurSel(static_cast<int>(i));
                OnExamChange();
            }
    }
}

void CStudyView::DeleteExam()
{
    auto e = CurrentExam();
    if (!e)
        return;
    const auto n = m_svc.Attempts(e->id).size();
    if (AfxMessageBox((L"Xóa kỳ thi \"" + e->name + L"\" cùng " + std::to_wstring(n) + L" lần thi đã nhập?").c_str(),
                      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa kỳ thi", [&] { m_svc.DeleteExam(e->id); });
}

void CStudyView::EditAttempt(bool create)
{
    auto e = CurrentExam();
    if (!e)
        return;
    Attempt a;
    if (create) {
        a.examId = e->id;
        a.date = Date::Today();
    } else {
        auto x = m_svc.GetAttempt(SelectedId(m_attempts));
        if (!x)
            return;
        a = *x;
    }
    CAttemptDlg dlg(m_svc, *e, a, this);
    dlg.DoModal();
}

void CStudyView::DeleteAttempt()
{
    auto a = m_svc.GetAttempt(SelectedId(m_attempts));
    if (!a)
        return;
    if (AfxMessageBox((L"Xóa lần thi ngày " + a->date.ToDisplay() + L"?").c_str(), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    m_svc.Core().Ui().RunGuarded(L"xóa điểm thi", [&] { m_svc.DeleteAttempt(a->id); });
}

} // namespace study
