// Module Nhật ký & cảm xúc: mỗi ngày chấm tâm trạng, 3 điều biết ơn, bài học, nhật ký tự do; biểu đồ tâm trạng,
// chuỗi ngày viết, nhắc viết buổi tối. Toàn bộ module gói trong một file (ví dụ module nhỏ).
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/IChartView.h"
#include "Modules/Journal/JournalRes.h"

namespace journal {

using one::Date;
inline constexpr wchar_t kModuleId[] = L"journal";
const wchar_t* const kMoodText[] = { L"", L"😞 Tệ", L"😕 Kém", L"😐 Bình thường", L"🙂 Tốt", L"😄 Tuyệt" };

struct Entry {
    Date         date;
    int          mood = 0;   // 0 = chưa chấm
    std::wstring g1, g2, g3, lesson, body;
    bool         exists = false;
};

// ---------------------------------------------------------------------------
class JournalService {
public:
    explicit JournalService(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    Entry Get(const Date& d)
    {
        Entry e;
        e.date = d;
        auto st = core_.Db().Prepare(
            "SELECT mood, COALESCE(g1,''), COALESCE(g2,''), COALESCE(g3,''), COALESCE(lesson,''), COALESCE(body,'') "
            "FROM journal_entries WHERE entry_date = ?1");
        st->BindDate(1, d);
        if (st->Step()) {
            e.exists = true;
            e.mood = st->GetInt(0);
            e.g1 = st->GetText(1);
            e.g2 = st->GetText(2);
            e.g3 = st->GetText(3);
            e.lesson = st->GetText(4);
            e.body = st->GetText(5);
        }
        return e;
    }

    void Save(const Entry& e)
    {
        const bool empty = !e.mood && e.g1.empty() && e.g2.empty() && e.g3.empty() && e.lesson.empty() && e.body.empty();
        if (empty) {
            auto del = core_.Db().Prepare("DELETE FROM journal_entries WHERE entry_date = ?1");
            del->BindDate(1, e.date);
            del->Step();
        } else {
            auto st = core_.Db().Prepare(
                "INSERT INTO journal_entries(entry_date, mood, g1, g2, g3, lesson, body, updated_at) "
                "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8) ON CONFLICT(entry_date) DO UPDATE SET mood = excluded.mood, "
                "g1 = excluded.g1, g2 = excluded.g2, g3 = excluded.g3, lesson = excluded.lesson, body = excluded.body, "
                "updated_at = excluded.updated_at");
            st->BindDate(1, e.date).Bind(2, e.mood).Bind(3, e.g1).Bind(4, e.g2).Bind(5, e.g3).Bind(6, e.lesson)
                .Bind(7, e.body).Bind(8, one::NowIso());
            st->Step();
        }
        core_.Events().Publish({ "journal.saved", L"", one::Json{ { "date", e.date.ToIso() } } });
    }

    std::map<int64_t, int> Moods(const Date& from, const Date& to)
    {
        std::map<int64_t, int> r;
        auto st = core_.Db().Prepare("SELECT entry_date, mood FROM journal_entries WHERE entry_date BETWEEN ?1 AND ?2");
        st->BindDate(1, from).BindDate(2, to);
        while (st->Step())
            if (auto d = Date::Parse(st->GetUtf8(0)))
                r[d->ToSerial()] = st->GetInt(1);
        return r;
    }

    int Streak()
    {
        const Date today = Date::Today();
        const auto m = Moods(today.AddDays(-400), today);
        int64_t s = today.ToSerial();
        if (!m.count(s))
            --s;   // hôm nay chưa viết chưa làm đứt chuỗi
        int n = 0;
        while (m.count(s)) {
            ++n;
            --s;
        }
        return n;
    }

    int ReminderMinute()
    {
        const std::wstring t = core_.Settings().GetString("reminder.time", L"22:00");
        const int h = _wtoi(t.c_str()), mi = t.size() >= 5 ? _wtoi(t.c_str() + 3) : 0;
        return (h >= 0 && h < 24 && mi >= 0 && mi < 60) ? h * 60 + mi : 22 * 60;
    }

    void SyncReminder()
    {
        if (!core_.Settings().GetBool("reminder.enabled", true)) {
            core_.Reminders().Remove(L"daily");
            return;
        }
        one::ReminderSpec s;
        s.refKey = L"daily";
        s.title = L"Viết nhật ký hôm nay";
        s.message = L"Dành 3 phút: hôm nay bạn thấy thế nào, 3 điều biết ơn và 1 bài học.";
        s.kind = one::ReminderKind::Daily;
        s.date = Date::Today();
        s.minuteOfDay = ReminderMinute();
        s.onClick = one::OpenTarget{ kModuleId, {} };
        core_.Reminders().Upsert(s);
    }

    void ImportJson(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep)
    {
        one::JsonReader r(rep);
        if (!data.is_object()) {
            r.Fail("data", L"phải là object");
            return;
        }
        r.CheckKeys(data, "data", { "entries" });
        if (opt.mode == one::ImportMode::Replace) {
            rep.removed += static_cast<int>(one::QueryInt(core_.Db(), "SELECT COUNT(*) FROM journal_entries"));
            core_.Db().Exec("DELETE FROM journal_entries;");
        }
        if (const one::Json* arr = r.Array(data, "entries", "data")) {
            for (size_t i = 0; i < arr->size(); ++i) {
                const one::Json& o = (*arr)[i];
                const std::string p = "data.entries[" + std::to_string(i) + "]";
                r.CheckKeys(o, p, { "date", "mood", "gratitude", "lesson", "body" });
                auto d = r.DateIso(o, "date", p, true);
                if (!d)
                    continue;
                Entry e;
                e.date = *d;
                e.mood = static_cast<int>(r.Int(o, "mood", p, 0, 5).value_or(0));
                if (o.contains("gratitude") && o["gratitude"].is_array()) {
                    std::wstring* g[] = { &e.g1, &e.g2, &e.g3 };
                    for (size_t k = 0; k < 3 && k < o["gratitude"].size(); ++k)
                        if (o["gratitude"][k].is_string())
                            *g[k] = one::FromUtf8(o["gratitude"][k].get<std::string>());
                }
                e.lesson = r.Str(o, "lesson", p).value_or(L"");
                e.body = r.Str(o, "body", p).value_or(L"");
                Save(e);
                ++rep.added;
            }
        }
    }

    one::Json ExportJson()
    {
        one::Json arr = one::Json::array();
        auto st = core_.Db().Prepare(
            "SELECT entry_date, mood, COALESCE(g1,''), COALESCE(g2,''), COALESCE(g3,''), COALESCE(lesson,''), COALESCE(body,'') "
            "FROM journal_entries ORDER BY entry_date");
        while (st->Step()) {
            one::Json o{ { "date", st->GetUtf8(0) }, { "mood", st->GetInt(1) } };
            one::Json g = one::Json::array();
            for (int k = 2; k <= 4; ++k)
                if (!st->GetUtf8(k).empty())
                    g.push_back(st->GetUtf8(k));
            if (!g.empty())
                o["gratitude"] = g;
            if (!st->GetUtf8(5).empty())
                o["lesson"] = st->GetUtf8(5);
            if (!st->GetUtf8(6).empty())
                o["body"] = st->GetUtf8(6);
            arr.push_back(std::move(o));
        }
        return one::Json{ { "entries", std::move(arr) } };
    }

private:
    one::ICoreServices& core_;
};

// ---------------------------------------------------------------------------
namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kPurple = RGB(147, 52, 230);
const int kPad = 8;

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

std::wstring Txt(CWnd& w)
{
    CString s;
    w.GetWindowTextW(s);
    s.Trim();
    return s.GetString();
}
} // namespace

class CJournalView : public CWnd, public one::IModuleView {
public:
    explicit CJournalView(JournalService& svc) : m_svc(svc), m_date(Date::Today()) {}
    ~CJournalView() override
    {
        m_sub.Reset();
        if (GetSafeHwnd())
            DestroyWindow();
    }

