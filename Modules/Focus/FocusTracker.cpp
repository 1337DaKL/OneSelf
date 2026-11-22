#include "pch.h"
#include "Modules/Focus/FocusTracker.h"
#include "Modules/Focus/FocusAlert.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/Errors.h"
#include <algorithm>
#include <set>

#pragma comment(lib, "version.lib")

namespace focus {

namespace {

constexpr UINT_PTR kTimerId = 1;
constexpr UINT     kSampleMs = 5000;
constexpr DWORD    kIdleLimitMs = 3 * 60 * 1000;   // không thao tác quá 3 phút thì không tính
constexpr ULONGLONG kFlushMs = 60 * 1000;
constexpr UINT     WM_ALERT_CLOSED = WM_APP + 41;
constexpr UINT     WM_ALERT_STUDY = WM_APP + 42;

std::wstring Lower(std::wstring s)
{
    for (auto& c : s)
        c = static_cast<wchar_t>(::towlower(c));
    return s;
}

bool IsBrowser(const std::wstring& exe)
{
    static const std::set<std::wstring> k = { L"chrome", L"msedge", L"firefox", L"brave", L"opera", L"vivaldi",
                                              L"browser", L"coccoc", L"iexplore", L"arc", L"zen" };
    return k.count(exe) > 0;
}

std::wstring Minutes(int seconds)
{
    if (seconds < 60)
        return std::to_wstring(seconds) + L" giây";
    const int m = seconds / 60;
    if (m < 60)
        return std::to_wstring(m) + L" phút";
    wchar_t b[48];
    swprintf_s(b, L"%d giờ %02d phút", m / 60, m % 60);
    return b;
}

} // namespace

BEGIN_MESSAGE_MAP(FocusTracker, CWnd)
    ON_WM_TIMER()
    ON_MESSAGE(WM_ALERT_CLOSED, &FocusTracker::OnAlertClosed)
    ON_MESSAGE(WM_ALERT_STUDY, &FocusTracker::OnAlertStudy)
END_MESSAGE_MAP()

FocusTracker::FocusTracker(FocusRepository& repo) : repo_(repo)
{
}

FocusTracker::~FocusTracker()
{
    Stop();
}

bool FocusTracker::Start()
{
    if (running_)
        return true;
    const CString cls = AfxRegisterWndClass(0);
    if (!CreateEx(0, cls, L"OneSelfFocusTracker", WS_POPUP, CRect(0, 0, 0, 0), CWnd::FromHandle(HWND_MESSAGE), 0))
        return false;
    ReloadConfig();
    lastTick_ = ::GetTickCount64();
    lastFlush_ = lastTick_;
    SetTimer(kTimerId, kSampleMs, nullptr);
    running_ = true;
    try {
        repo_.Prune();
    } catch (...) {
    }
    return true;
}

void FocusTracker::Stop()
{
    if (!running_ && !GetSafeHwnd())
        return;
    running_ = false;
    if (GetSafeHwnd()) {
        KillTimer(kTimerId);
        Flush();
        alert_.reset();
        DestroyWindow();
    }
}

void FocusTracker::ReloadConfig()
{
    cfg_ = repo_.Load();
    std::wstring err;
    rules_ = ParseRules(repo_.RulesText(), &err);
    if (!err.empty())
        repo_.Core().Log().Warn(L"Quy tắc nhận diện có dòng lỗi: " + err);
}

bool FocusTracker::Idle() const
{
    LASTINPUTINFO li{ sizeof(li) };
    if (!::GetLastInputInfo(&li))
        return false;
    return ::GetTickCount() - li.dwTime > kIdleLimitMs;
}

std::wstring FocusTracker::AppDisplayName(const std::wstring& exePath)
{
    auto f = nameCache_.find(exePath);
    if (f != nameCache_.end())
        return f->second;
    std::wstring name;
    DWORD dummy = 0;
    const DWORD size = ::GetFileVersionInfoSizeW(exePath.c_str(), &dummy);
    if (size) {
        std::vector<BYTE> buf(size);
        if (::GetFileVersionInfoW(exePath.c_str(), 0, size, buf.data())) {
            struct LangCp { WORD lang, cp; } *tr = nullptr;
            UINT len = 0;
            if (::VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&tr), &len) && tr && len >= sizeof(LangCp)) {
                for (const wchar_t* key : { L"FileDescription", L"ProductName" }) {
                    wchar_t q[96];
                    swprintf_s(q, L"\\StringFileInfo\\%04x%04x\\%s", tr[0].lang, tr[0].cp, key);
                    wchar_t* val = nullptr;
                    UINT vl = 0;
                    if (::VerQueryValueW(buf.data(), q, reinterpret_cast<LPVOID*>(&val), &vl) && val && vl > 1) {
                        name = val;
                        if (!name.empty())
                            break;
                    }
                }
            }
        }
    }
    if (name.empty()) {
        const size_t s = exePath.find_last_of(L"\\/");
        name = exePath.substr(s == std::wstring::npos ? 0 : s + 1);
        const size_t dot = name.rfind(L'.');
        if (dot != std::wstring::npos)
            name.resize(dot);
    }
    nameCache_[exePath] = name;
    return name;
}

