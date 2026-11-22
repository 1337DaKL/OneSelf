#include "pch.h"
#include "Modules/Study/Views/StudyTimer.h"
#include "Core/Sdk/Errors.h"

namespace study {

namespace {

constexpr UINT WM_TIMER_DONE = WM_APP + 201;   // hết giờ
constexpr UINT WM_TIMER_STOP = WM_APP + 202;   // người dùng bấm Dừng
constexpr UINT_PTR kTickId = 1;
constexpr BYTE kIdleAlpha = 120, kHoverAlpha = 245;

// Cài đặt toast của Windows: HKCU\...\PushNotifications\ToastEnabled (0 = tắt banner thông báo).
constexpr wchar_t kToastKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications";
constexpr wchar_t kToastValue[] = L"ToastEnabled";
constexpr char    kPrevKey[] = "state.timer.toastPrev";   // "absent" | "0" | "1": giá trị trước khi tắt (còn = đang tắt)

std::wstring Mmss(int sec)
{
    wchar_t b[24];
    if (sec >= 3600)
        swprintf_s(b, L"%d:%02d:%02d", sec / 3600, (sec / 60) % 60, sec % 60);
    else
        swprintf_s(b, L"%02d:%02d", sec / 60, sec % 60);
    return b;
}

} // namespace

// ===========================================================================
// Cửa sổ đồng hồ (góc trên phải màn hình)
// ===========================================================================

class CTimerOverlay : public CWnd {
public:
    CTimerOverlay(StudyTimer& owner, std::wstring subject, int totalSeconds)
        : owner_(owner), subject_(std::move(subject)), totalSec_(totalSeconds)
    {
        endTick_ = ::GetTickCount64() + static_cast<ULONGLONG>(totalSeconds) * 1000;
    }
    ~CTimerOverlay() override
    {
        if (GetSafeHwnd())
            DestroyWindow();
    }

    BOOL CreateOverlay()
    {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        small_.CreateFontIndirectW(&lf);
        lf.lfWeight = FW_SEMIBOLD;
        lf.lfHeight = ncm.lfMessageFont.lfHeight * 3 / 2;
        big_.CreateFontIndirectW(&lf);

        RECT work{};
        ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const int w = 132, h = 40;
        const CRect rc(work.right - w - 16, work.top + 16, work.right - 16, work.top + 16 + h);
        const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_HAND), nullptr);
        if (!CreateEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, cls, L"OneSelf - Đồng hồ học", WS_POPUP, rc,
                      nullptr, 0))
            return FALSE;
        ::SetLayeredWindowAttributes(GetSafeHwnd(), 0, kIdleAlpha, LWA_ALPHA);   // mờ khi không dùng: ít gây xao nhãng
        SetTimer(kTickId, 500, nullptr);
        ShowWindow(SW_SHOWNA);
        return TRUE;
    }

    int RemainingSeconds() const
    {
        const ULONGLONG now = ::GetTickCount64();
        return now >= endTick_ ? 0 : static_cast<int>((endTick_ - now + 999) / 1000);
    }
    int ElapsedSeconds() const { return (std::max)(0, (std::min)(totalSec_, totalSec_ - RemainingSeconds())); }