    BOOL CreateView(CWnd* parent)
    {
        const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
        if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
            return FALSE;
        auto button = [&](UINT id, const wchar_t* t, DWORD style) {
            auto b = std::make_unique<CButton>();
            b->Create(t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(), this, id);
            b->SetFont(&Font());
            m_buttons.push_back(std::move(b));
        };
        button(ID_JR_PREV, L"◀", BS_PUSHBUTTON);
        m_dateCtrl.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(), this, IDC_JR_DATE);
        m_dateCtrl.SetFont(&Font());
        m_dateCtrl.SetFormat(L"dd/MM/yyyy");
        button(ID_JR_NEXT, L"▶", BS_PUSHBUTTON);
        button(ID_JR_TODAY, L"Hôm nay", BS_PUSHBUTTON);
        button(ID_JR_SAVE, L"Lưu (Ctrl+S)", BS_PUSHBUTTON);
        for (int i = 1; i <= 5; ++i)
            button(IDC_JR_MOOD_FIRST + i - 1, kMoodText[i], BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 1 ? WS_GROUP : 0));
        const wchar_t* labels[] = { L"Hôm nay bạn thấy thế nào?", L"3 điều biết ơn hôm nay", L"Bài học / điều muốn làm tốt hơn",
                                    L"Nhật ký tự do" };
        for (int i = 0; i < 4; ++i) {
            auto l = std::make_unique<CStatic>();
            l->Create(labels[i], WS_CHILD | WS_VISIBLE | SS_LEFT, CRect(), this, IDC_JR_LABEL_FIRST + i);
            l->SetFont(&Bold());
            m_labels.push_back(std::move(l));
        }
        auto edit = [&](CEdit& e, UINT id, DWORD extra, const wchar_t* cue) {
            e.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | extra, CRect(), this, id);
            e.SetFont(&Font());
            if (cue)
                e.SetCueBanner(cue);
        };
        edit(m_g[0], IDC_JR_G1, ES_AUTOHSCROLL, L"1. ...");
        edit(m_g[1], IDC_JR_G2, ES_AUTOHSCROLL, L"2. ...");
        edit(m_g[2], IDC_JR_G3, ES_AUTOHSCROLL, L"3. ...");
        edit(m_lesson, IDC_JR_LESSON, ES_AUTOHSCROLL, L"Điều học được, hoặc ngày mai sẽ làm khác đi điều gì");
        edit(m_body, IDC_JR_BODY, ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL, nullptr);
        m_stats.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_JR_STATS);
        m_stats.SetFont(&Font());
        m_chart = m_svc.Core().Ui().CreateChart(this, IDC_JR_CHART);
        m_chart->SetEmptyText(L"Chấm tâm trạng mỗi ngày để thấy biểu đồ.");
        m_chart->GetWnd()->ShowWindow(SW_SHOW);
        m_sub = m_svc.Core().Events().Subscribe("journal.*", [this](const one::Event&) {
            if (GetSafeHwnd() && !m_saving)
                FillStats();
        });
        LoadDay(m_date);
        return TRUE;
    }

    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override { return L"Nhật ký"; }
    void         Reload() override { LoadDay(m_date); }
    bool         CanClose() override
    {
        SaveIfDirty();
        return true;
    }
    BOOL PreTranslateMessage(MSG* pMsg) override
    {
        if (pMsg->message == WM_KEYDOWN && pMsg->wParam == 'S' && (::GetKeyState(VK_CONTROL) & 0x8000)) {
            Save();
            return TRUE;
        }
        return CWnd::PreTranslateMessage(pMsg);
    }