// Cửa sổ đang ở phía trước -> danh sách mẫu (ứng dụng, và nếu là trình duyệt thì thêm trang web).
bool FocusTracker::Sampling(std::vector<Sample>& out)
{
    if (Idle())
        return false;
    HWND fg = ::GetForegroundWindow();
    if (!fg || ::IsIconic(fg))
        return false;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(fg, &pid);
    if (!pid)
        return false;

    std::wstring path;
    if (HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t buf[MAX_PATH * 2] = {};
        DWORD n = static_cast<DWORD>(std::size(buf));
        if (::QueryFullProcessImageNameW(h, 0, buf, &n))
            path.assign(buf, n);
        ::CloseHandle(h);
    }
    if (path.empty()) {
        out.push_back({ Kind::App, L"Ứng dụng quản trị (không đọc được)", false });
        return true;
    }
    const size_t s = path.find_last_of(L"\\/");
    std::wstring exe = Lower(path.substr(s == std::wstring::npos ? 0 : s + 1));
    if (exe.size() > 4 && exe.compare(exe.size() - 4, 4, L".exe") == 0)
        exe.resize(exe.size() - 4);

    wchar_t titleBuf[512] = {};
    ::GetWindowTextW(fg, titleBuf, static_cast<int>(std::size(titleBuf)));
    const std::wstring title = Lower(titleBuf);   // chỉ dùng để so khớp, không lưu

    const std::wstring appName = AppDisplayName(path);
    if (IsBrowser(exe)) {
        out.push_back({ Kind::App, appName, false });
        std::wstring site = L"Trang web khác";
        bool social = false;
        for (const auto& r : rules_) {
            if (std::any_of(r.keywords.begin(), r.keywords.end(), [&](const std::wstring& k) { return title.find(k) != std::wstring::npos; })) {
                site = r.label;
                social = r.social;
                break;
            }
        }
        out.push_back({ Kind::Site, site, social });
    } else {
        bool social = false;
        for (const auto& r : rules_) {
            if (std::any_of(r.keywords.begin(), r.keywords.end(), [&](const std::wstring& k) { return exe.find(k) != std::wstring::npos; })) {
                social = r.social;
                break;
            }
        }
        out.push_back({ Kind::App, appName, social });
    }
    return true;
}

void FocusTracker::Record(const Sample& s, int seconds)
{
    auto& p = pending_[{ static_cast<int>(s.kind), s.name }];
    p.seconds += seconds;
    p.social = s.social;
    if (s.social)
        socialPending_ += seconds;
}

int FocusTracker::SocialSecondsToday()
{
    const std::wstring today = one::Date::Today().ToIsoW();
    if (socialDay_ != today) {
        socialDay_ = today;
        socialPending_ = 0;
        try {
            socialDb_ = repo_.SocialSeconds(one::Date::Today());
        } catch (...) {
            socialDb_ = 0;
        }
    }
    return socialDb_ + socialPending_;
}

void FocusTracker::Flush()
{
    if (pending_.empty())
        return;
    try {
        auto& db = repo_.Core().Db();
        one::Transaction tx(db);
        for (const auto& [key, p] : pending_)
            repo_.AddUsage(pendingDay_, static_cast<Kind>(key.first), key.second, p.seconds, p.social);
        tx.Commit();
        socialDb_ += socialPending_;
        socialPending_ = 0;
        pending_.clear();
        repo_.Publish("focus.updated");
    } catch (const std::exception& e) {
        repo_.Core().Log().Warn(L"Không ghi được số liệu dùng máy: " + one::WhatW(e));
        pending_.clear();   // bỏ phần này để không kẹt mãi
        socialPending_ = 0;
    }
}