protected:
    afx_msg void OnTimer(UINT_PTR id)
    {
        if (id != kTickId)
            return;
        if (RemainingSeconds() <= 0) {
            KillTimer(kTickId);
            PostMessage(WM_TIMER_DONE);   // hủy cửa sổ ngoài hàm xử lý WM_TIMER
            return;
        }
        Invalidate(FALSE);
    }
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnPaint()
    {
        CPaintDC pdc(this);
        CRect rc;
        GetClientRect(&rc);
        CMemDC mem(pdc, this);
        CDC& dc = mem.GetDC();
        dc.FillSolidRect(rc, RGB(38, 40, 44));
        dc.SetBkMode(TRANSPARENT);

        // Thanh tiến độ mảnh ở đáy
        const int rem = RemainingSeconds();
        const double done = totalSec_ > 0 ? 1.0 - static_cast<double>(rem) / totalSec_ : 1.0;
        dc.FillSolidRect(0, rc.bottom - 2, rc.Width(), 2, RGB(60, 62, 67));
        dc.FillSolidRect(0, rc.bottom - 2, static_cast<int>(rc.Width() * done), 2, RGB(120, 150, 130));

        // Chỉ hiện giờ, màu dịu. Rê chuột vào mới hiện nút Dừng (tên môn nằm ở tooltip/tiêu đề).
        CFont* old = dc.SelectObject(&big_);
        dc.SetTextColor(hover_ ? RGB(255, 255, 255) : RGB(190, 195, 200));
        CRect tr(12, 0, hover_ ? rc.Width() - 58 : rc.Width() - 8, rc.Height() - 2);
        const std::wstring t = Mmss(rem);
        dc.DrawTextW(t.c_str(), static_cast<int>(t.size()), &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
        if (hover_) {
            dc.SelectObject(&small_);
            stopRect_.SetRect(rc.Width() - 52, 8, rc.Width() - 8, rc.Height() - 10);
            dc.FillSolidRect(stopRect_, RGB(70, 74, 80));
            dc.SetTextColor(RGB(241, 243, 244));
            dc.DrawTextW(L"Dừng", -1, &stopRect_, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        } else {
            stopRect_.SetRectEmpty();
        }
        dc.SelectObject(old);
    }
    afx_msg void OnMouseMove(UINT, CPoint)
    {
        if (!hover_) {
            hover_ = true;
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, GetSafeHwnd(), 0 };
            ::TrackMouseEvent(&tme);
            ::SetLayeredWindowAttributes(GetSafeHwnd(), 0, kHoverAlpha, LWA_ALPHA);
            SetWindowTextW((L"OneSelf - Đồng hồ học · " + subject_).c_str());
            Invalidate(FALSE);
        }
    }
    afx_msg void OnMouseLeave()
    {
        hover_ = false;
        ::SetLayeredWindowAttributes(GetSafeHwnd(), 0, kIdleAlpha, LWA_ALPHA);
        Invalidate(FALSE);
    }
    afx_msg void OnLButtonUp(UINT, CPoint pt)
    {
        if (stopRect_.PtInRect(pt))
            PostMessage(WM_TIMER_STOP);
    }
    afx_msg LRESULT OnDone(WPARAM, LPARAM)
    {
        owner_.OnOverlayDone(true);
        return 0;
    }
    afx_msg LRESULT OnStop(WPARAM, LPARAM)
    {
        owner_.OnOverlayDone(false);
        return 0;
    }
    afx_msg int OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
    DECLARE_MESSAGE_MAP()

private:
    StudyTimer&  owner_;
    std::wstring subject_;
    int          totalSec_;
    ULONGLONG    endTick_ = 0;
    CRect        stopRect_;
    bool         hover_ = false;
    CFont        small_, big_;
};

BEGIN_MESSAGE_MAP(CTimerOverlay, CWnd)
    ON_WM_TIMER()
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_MOUSEACTIVATE()
    ON_MESSAGE(WM_TIMER_DONE, &CTimerOverlay::OnDone)
    ON_MESSAGE(WM_TIMER_STOP, &CTimerOverlay::OnStop)
END_MESSAGE_MAP()

// ===========================================================================
// StudyTimer
// ===========================================================================

StudyTimer::StudyTimer(StudyService& svc) : svc_(svc)
{
}

StudyTimer::~StudyTimer()
{
    Shutdown();
}

void StudyTimer::DisableNotifications()
{
    one::ISettings& st = svc_.Core().Settings();
    if (st.GetRaw(kPrevKey))
        return;   // đã tắt từ trước (lần chạy trước chưa kịp bật lại): giữ nguyên giá trị gốc đã lưu
    DWORD cur = 0, size = sizeof(cur), type = 0;
    const LSTATUS rd = ::RegGetValueW(HKEY_CURRENT_USER, kToastKey, kToastValue, RRF_RT_REG_DWORD, &type, &cur, &size);
    st.SetRaw(kPrevKey, rd == ERROR_SUCCESS ? (cur ? L"1" : L"0") : L"absent");   // lưu TRƯỚC khi sửa registry
    HKEY key = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, kToastKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        const DWORD zero = 0;
        ::RegSetValueExW(key, kToastValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&zero), sizeof(zero));
        ::RegCloseKey(key);
    }
}