protected:
    afx_msg void OnSize(UINT t, int cx, int cy)
    {
        CWnd::OnSize(t, cx, cy);
        Layout();
    }
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnPaint()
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
        dc.TextOutW(kPad + 4, 6, L"Nhật ký & cảm xúc");
        dc.SelectObject(old);
    }
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
    {
        if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
            pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
            pDC->SetTextColor(pWnd == &m_stats ? kMuted : kText);
            return ::GetSysColorBrush(COLOR_WINDOW);
        }
        return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
    }
    afx_msg void OnCmd(UINT id)
    {
        switch (id) {
        case ID_JR_PREV: Go(m_date.AddDays(-1)); break;
        case ID_JR_NEXT: Go(m_date.AddDays(1)); break;
        case ID_JR_TODAY: Go(Date::Today()); break;
        case ID_JR_SAVE: Save(); break;
        default: break;
        }
    }
    afx_msg void OnDate(NMHDR*, LRESULT* r)
    {
        *r = 0;
        if (m_loading)
            return;
        SYSTEMTIME st{};
        m_dateCtrl.GetTime(&st);
        Go(Date(st.wYear, st.wMonth, st.wDay));
    }
    afx_msg void OnChange()
    {
        if (!m_loading)
            m_dirty = true;
    }
    afx_msg void OnChangeRange(UINT) { OnChange(); }
    DECLARE_MESSAGE_MAP()