void FocusTracker::OnTimer(UINT_PTR id)
{
    if (id != kTimerId || !running_)
        return;
    const ULONGLONG now = ::GetTickCount64();
    const ULONGLONG elapsed = now - lastTick_;
    lastTick_ = now;
    if (!cfg_.enabled)
        return;
    // Máy ngủ/treo: khoảng cách quá dài thì không tính.
    const int seconds = elapsed > 15000 ? 0 : static_cast<int>((elapsed + 500) / 1000);

    const std::wstring today = one::Date::Today().ToIsoW();
    if (!pendingDay_.empty() && pendingDay_ != today)
        Flush();
    pendingDay_ = today;
    SocialSecondsToday();   // nạp lại mốc theo ngày nếu sang ngày mới

    std::vector<Sample> samples;
    bool onSocial = false;
    if (seconds > 0 && Sampling(samples)) {
        for (const auto& s : samples) {
            Record(s, seconds);
            onSocial = onSocial || s.social;
        }
    }
    if (now - lastFlush_ >= kFlushMs) {
        Flush();
        lastFlush_ = now;
    }
    if (onSocial)
        CheckLimit();
}

void FocusTracker::CheckLimit()
{
    const int limit = cfg_.limitMinutes * 60;
    const int social = SocialSecondsToday();
    auto& st = repo_.Core().Settings();
    const std::wstring today = one::Date::Today().ToIsoW();

    if (social < limit) {
        // Báo trước khi chạm 80% hạn mức (một lần mỗi ngày).
        if (social >= limit * 8 / 10 && st.GetString("heads_day") != today) {
            st.SetString("heads_day", today);
            repo_.Core().Notifier().Notify(L"Sắp hết thời gian giải trí hôm nay",
                                           L"Bạn đã dùng mạng xã hội " + Minutes(social) + L" / " + Minutes(limit) +
                                               L". Còn ít thời gian thôi nhé.",
                                           one::NotifyLevel::Warning);
        }
        return;
    }
    const bool firstToday = st.GetString("warn_day") != today;
    const int nextAt = firstToday ? 0 : static_cast<int>(st.GetInt("warn_next", 0));
    if (social < nextAt)
        return;
    st.SetString("warn_day", today);
    st.SetInt("warn_next", social + cfg_.repeatMinutes * 60);
    ShowAlert(social, limit, false);
}

void FocusTracker::ShowTestAlert()
{
    Flush();
    ShowAlert(SocialSecondsToday(), cfg_.limitMinutes * 60, true);
}

void FocusTracker::ShowAlert(int socialSeconds, int limitSeconds, bool test)
{
    alert_.reset();
    std::wstring detail;
    try {
        int n = 0;
        for (const auto& r : repo_.Usage(one::Date::Today(), one::Date::Today())) {
            if (!r.social || r.kind != Kind::Site)
                continue;
            detail += (n ? L"  ·  " : L"Nhiều nhất hôm nay: ") + r.name + L" " + Minutes(r.seconds);
            if (++n >= 3)
                break;
        }
    } catch (...) {
    }
    const bool over = socialSeconds >= limitSeconds;
    std::wstring head = test ? L"Đây là hộp nhắc (xem thử)" : L"Dừng lại một chút!";
    std::wstring body = L"Hôm nay bạn đã lướt mạng xã hội " + Minutes(socialSeconds) + (over ? L", quá hạn mức " : L" (hạn mức ") +
                        Minutes(limitSeconds) + (over ? L".\n" : L").\n") +
                        L"Ngồi vào máy tính là để học và làm việc, không phải để lướt. Hãy đóng tab này và quay về việc chính nhé.";
    auto a = std::make_unique<CFocusAlert>();
    HWND self = GetSafeHwnd();
    a->onDismiss = [self] { ::PostMessageW(self, WM_ALERT_CLOSED, 0, 0); };
    a->onStudy = [self] { ::PostMessageW(self, WM_ALERT_STUDY, 0, 0); };
    if (a->CreateAlert(head, body, detail))
        alert_ = std::move(a);
}

LRESULT FocusTracker::OnAlertClosed(WPARAM, LPARAM)
{
    alert_.reset();
    return 0;
}

LRESULT FocusTracker::OnAlertStudy(WPARAM, LPARAM)
{
    alert_.reset();
    auto& ui = repo_.Core().Ui();
    if (CWnd* w = ui.MainWindow()) {
        if (!w->IsWindowVisible() || w->IsIconic())
            w->ShowWindow(SW_SHOWMAXIMIZED);
        w->SetForegroundWindow();
    }
    ui.OpenView(L"study");
    return 0;
}

} // namespace focus