void StudyTimer::RestoreNotifications()
{
    one::ISettings& st = svc_.Core().Settings();
    auto prev = st.GetRaw(kPrevKey);
    if (!prev)
        return;   // ta chưa tắt gì cả
    if (*prev == L"absent") {
        HKEY key = nullptr;
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, kToastKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
            ::RegDeleteValueW(key, kToastValue);
            ::RegCloseKey(key);
        }
    } else {
        HKEY key = nullptr;
        if (::RegCreateKeyExW(HKEY_CURRENT_USER, kToastKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
            const DWORD v = *prev == L"0" ? 0 : 1;
            ::RegSetValueExW(key, kToastValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
            ::RegCloseKey(key);
        }
    }
    st.Remove(kPrevKey);
}

void StudyTimer::RecoverNotifications()
{
    if (!overlay_)
        RestoreNotifications();
}

bool StudyTimer::Start(int64_t subjectId, int seconds, const std::wstring& note)
{
    if (overlay_) {
        AfxMessageBox(L"Đồng hồ học đang chạy (góc trên bên phải màn hình).", MB_ICONINFORMATION);
        return false;
    }
    if (seconds < 1 || seconds > 8 * 3600) {
        AfxMessageBox(L"Thời gian đếm ngược phải từ 1 giây đến 8 giờ.", MB_ICONINFORMATION);
        return false;
    }
    std::wstring msg = L"Chuẩn bị học " + FormatDuration(seconds) + L".\n\n"
                       L"• Hãy tự tắt thông báo trên điện thoại, máy tính bảng và các thiết bị khác "
                       L"(ứng dụng không điều khiển được chúng).\n"
                       L"• OneSelf sẽ tự tắt thông báo của Windows trên máy này và tự bật lại khi hết giờ.\n"
                       L"• Hết giờ, thời gian học sẽ tự được cộng vào nhật ký.\n\n"
                       L"Bắt đầu đếm ngược?";
    if (AfxMessageBox(msg.c_str(), MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
        return false;

    dead_.reset();
    subjectId_ = subjectId;
    totalSeconds_ = seconds;
    note_ = note;
    startDate_ = Date::Today();
    {
        SYSTEMTIME lt;
        ::GetLocalTime(&lt);
        startMinute_ = lt.wHour * 60 + lt.wMinute;
    }
    startTick_ = ::GetTickCount64();

    std::wstring subjectName = L"?";
    for (const auto& s : svc_.Subjects(true))
        if (s.id == subjectId)
            subjectName = s.name;

    DisableNotifications();
    auto ov = std::make_unique<CTimerOverlay>(*this, subjectName, seconds);
    if (!ov->CreateOverlay()) {
        RestoreNotifications();
        AfxMessageBox(L"Không tạo được cửa sổ đồng hồ.", MB_ICONERROR);
        return false;
    }
    overlay_ = std::move(ov);
    svc_.Core().Ui().SetStatusText(L"Đang học " + FormatDuration(seconds) + L" — thông báo Windows đã tắt, sẽ tự bật lại khi hết giờ.");
    return true;
}

void StudyTimer::OnOverlayDone(bool completed)
{
    if (!overlay_)
        return;
    const int elapsedSec = overlay_->ElapsedSeconds();
    overlay_->DestroyWindow();   // đóng cửa sổ; object được giữ trong dead_ vì ta đang ở trong hàm xử lý của nó
    dead_ = std::move(overlay_);
    RestoreNotifications();      // bật lại thông báo trước khi báo kết quả

    const int seconds = completed ? totalSeconds_ : elapsedSec;   // học 1 giây cũng là học
    if (!completed) {
        if (seconds < 1) {
            svc_.Core().Ui().SetStatusText(L"Đã dừng đồng hồ học (chưa được 1 giây nên không ghi).");
            return;
        }
        const std::wstring q = L"Đã học được " + FormatDuration(seconds) + L" trên " + FormatDuration(totalSeconds_) +
                               L". Ghi " + FormatDuration(seconds) + L" này vào nhật ký?";
        if (AfxMessageBox(q.c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) {
            svc_.Core().Ui().SetStatusText(L"Đã dừng đồng hồ học, không ghi vào nhật ký.");
            return;
        }
    } else {
        ::MessageBeep(MB_ICONASTERISK);
    }

    Session s;
    s.date = startDate_;
    s.startMinute = startMinute_;
    s.subjectId = subjectId_;
    s.seconds = seconds;
    s.note = note_.empty() ? L"Đồng hồ đếm ngược" : note_;
    const bool saved = svc_.Core().Ui().RunGuarded(L"ghi buổi học từ đồng hồ", [&] { svc_.SaveSession(s); });
    if (saved) {
        const StreakInfo st = svc_.Streak();
        const std::wstring text = (completed ? L"Hết giờ! Đã tự ghi " : L"Đã ghi ") + FormatDuration(seconds) + L". Hôm nay: " +
                                  FormatDuration(st.todaySeconds) + L" · chuỗi " + std::to_wstring(st.current) + L" ngày.";
        svc_.Core().Notifier().Notify(L"Giỏi quá, bạn vừa học xong!", text, one::NotifyLevel::Info);
        svc_.Core().Ui().SetStatusText(text);
    }
}

void StudyTimer::Shutdown()
{
    overlay_.reset();
    dead_.reset();
    RestoreNotifications();
}

} // namespace study