private:
    void Go(const Date& d)
    {
        SaveIfDirty();
        LoadDay(d);
    }

    void LoadDay(const Date& d)
    {
        m_loading = true;
        m_date = d;
        SYSTEMTIME st{};
        st.wYear = static_cast<WORD>(d.y);
        st.wMonth = static_cast<WORD>(d.m);
        st.wDay = static_cast<WORD>(d.d);
        m_dateCtrl.SetTime(&st);
        Entry e;
        m_svc.Core().Ui().RunGuarded(L"tải nhật ký", [&] { e = m_svc.Get(d); });
        for (int i = 1; i <= 5; ++i)
            static_cast<CButton*>(GetDlgItem(IDC_JR_MOOD_FIRST + i - 1))->SetCheck(e.mood == i ? BST_CHECKED : BST_UNCHECKED);
        m_g[0].SetWindowTextW(e.g1.c_str());
        m_g[1].SetWindowTextW(e.g2.c_str());
        m_g[2].SetWindowTextW(e.g3.c_str());
        m_lesson.SetWindowTextW(e.lesson.c_str());
        m_body.SetWindowTextW(e.body.c_str());
        m_loading = false;
        m_dirty = false;
        FillStats();
    }

    void SaveIfDirty()
    {
        if (m_dirty)
            Save();
    }

    void Save()
    {
        Entry e;
        e.date = m_date;
        for (int i = 1; i <= 5; ++i)
            if (static_cast<CButton*>(GetDlgItem(IDC_JR_MOOD_FIRST + i - 1))->GetCheck() == BST_CHECKED)
                e.mood = i;
        e.g1 = Txt(m_g[0]);
        e.g2 = Txt(m_g[1]);
        e.g3 = Txt(m_g[2]);
        e.lesson = Txt(m_lesson);
        e.body = Txt(m_body);
        m_saving = true;
        if (m_svc.Core().Ui().RunGuarded(L"lưu nhật ký", [&] { m_svc.Save(e); })) {
            m_dirty = false;
            m_svc.Core().Ui().SetStatusText(L"Đã lưu nhật ký ngày " + m_date.ToDisplay());
        }
        m_saving = false;
        FillStats();
    }

    void FillStats()
    {
        const Date today = Date::Today();
        std::map<int64_t, int> moods;
        int streak = 0;
        m_svc.Core().Ui().RunGuarded(L"tính thống kê nhật ký", [&] {
            moods = m_svc.Moods(today.AddDays(-89), today);
            streak = m_svc.Streak();
        });
        auto avg = [&](int days) {
            int sum = 0, n = 0;
            for (const auto& kv : moods)
                if (kv.first > today.ToSerial() - days && kv.second > 0) {
                    sum += kv.second;
                    ++n;
                }
            return n ? static_cast<double>(sum) / n : 0.0;
        };
        wchar_t buf[256];
        swprintf_s(buf, L"Chuỗi ngày viết: %d ngày · tâm trạng TB 7 ngày: %.1f/5 · 30 ngày: %.1f/5 · đã viết %d/30 ngày gần đây",
                   streak, avg(7), avg(30),
                   static_cast<int>(std::count_if(moods.begin(), moods.end(),
                                                  [&](const auto& kv) { return kv.first > today.ToSerial() - 30; })));
        m_stats.SetWindowTextW(buf);
        one::ChartModel m;
        m.title = L"Tâm trạng 30 ngày";
        m.xAxis = one::AxisKind::Date;
        m.yMin = 0;
        m.yMax = 5;
        m.xMin = static_cast<double>(today.AddDays(-29).ToSerial());
        m.xMax = static_cast<double>(today.ToSerial());
        one::ChartSeries s;
        s.name = L"Tâm trạng (1–5)";
        s.color = kPurple;
        for (const auto& kv : moods)
            if (kv.first > today.ToSerial() - 30 && kv.second > 0)
                s.points.push_back({ static_cast<double>(kv.first), static_cast<double>(kv.second), kMoodText[kv.second], false });
        if (!s.points.empty())
            m.series.push_back(std::move(s));
        m.targets.push_back({ 3, L"Bình thường", RGB(189, 193, 198) });
        m_chart->SetModel(m);
    }

    void Layout()
    {
        if (!m_body.GetSafeHwnd())
            return;
        CRect rc;
        GetClientRect(&rc);
        CClientDC dc(this);
        CFont* old = dc.SelectObject(&Big());
        const int headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
        dc.SelectObject(&Font());
        const int lineH = dc.GetTextExtent(L"Ág").cy;
        const int btnH = lineH + 10;
        int x = kPad, y = headerH;
        auto w = [&](UINT id) {
            CString t;
            GetDlgItem(id)->GetWindowTextW(t);
            return dc.GetTextExtent(t).cx + 24;
        };
        GetDlgItem(ID_JR_PREV)->MoveWindow(x, y, btnH + 6, btnH);
        x += btnH + 10;
        m_dateCtrl.MoveWindow(x, y, 110, btnH);
        x += 114;
        GetDlgItem(ID_JR_NEXT)->MoveWindow(x, y, btnH + 6, btnH);
        x += btnH + 10;
        for (UINT id : { ID_JR_TODAY, ID_JR_SAVE }) {
            GetDlgItem(id)->MoveWindow(x, y, w(id), btnH);
            x += w(id) + 4;
        }
        y += btnH + 6;
        m_stats.MoveWindow(kPad, y, rc.Width() - 2 * kPad, lineH + 4);
        y += lineH + 10;
        const int leftW = (std::max)(320, (rc.Width() - 3 * kPad) * 55 / 100);
        int ly = y;
        m_labels[0]->MoveWindow(kPad, ly, leftW, lineH + 4);
        ly += lineH + 6;
        x = kPad;
        for (int i = 0; i < 5; ++i) {
            const UINT id = IDC_JR_MOOD_FIRST + i;
            GetDlgItem(id)->MoveWindow(x, ly, w(id), btnH + 4);
            x += w(id) + 4;
        }
        ly += btnH + 14;
        m_labels[1]->MoveWindow(kPad, ly, leftW, lineH + 4);
        ly += lineH + 6;
        for (auto& g : m_g) {
            g.MoveWindow(kPad, ly, leftW, btnH);
            ly += btnH + 4;
        }
        ly += 8;
        m_labels[2]->MoveWindow(kPad, ly, leftW, lineH + 4);
        ly += lineH + 6;
        m_lesson.MoveWindow(kPad, ly, leftW, btnH);
        ly += btnH + 12;
        m_labels[3]->MoveWindow(kPad, ly, leftW, lineH + 4);
        ly += lineH + 6;
        m_body.MoveWindow(kPad, ly, leftW, (std::max)(60, static_cast<int>(rc.bottom) - kPad - ly));
        const int cx = kPad * 2 + leftW;
        m_chart->GetWnd()->MoveWindow(cx, y, (std::max)(10, static_cast<int>(rc.right) - kPad - cx), (std::min)(300, static_cast<int>(rc.bottom) - kPad - y));
        dc.SelectObject(old);
        Invalidate(FALSE);
    }

    JournalService&                       m_svc;
    Date                                  m_date;
    bool                                  m_loading = false, m_dirty = false, m_saving = false;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    std::vector<std::unique_ptr<CStatic>> m_labels;
    CDateTimeCtrl                         m_dateCtrl;
    CEdit                                 m_g[3], m_lesson, m_body;
    CStatic                               m_stats;
    std::unique_ptr<one::IChartView>      m_chart;
    one::Subscription                     m_sub;
};

BEGIN_MESSAGE_MAP(CJournalView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_JR_PREV, ID_JR_SAVE, &CJournalView::OnCmd)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_JR_DATE, &CJournalView::OnDate)
    ON_CONTROL_RANGE(EN_CHANGE, IDC_JR_G1, IDC_JR_BODY, &CJournalView::OnChangeRange)
    ON_CONTROL_RANGE(BN_CLICKED, IDC_JR_MOOD_FIRST, IDC_JR_MOOD_FIRST + 4, &CJournalView::OnChangeRange)
END_MESSAGE_MAP()

// ---------------------------------------------------------------------------
namespace {
class MoodWidget final : public one::IDashboardWidget {
public:
    explicit MoodWidget(JournalService*& s) : s_(s) {}
    std::wstring Id() const override { return L"mood"; }
    std::wstring Title() const override { return L"Nhật ký & cảm xúc"; }
    std::vector<std::string> RefreshTopics() const override { return { "journal.*", "core.day.changed" }; }
    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.accent = kPurple;
        if (!s_)
            return c;
        const Entry e = s_->Get(Date::Today());
        c.value = e.mood ? kMoodText[e.mood] : L"—";
        c.caption = e.exists ? L"Đã viết nhật ký hôm nay" : L"Hôm nay chưa viết nhật ký";
        c.delta = L"Chuỗi ngày viết: " + std::to_wstring(s_->Streak()) + L" ngày";
        return c;
    }
    void OnClick(const std::wstring&) override {}

private:
    JournalService*& s_;
};
} // namespace

class JournalModule final : public one::IModule {
public:
    ~JournalModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }
    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Nhật ký"; }
    int GetDefaultOrder() const override { return 35; }
    int GetResourceBase() const override { return 10000; }
    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_JOURNAL, cx);
        icons_[cx] = icon;
        return icon;
    }
    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Nhật ký theo ngày", R"SQL(
                CREATE TABLE journal_entries (
                    entry_date TEXT PRIMARY KEY,
                    mood INTEGER NOT NULL DEFAULT 0 CHECK (mood BETWEEN 0 AND 5),
                    g1 TEXT, g2 TEXT, g3 TEXT, lesson TEXT, body TEXT,
                    updated_at TEXT NOT NULL);
            )SQL", nullptr },
        };
    }
    void Initialize(one::ICoreServices* core) override
    {
        svc_ = std::make_unique<JournalService>(*core);
        raw_ = svc_.get();
        svc_->SyncReminder();
    }
    void Shutdown() override
    {
        raw_ = nullptr;
        svc_.reset();
    }
    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest&) override
    {
        if (!svc_)
            throw one::Error(L"Module Nhật ký chưa sẵn sàng");
        auto v = std::make_unique<CJournalView>(*svc_);
        if (!v->CreateView(parent))
            throw one::Error(L"Không tạo được màn hình Nhật ký");
        return v;
    }
    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<MoodWidget>(raw_));
        return w;
    }
    void ImportJson(const one::Json& d, const one::ImportOptions& o, one::ImportReport& r) override
    {
        if (!svc_)
            throw one::Error(L"Module Nhật ký chưa sẵn sàng");
        svc_->ImportJson(d, o, r);
    }
    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!svc_)
            throw one::Error(L"Module Nhật ký chưa sẵn sàng");
        return svc_->ExportJson();
    }
    // Nhắc tối: bỏ qua nếu hôm nay đã viết.
    bool OnReminderDue(const one::ReminderInfo& r, std::wstring&) override
    {
        return !(svc_ && r.refKey == L"daily" && svc_->Get(r.fireDate).exists);
    }

private:
    std::unique_ptr<JournalService> svc_;
    JournalService*                 raw_ = nullptr;
    mutable std::map<int, HICON>    icons_;
};

} // namespace journal

ONE_REGISTER_MODULE(journal::JournalModule)
