#include "pch.h"
#include "Modules/Summary/SummaryService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>
#include <map>
#include <set>

namespace summary {

namespace {

const COLORREF kBlue = RGB(26, 115, 232);
const COLORREF kGreen = RGB(30, 142, 62);
const COLORREF kOrange = RGB(214, 110, 0);
const COLORREF kRed = RGB(197, 34, 31);
const COLORREF kTeal = RGB(20, 130, 120);
const COLORREF kPurple = RGB(120, 70, 200);
const COLORREF kMuted = RGB(95, 99, 104);

std::wstring Dur(int seconds)
{
    if (seconds < 60)
        return std::to_wstring(seconds) + L" giây";
    const int m = seconds / 60;
    if (m < 60)
        return std::to_wstring(m) + L" phút";
    wchar_t b[40];
    swprintf_s(b, L"%d giờ %02d phút", m / 60, m % 60);
    return b;
}

std::wstring Pct(double v)
{
    return std::to_wstring(static_cast<int>(v * 100 + (v >= 0 ? 0.5 : -0.5))) + L"%";
}

const wchar_t* WeekdayName(int wday)   // 0 = Chủ nhật
{
    static const wchar_t* n[] = { L"Chủ nhật", L"Thứ hai", L"Thứ ba", L"Thứ tư", L"Thứ năm", L"Thứ sáu", L"Thứ bảy" };
    return n[wday % 7];
}

std::wstring Short(const one::Date& d)
{
    wchar_t b[16];
    swprintf_s(b, L"%02d/%02d", d.d, d.m);
    return b;
}

std::wstring ModuleName(const std::wstring& id)
{
    static const std::map<std::wstring, std::wstring> m = {
        { L"checklist", L"Checklist" }, { L"planner", L"Kế hoạch" }, { L"calendar", L"Lịch" }, { L"finance", L"Thu-Chi" },
        { L"study", L"Học tập" }, { L"journal", L"Nhật ký" }, { L"notes", L"Ghi chú" },
        { L"vault", L"Kho mật khẩu" }, { L"letters", L"Thư gửi chính mình" }, { L"dailyq", L"Câu hỏi mỗi ngày" },
        { L"debts", L"Công nợ" }, { L"budget", L"Chia tiêu dùng" }, { L"savings", L"Tiết kiệm" }, { L"core", L"Hệ thống" } };
    auto f = m.find(id);
    return f == m.end() ? id : f->second;
}

} // namespace

// ---------------------------------------------------------------------------
// Khoảng thời gian
// ---------------------------------------------------------------------------

Range RangeOf(Period p, const one::Date& a)
{
    switch (p) {
    case Period::Day: return { a, a };
    case Period::Week: {
        const int dow = (a.DayOfWeek() + 6) % 7;   // 0 = Thứ hai
        const one::Date mon = a.AddDays(-dow);
        return { mon, mon.AddDays(6) };
    }
    default: return { a.FirstOfMonth(), a.LastOfMonth() };
    }
}

one::Date Shift(Period p, const one::Date& a, int steps)
{
    switch (p) {
    case Period::Day: return a.AddDays(steps);
    case Period::Week: return a.AddDays(7 * steps);
    default: return a.FirstOfMonth().AddMonths(steps);
    }
}

Range PreviousRange(Period p, const Range& r)
{
    return RangeOf(p, Shift(p, r.from, -1));
}

std::wstring Range::Title(Period p) const
{
    wchar_t b[96];
    switch (p) {
    case Period::Day:
        swprintf_s(b, L"%s, %02d/%02d/%04d", WeekdayName(from.DayOfWeek()), from.d, from.m, from.y);
        break;
    case Period::Week: {
        // Số tuần theo thứ tự trong năm của ngày Thứ hai đầu tuần (đủ dùng cho tổng kết, không phải chuẩn ISO).
        const int64_t jan1 = one::Date(to.y, 1, 1).ToSerial();
        const int week = static_cast<int>((to.ToSerial() - jan1) / 7) + 1;
        swprintf_s(b, L"Tuần %d (%s – %02d/%02d/%04d)", week, Short(from).c_str(), to.d, to.m, to.y);
        break;
    }
    default:
        swprintf_s(b, L"Tháng %02d/%04d", from.m, from.y);
        break;
    }
    return b;
}

std::wstring Report::PlainText() const
{
    std::wstring t = title + L"\r\n";
    for (const auto& s : sections) {
        t += L"\r\n== " + s.title + L" ==\r\n";
        for (const auto& l : s.lines)
            t += (l.bullet ? L"• " : L"") + l.text + (l.value.empty() ? L"" : L": " + l.value) + L"\r\n";
    }
    return t;
}

// ---------------------------------------------------------------------------
// Báo cáo
// ---------------------------------------------------------------------------

Report SummaryService::Build(Period period, const one::Date& anchor)
{
    auto& db = core_.Db();
    const Range r = RangeOf(period, anchor);
    const Range prev = PreviousRange(period, r);
    const one::Date today = one::Date::Today();
    const one::Date effEnd = r.to < today ? r.to : today;
    const int elapsedDays = r.from < effEnd || r.from == effEnd ? static_cast<int>(effEnd.ToSerial() - r.from.ToSerial()) + 1 : 0;
    const bool future = elapsedDays <= 0;

    Report rep;
    rep.title = r.Title(period);

    // Số liệu dùng cho phần nhận xét
    struct Facts {
        int  studySec = -1, prevStudySec = -1, studyDays = 0;
        int  bestHour = -1;
                int  checkScheduled = 0, checkDone = 0;
        std::wstring weakestItem;
        int64_t income = 0, expense = 0;
        int  changes = 0;
        int  planDone = 0;
        int  debtOverdue = 0;
        int  budgetOver = 0;
        std::map<int64_t, int> studyByDay;
    } f;

    auto query = [&](const char* sql) {
        auto st = db.Prepare(sql);
        return st;
    };
    auto between = [&](one::IStatement& st, const Range& rg) { st.BindDate(1, rg.from).BindDate(2, rg.to); };
    auto guard = [&](const wchar_t* what, const std::function<void()>& fn) {
        try {
            fn();
        } catch (const std::exception& e) {
            core_.Log().Debug(std::wstring(L"Tổng kết: bỏ qua phần ") + what + L" (" + one::WhatW(e) + L")");
        }
    };
    auto tableExists = [&](const char* name) {
        auto st = db.Prepare("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name=?1");
        st->BindUtf8(1, name);
        return st->Step() && st->GetInt(0) > 0;
    };

    // ---- Việc đã làm (nhật ký thay đổi toàn hệ thống)
    guard(L"việc đã làm", [&] {
        Section s;
        s.title = L"Việc đã làm";
        s.accent = kBlue;
        auto st = query("SELECT module_id, COUNT(*) FROM core_change_log WHERE substr(changed_at,1,10) >= ?1 AND substr(changed_at,1,10) <= ?2 "
                        "AND module_id <> 'core' GROUP BY module_id ORDER BY COUNT(*) DESC");
        between(*st, r);
        std::vector<std::pair<std::wstring, int>> mods;
        int total = 0, maxN = 1;
        while (st->Step()) {
            mods.push_back({ ModuleName(st->GetText(0)), st->GetInt(1) });
            total += st->GetInt(1);
            maxN = (std::max)(maxN, st->GetInt(1));
        }
        f.changes = total;
        if (total == 0) {
            s.lines.push_back({ L"Chưa ghi nhận thao tác nào trong kỳ này.", L"", -1, kMuted });
        } else {
            s.lines.push_back({ L"Tổng số thao tác (thêm, sửa, xóa, đánh dấu…)", std::to_wstring(total), -1, kBlue });
            for (const auto& m : mods)
                s.lines.push_back({ m.first, std::to_wstring(m.second), static_cast<double>(m.second) / maxN, kBlue });
            // Danh sách việc gần nhất: chỉ các thao tác "tạo mới"/"hoàn thành" cho gọn.
            auto rec = query("SELECT changed_at, module_id, field, action, COALESCE(NULLIF(new_value,''), old_value) FROM core_change_log "
                             "WHERE substr(changed_at,1,10) >= ?1 AND substr(changed_at,1,10) <= ?2 AND module_id <> 'core' "
                             "AND action IN ('create','import','archive') ORDER BY changed_at DESC LIMIT 12");
            between(*rec, r);
            bool first = true;
            while (rec->Step()) {
                if (first) {
                    s.lines.push_back({ L"Mới thêm gần đây", L"", -1, kMuted });
                    first = false;
                }
                const std::wstring at = rec->GetText(0);
                std::wstring when = at.size() >= 16 ? at.substr(8, 2) + L"/" + at.substr(5, 2) + L" " + at.substr(11, 5) : at;
                std::wstring what = rec->GetText(2);
                const std::wstring detail = rec->GetText(4);
                if (!detail.empty())
                    what += (what.empty() ? L"" : L": ") + detail;
                Line l{ when + L"  ·  " + ModuleName(rec->GetText(1)) + L" — " + what, L"", -1, RGB(60, 64, 67) };
                l.bullet = true;
                s.lines.push_back(std::move(l));
            }
        }
        rep.sections.push_back(std::move(s));
    });

    // ---- Học tập
    if (tableExists("study_sessions")) {
        guard(L"học tập", [&] {
            Section s;
            s.title = L"Học tập";
            s.accent = RGB(236, 112, 60);
            auto sum = [&](const Range& rg, int* days = nullptr) {
                auto st = query("SELECT COALESCE(SUM(seconds),0), COUNT(DISTINCT session_date) FROM study_sessions "
                                "WHERE session_date >= ?1 AND session_date <= ?2");
                between(*st, rg);
                int sec = 0;
                if (st->Step()) {
                    sec = st->GetInt(0);
                    if (days)
                        *days = st->GetInt(1);
                }
                return sec;
            };
            f.studySec = sum(r, &f.studyDays);
            {
                auto byDay = query("SELECT session_date, SUM(seconds) FROM study_sessions WHERE session_date >= ?1 AND session_date <= ?2 GROUP BY session_date");
                between(*byDay, r);
                while (byDay->Step())
                    if (auto d = one::Date::Parse(one::ToUtf8(byDay->GetText(0))))
                        f.studyByDay[d->ToSerial()] = byDay->GetInt(1);
            }
            f.prevStudySec = sum(prev);
            if (f.studySec == 0) {
                s.lines.push_back({ L"Chưa ghi nhận buổi học nào.", L"", -1, kMuted });
            } else {
                s.lines.push_back({ L"Tổng thời gian học", Dur(f.studySec), -1, RGB(236, 112, 60) });
                s.lines.push_back({ L"Số ngày có học", std::to_wstring(f.studyDays) + (period == Period::Day ? L"" : L"/" + std::to_wstring((std::max)(1, elapsedDays)) + L" ngày"), -1, kMuted });
                if (f.studyDays > 0)
                    s.lines.push_back({ L"Trung bình mỗi ngày có học", Dur(f.studySec / f.studyDays), -1, kMuted });
                if (f.prevStudySec > 0) {
                    const double ch = static_cast<double>(f.studySec - f.prevStudySec) / f.prevStudySec;
                    s.lines.push_back({ L"So với kỳ trước (" + Dur(f.prevStudySec) + L")", (ch >= 0 ? L"+" : L"") + Pct(ch), -1, ch >= 0 ? kGreen : kRed });
                }
                auto bySub = query("SELECT sub.name, SUM(s.seconds) FROM study_sessions s JOIN study_subjects sub ON sub.id = s.subject_id "
                                   "WHERE s.session_date >= ?1 AND s.session_date <= ?2 GROUP BY sub.id ORDER BY SUM(s.seconds) DESC LIMIT 6");
                between(*bySub, r);
                bool head = true;
                while (bySub->Step()) {
                    if (head) {
                        s.lines.push_back({ L"Theo môn", L"", -1, kMuted });
                        head = false;
                    }
                    s.lines.push_back({ bySub->GetText(0), Dur(bySub->GetInt(1)), static_cast<double>(bySub->GetInt(1)) / f.studySec, RGB(236, 112, 60) });
                }
                // Giờ học hiệu quả nhất (theo giờ bắt đầu + thời lượng; chỉ buổi có ghi giờ)
                int hours[24] = {};
                int known = 0;
                auto ses = query("SELECT start_minute, seconds FROM study_sessions WHERE session_date >= ?1 AND session_date <= ?2 AND start_minute IS NOT NULL");
                between(*ses, r);
                while (ses->Step()) {
                    int pos = ses->GetInt(0) * 60, left = ses->GetInt(1);
                    while (left > 0) {
                        const int chunk = (std::min)(left, 3600 - pos % 3600);
                        hours[(pos / 3600) % 24] += chunk;
                        known += chunk;
                        pos += chunk;
                        left -= chunk;
                    }
                }
                if (known > 0) {
                    f.bestHour = static_cast<int>(std::max_element(hours, hours + 24) - hours);
                    s.lines.push_back({ L"Giờ học nhiều nhất", std::to_wstring(f.bestHour) + L"h–" + std::to_wstring((f.bestHour + 1) % 24) + L"h (" + Dur(hours[f.bestHour]) + L")", -1, kMuted });
                }
            }
            rep.sections.push_back(std::move(s));
        });
    }

    // ---- Checklist
    if (tableExists("checklist_items") && !future) {
        guard(L"checklist", [&] {
            Section s;
            s.title = L"Checklist hằng ngày";
            s.accent = kGreen;
            struct It {
                int64_t id;
                std::wstring title;
                std::string repeat;
                int weekdays;
                std::wstring onceDate, start;
                int scheduled = 0, done = 0;
            };
            std::vector<It> items;
            auto st = db.Prepare("SELECT id, title, repeat, weekdays, COALESCE(once_date,''), start_date FROM checklist_items WHERE active = 1");
            while (st->Step())
                items.push_back({ st->GetInt64(0), st->GetText(1), one::ToUtf8(st->GetText(2)), st->GetInt(3), st->GetText(4), st->GetText(5) });
            std::set<std::pair<int64_t, std::wstring>> checks;
            auto ck = query("SELECT item_id, check_date FROM checklist_checks WHERE check_date >= ?1 AND check_date <= ?2");
            ck->BindDate(1, r.from).BindDate(2, effEnd);
            while (ck->Step())
                checks.insert({ ck->GetInt64(0), ck->GetText(1) });
            for (one::Date d = r.from; d < effEnd || d == effEnd; d = d.AddDays(1)) {
                const std::wstring iso = d.ToIsoW();
                const int bit = (d.DayOfWeek() + 6) % 7;
                for (auto& it : items) {
                    if (iso < it.start)
                        continue;
                    const bool sched = it.repeat == "daily" || (it.repeat == "weekly" && (it.weekdays >> bit & 1)) || (it.repeat == "once" && it.onceDate == iso);
                    if (!sched)
                        continue;
                    ++it.scheduled;
                    if (checks.count({ it.id, iso }))
                        ++it.done;
                }
            }
            for (const auto& it : items) {
                f.checkScheduled += it.scheduled;
                f.checkDone += it.done;
            }
            if (f.checkScheduled == 0) {
                s.lines.push_back({ L"Không có việc nào đến hạn trong kỳ này.", L"", -1, kMuted });
            } else {
                const double rate = static_cast<double>(f.checkDone) / f.checkScheduled;
                s.lines.push_back({ L"Hoàn thành", std::to_wstring(f.checkDone) + L"/" + std::to_wstring(f.checkScheduled) + L" (" + Pct(rate) + L")", rate, rate >= 0.8 ? kGreen : (rate >= 0.5 ? kOrange : kRed) });
                std::vector<const It*> sorted;
                for (const auto& it : items)
                    if (it.scheduled > 0)
                        sorted.push_back(&it);
                std::sort(sorted.begin(), sorted.end(), [](const It* a, const It* b) {
                    return static_cast<double>(a->done) / a->scheduled > static_cast<double>(b->done) / b->scheduled;
                });
                if (period != Period::Day || sorted.size() > 1) {
                    s.lines.push_back({ L"Theo từng việc", L"", -1, kMuted });
                    for (const It* it : sorted) {
                        const double rt = static_cast<double>(it->done) / it->scheduled;
                        s.lines.push_back({ it->title, std::to_wstring(it->done) + L"/" + std::to_wstring(it->scheduled), rt, rt >= 0.8 ? kGreen : (rt >= 0.5 ? kOrange : kRed) });
                    }
                }
                if (period != Period::Day && sorted.size() > 1 && sorted.back()->scheduled >= 2 && sorted.back()->done * 2 < sorted.back()->scheduled)
                    f.weakestItem = sorted.back()->title;
            }
            rep.sections.push_back(std::move(s));
        });
    }

    // ---- Kế hoạch
    if (tableExists("plan_items")) {
        guard(L"kế hoạch", [&] {
            Section s;
            s.title = L"Kế hoạch";
            s.accent = kBlue;
            auto st = query("SELECT title FROM plan_items WHERE completed_at IS NOT NULL AND substr(completed_at,1,10) >= ?1 AND substr(completed_at,1,10) <= ?2 "
                            "ORDER BY completed_at DESC");
            between(*st, r);
            std::vector<std::wstring> done;
            while (st->Step())
                done.push_back(st->GetText(0));
            f.planDone = static_cast<int>(done.size());
            auto added = query("SELECT COUNT(*) FROM plan_items WHERE substr(created_at,1,10) >= ?1 AND substr(created_at,1,10) <= ?2");
            between(*added, r);
            const int created = added->Step() ? added->GetInt(0) : 0;
            if (done.empty() && created == 0) {
                s.lines.push_back({ L"Chưa hoàn thành hay thêm mục kế hoạch nào.", L"", -1, kMuted });
            } else {
                s.lines.push_back({ L"Mục đã hoàn thành", std::to_wstring(done.size()), -1, kGreen });
                s.lines.push_back({ L"Mục mới thêm", std::to_wstring(created), -1, kMuted });
                int n = 0;
                for (const auto& t : done) {
                    Line l{ t, L"", -1, RGB(60, 64, 67) };
                    l.bullet = true;
                    s.lines.push_back(std::move(l));
                    if (++n >= 12) {
                        s.lines.push_back({ L"… và " + std::to_wstring(done.size() - 12) + L" mục khác", L"", -1, kMuted });
                        break;
                    }
                }
            }
            rep.sections.push_back(std::move(s));
        });
    }

    // ---- Tài chính
    if (tableExists("fin_transactions")) {
        guard(L"tài chính", [&] {
            Section s;
            s.title = L"Thu-Chi";
            s.accent = RGB(30, 142, 62);
            auto st = query("SELECT COALESCE(SUM(CASE WHEN kind='income' THEN amount END),0), COALESCE(SUM(CASE WHEN kind='expense' THEN amount END),0), COUNT(*) "
                            "FROM fin_transactions WHERE txn_date >= ?1 AND txn_date <= ?2");
            between(*st, r);
            int count = 0;
            if (st->Step()) {
                f.income = st->GetInt64(0);
                f.expense = st->GetInt64(1);
                count = st->GetInt(2);
            }
            if (count == 0) {
                s.lines.push_back({ L"Chưa có giao dịch trong kỳ này.", L"", -1, kMuted });
            } else {
                s.lines.push_back({ L"Thu", one::FormatMoney(f.income), -1, kGreen });
                s.lines.push_back({ L"Chi", one::FormatMoney(f.expense), -1, kRed });
                s.lines.push_back({ L"Chênh lệch (thu − chi)", (f.income >= f.expense ? L"+" : L"−") + one::FormatMoney(std::llabs(f.income - f.expense)), -1, f.income >= f.expense ? kGreen : kRed });
                if (period != Period::Day && elapsedDays > 0)
                    s.lines.push_back({ L"Chi trung bình mỗi ngày", one::FormatMoney(f.expense / elapsedDays), -1, kMuted });
                if (tableExists("fin_income_sources")) {
                    auto src = query("SELECT COALESCE(s.name, 'Khác'), SUM(t.amount) FROM fin_transactions t LEFT JOIN fin_income_sources s ON s.id = t.income_source_id "
                                     "WHERE t.kind = 'income' AND t.txn_date >= ?1 AND t.txn_date <= ?2 GROUP BY COALESCE(s.name, 'Khác') ORDER BY SUM(t.amount) DESC LIMIT 5");
                    between(*src, r);
                    bool shead = true;
                    while (src->Step()) {
                        if (shead) {
                            s.lines.push_back({ L"Thu theo nguồn", L"", -1, kMuted });
                            shead = false;
                        }
                        s.lines.push_back({ src->GetText(0), one::FormatMoney(src->GetInt64(1)), f.income ? static_cast<double>(src->GetInt64(1)) / f.income : 0, kGreen });
                    }
                }
                auto top = query("SELECT COALESCE(b.name, 'Khác'), SUM(t.amount) FROM fin_transactions t LEFT JOIN fin_budget_items b ON b.id = t.budget_item_id "
                                 "WHERE t.kind = 'expense' AND t.txn_date >= ?1 AND t.txn_date <= ?2 GROUP BY COALESCE(b.name, 'Khác') ORDER BY SUM(t.amount) DESC LIMIT 6");
                between(*top, r);
                bool head = true;
                while (top->Step()) {
                    if (head) {
                        s.lines.push_back({ L"Chi nhiều nhất theo khoản", L"", -1, kMuted });
                        head = false;
                    }
                    s.lines.push_back({ top->GetText(0), one::FormatMoney(top->GetInt64(1)), f.expense ? static_cast<double>(top->GetInt64(1)) / f.expense : 0, kRed });
                }
            }
            rep.sections.push_back(std::move(s));
        });
    }

    // ---- Công nợ
    if (tableExists("debts_items")) {
        guard(L"công nợ", [&] {
            Section s;
            s.title = L"Công nợ";
            s.accent = RGB(13, 148, 136);
            auto out = query("SELECT i.direction, SUM(i.principal - COALESCE((SELECT SUM(p.amount) FROM debts_payments p WHERE p.debt_id = i.id), 0)) "
                             "FROM debts_items i GROUP BY i.direction");
            int64_t owe = 0, lent = 0;
            while (out->Step())
                (out->GetText(0) == L"owe" ? owe : lent) = out->GetInt64(1);
            auto pay = query("SELECT i.direction, COALESCE(SUM(p.amount), 0) FROM debts_payments p JOIN debts_items i ON i.id = p.debt_id "
                             "WHERE p.pay_date >= ?1 AND p.pay_date <= ?2 GROUP BY i.direction");
            between(*pay, r);
            int64_t paidOut = 0, collected = 0;
            while (pay->Step())
                (pay->GetText(0) == L"owe" ? paidOut : collected) = pay->GetInt64(1);
            auto fresh = query("SELECT COUNT(*) FROM debts_items WHERE start_date >= ?1 AND start_date <= ?2");
            between(*fresh, r);
            const int created = fresh->Step() ? fresh->GetInt(0) : 0;
            auto late = db.Prepare("SELECT COUNT(*) FROM debts_items i WHERE due_date IS NOT NULL AND due_date < ?1 AND "
                                   "i.principal > COALESCE((SELECT SUM(p.amount) FROM debts_payments p WHERE p.debt_id = i.id), 0)");
            late->BindDate(1, today);
            const int overdue = late->Step() ? late->GetInt(0) : 0;
            if (owe > 0 || lent > 0 || paidOut > 0 || collected > 0 || created > 0) {
                s.lines.push_back({ L"Mình còn nợ", one::FormatMoney(owe), -1, kRed });
                s.lines.push_back({ L"Người khác còn nợ mình", one::FormatMoney(lent), -1, kGreen });
                if (paidOut > 0)
                    s.lines.push_back({ L"Đã trả nợ trong kỳ", one::FormatMoney(paidOut), -1, kGreen });
                if (collected > 0)
                    s.lines.push_back({ L"Đã thu nợ trong kỳ", one::FormatMoney(collected), -1, kGreen });
                if (created > 0)
                    s.lines.push_back({ L"Khoản mới phát sinh", std::to_wstring(created), -1, kMuted });
                if (overdue > 0)
                    s.lines.push_back({ L"Khoản đang quá hạn", std::to_wstring(overdue), -1, kRed });
                f.debtOverdue = overdue;
                rep.sections.push_back(std::move(s));
            }
        });
    }

    // ---- Chia quỹ (tháng của ngày cuối kỳ): quỹ chi tiêu có thanh tiến độ, quỹ tiết kiệm chỉ ghi số tiền chuyển vào
    if (tableExists("bud_limits") && tableExists("bud_items") && tableExists("fin_transactions") && tableExists("fin_budget_items")) {
        guard(L"chia quỹ", [&] {
            const one::Date m1(r.to.y, r.to.m, 1);
            const one::Date m2 = m1.LastOfMonth();
            char mk[16];
            sprintf_s(mk, "%04d-%02d", m1.y, m1.m);
            std::map<std::wstring, int64_t> spent;
            {
                auto st = db.Prepare("SELECT COALESCE(i.uid, ''), SUM(t.amount) FROM fin_transactions t LEFT JOIN fin_budget_items i ON i.id = t.budget_item_id "
                                     "WHERE t.kind = 'expense' AND substr(t.txn_date, 1, 10) >= ?1 AND substr(t.txn_date, 1, 10) <= ?2 GROUP BY COALESCE(i.uid, '')");
                st->BindDate(1, m1).BindDate(2, m2);
                while (st->Step())
                    spent[st->GetText(0)] = st->GetInt64(1);
            }
            Section s;
            s.title = L"Chia quỹ tháng " + std::to_wstring(m1.m) + L"/" + std::to_wstring(m1.y);
            s.accent = RGB(2, 119, 189);
            auto st = db.Prepare("SELECT l.item_uid, l.amount, l.alert_pct, COALESCE(i.name, ''), COALESCE(i.kind, 'spend') FROM bud_limits l "
                                 "LEFT JOIN bud_items i ON i.uid = l.item_uid WHERE l.month = ?1 AND l.item_uid IS NOT NULL ORDER BY l.amount DESC");
            st->BindUtf8(1, mk);
            struct Row {
                std::wstring name;
                int64_t      amount, used;
                int          alert;
            };
            std::vector<Row> spend;
            int64_t spendAlloc = 0, spendUsed = 0, savingAlloc = 0;
            int over = 0;
            while (st->Step()) {
                const std::wstring uid = st->GetText(0);
                const int64_t amount = st->GetInt64(1);
                std::wstring name = st->GetText(3);
                if (name.empty())
                    name = L"(quỹ đã xóa)";
                if (amount <= 0)
                    continue;
                if (st->GetText(4) == L"saving") {
                    savingAlloc += amount;
                    continue;
                }
                const int64_t used = spent.count(uid) ? spent[uid] : 0;
                spend.push_back({ name, amount, used, st->GetInt(2) });
                spendAlloc += amount;
                spendUsed += used;
            }
            if (spendAlloc > 0) {
                const double tr = static_cast<double>(spendUsed) / static_cast<double>(spendAlloc);
                s.lines.push_back({ L"Tổng chi tiêu cả tháng", one::FormatMoney(spendUsed) + L" / " + one::FormatMoney(spendAlloc) + L" (" + std::to_wstring(static_cast<int>(tr * 100)) + L"%)",
                                    (std::min)(1.0, tr), spendUsed >= spendAlloc ? kRed : kGreen });
            }
            for (const auto& q : spend) {
                const double ratio = static_cast<double>(q.used) / static_cast<double>(q.amount);
                COLORREF col = kGreen;
                if (q.used >= q.amount) {
                    col = kRed;
                    ++over;
                } else if (q.used * 100 >= q.amount * q.alert) {
                    col = kOrange;
                }
                s.lines.push_back({ q.name, one::FormatMoney(q.used) + L" / " + one::FormatMoney(q.amount) + L" (" + std::to_wstring(static_cast<int>(ratio * 100)) + L"%)", (std::min)(1.0, ratio), col });
            }
            if (savingAlloc > 0)
                s.lines.push_back({ L"Chuyển vào quỹ tiết kiệm", one::FormatMoney(savingAlloc), -1, RGB(15, 118, 110) });
            // Tình hình hiện tại (chỉ khi kỳ báo cáo là tháng hiện tại): Chờ chia / Ví chính / Tiết kiệm
            const one::Date today = one::Date::Today();
            if (today.y == m1.y && today.m == m1.m && tableExists("fin_v_fund_balances")) {
                const int64_t cash = one::QueryInt(db, "SELECT COALESCE(SUM(balance), 0) FROM fin_v_fund_balances");
                const int64_t held = one::QueryInt(db, "SELECT COALESCE(SUM(l.amount), 0) FROM bud_limits l JOIN bud_items i ON i.uid = l.item_uid WHERE i.kind = 'saving'") -
                                     one::QueryInt(db, "SELECT COALESCE(SUM(t.amount), 0) FROM fin_transactions t JOIN fin_budget_items fi ON fi.id = t.budget_item_id "
                                                       "JOIN bud_items i ON i.uid = fi.uid WHERE t.kind = 'expense' AND i.kind = 'saving'");
                int64_t closedFunded = 0;
                if (tableExists("sav_deposits") && one::QueryInt(db, "SELECT COUNT(*) FROM pragma_table_info('sav_deposits') WHERE name = 'funded'") > 0)
                    closedFunded = one::QueryInt(db, "SELECT COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 1 AND funded = 1");
                const int64_t saving = held - closedFunded;
                const int64_t wallet = spendAlloc - spendUsed;
                const int64_t pending = cash - wallet - saving;
                s.lines.push_back({ L"Chờ chia (chưa chia vào quỹ nào)", one::FormatMoney(pending), -1, pending < 0 ? kRed : kMuted });
                s.lines.push_back({ L"Ví chính (còn lại của các quỹ chi tiêu)", one::FormatMoney(wallet), -1, wallet < 0 ? kRed : kMuted });
                s.lines.push_back({ L"Tiết kiệm (quỹ tiết kiệm đã chia)", one::FormatMoney(saving), -1, RGB(15, 118, 110) });
            }
            if (!s.lines.empty()) {
                f.budgetOver = over;
                rep.sections.push_back(std::move(s));
            }
        });
    }

    // ---- Tiết kiệm: sổ gửi
    if (tableExists("sav_deposits")) {
        guard(L"tiết kiệm", [&] {
            Section s;
            s.title = L"Tiết kiệm";
            s.accent = RGB(15, 118, 110);
            auto open = query("SELECT COUNT(*), COALESCE(SUM(principal), 0) FROM sav_deposits WHERE closed = 0");
            int cnt = 0;
            int64_t principal = 0;
            if (open->Step()) {
                cnt = open->GetInt(0);
                principal = open->GetInt64(1);
            }
            auto newer = query("SELECT COUNT(*), COALESCE(SUM(principal), 0) FROM sav_deposits WHERE start_date >= ?1 AND start_date <= ?2");
            between(*newer, r);
            const bool hasNew = newer->Step() && newer->GetInt(0) > 0;
            auto closed = query("SELECT COUNT(*), COALESCE(SUM(actual_interest), 0) FROM sav_deposits WHERE closed = 1 AND closed_date >= ?1 AND closed_date <= ?2");
            between(*closed, r);
            const bool hasClosed = closed->Step() && closed->GetInt(0) > 0;
            if (cnt > 0 || hasNew || hasClosed) {
                s.lines.push_back({ L"Sổ đang gửi", std::to_wstring(cnt) + L" sổ · " + one::FormatMoney(principal), -1, RGB(15, 118, 110) });
                if (hasNew)
                    s.lines.push_back({ L"Sổ mới gửi trong kỳ", std::to_wstring(newer->GetInt(0)) + L" sổ · " + one::FormatMoney(newer->GetInt64(1)), -1, kMuted });
                if (hasClosed)
                    s.lines.push_back({ L"Sổ đã tất toán trong kỳ", std::to_wstring(closed->GetInt(0)) + L" sổ · lãi " + one::FormatMoney(closed->GetInt64(1)), -1, kGreen });
                auto soon = query("SELECT COUNT(*) FROM sav_deposits WHERE closed = 0 AND kind = 'term' AND date(start_date, '+' || term_months || ' months') <= date(?1, '+30 days')");
                soon->BindDate(1, r.to);
                if (soon->Step() && soon->GetInt(0) > 0)
                    s.lines.push_back({ L"Sổ đáo hạn trong 30 ngày tới", std::to_wstring(soon->GetInt(0)), -1, kOrange });
                rep.sections.push_back(std::move(s));
            }
        });
    }

    // ---- Nhật ký & suy ngẫm
    guard(L"nhật ký", [&] {
        Section s;
        s.title = L"Nhật ký & suy ngẫm";
        s.accent = kPurple;
        if (tableExists("journal_entries")) {
            auto st = query("SELECT COUNT(*), COALESCE(AVG(NULLIF(mood,0)),0) FROM journal_entries WHERE entry_date >= ?1 AND entry_date <= ?2");
            between(*st, r);
            if (st->Step() && st->GetInt(0) > 0) {
                s.lines.push_back({ L"Ngày đã viết nhật ký", std::to_wstring(st->GetInt(0)), -1, kPurple });
                auto m10 = query("SELECT CAST(ROUND(COALESCE(AVG(NULLIF(mood,0)),0)*10) AS INTEGER) FROM journal_entries WHERE entry_date >= ?1 AND entry_date <= ?2");
                between(*m10, r);
                if (m10->Step() && m10->GetInt(0) > 0) {
                    wchar_t b[32];
                    swprintf_s(b, L"%d,%d / 5", m10->GetInt(0) / 10, m10->GetInt(0) % 10);
                    s.lines.push_back({ L"Tâm trạng trung bình", b, -1, kMuted });
                }
            }
        }
        if (tableExists("dailyq_answers")) {
            auto st = query("SELECT COUNT(*) FROM dailyq_answers WHERE day >= ?1 AND day <= ?2 AND answer <> ''");
            between(*st, r);
            if (st->Step() && st->GetInt(0) > 0)
                s.lines.push_back({ L"Câu hỏi mỗi ngày đã trả lời", std::to_wstring(st->GetInt(0)), -1, kPurple });
        }
        if (tableExists("notes_notes")) {
            auto st = query("SELECT COUNT(*) FROM notes_notes WHERE substr(created_at,1,10) >= ?1 AND substr(created_at,1,10) <= ?2");
            between(*st, r);
            if (st->Step() && st->GetInt(0) > 0)
                s.lines.push_back({ L"Ghi chú mới", std::to_wstring(st->GetInt(0)), -1, kMuted });
        }
        if (!s.lines.empty())
            rep.sections.push_back(std::move(s));
    });

    // ---- Nhận xét (đặt lên đầu)
    {
        Section s;
        s.title = L"Nhận xét";
        s.insight = true;
        s.accent = RGB(79, 70, 229);
        auto add = [&](const std::wstring& t, COLORREF c) {
            Line l{ t, L"", -1, c };
            l.bullet = true;
            s.lines.push_back(std::move(l));
        };
        if (future) {
            add(L"Kỳ này chưa bắt đầu nên chưa có gì để tổng kết.", kMuted);
        } else {
            if (f.studySec >= 0) {
                if (f.studySec == 0)
                    add(L"Chưa có thời gian học nào được ghi. Chỉ cần bắt đầu 15 phút cũng đủ để giữ nhịp.", kOrange);
                else if (f.prevStudySec > 0) {
                    const double ch = static_cast<double>(f.studySec - f.prevStudySec) / f.prevStudySec;
                    add(L"Học " + Dur(f.studySec) + (ch >= 0 ? L", tăng " : L", giảm ") + Pct(std::abs(ch)) + L" so với kỳ trước.", ch >= 0 ? kGreen : kRed);
                } else {
                    add(L"Học " + Dur(f.studySec) + L" trong kỳ này.", kGreen);
                }
                if (f.bestHour >= 0 && f.studySec > 0)
                    add(L"Khung giờ học hiệu quả nhất: " + std::to_wstring(f.bestHour) + L"h–" + std::to_wstring((f.bestHour + 1) % 24) + L"h — nên xếp việc khó vào lúc này.", kBlue);
            }
            if (f.checkScheduled > 0) {
                const double rate = static_cast<double>(f.checkDone) / f.checkScheduled;
                if (rate >= 0.8)
                    add(L"Checklist đạt " + Pct(rate) + L" — giữ nhịp rất tốt.", kGreen);
                else if (rate >= 0.5)
                    add(L"Checklist đạt " + Pct(rate) + L" — còn dư địa để cải thiện.", kOrange);
                else
                    add(L"Checklist mới đạt " + Pct(rate) + L". Hãy chọn 1–2 việc quan trọng nhất và làm chắc chúng trước.", kRed);
                if (!f.weakestItem.empty())
                    add(L"Việc hay bị bỏ lỡ nhất: \"" + f.weakestItem + L"\" — thử đổi giờ làm hoặc chia nhỏ ra.", kOrange);
            }
            if (f.budgetOver > 0)
                add(std::to_wstring(f.budgetOver) + L" hạng mục đã vượt hạn mức ngân sách tháng này — xem lại chi tiêu.", kRed);
            if (f.debtOverdue > 0)
                add(std::to_wstring(f.debtOverdue) + L" khoản công nợ đang quá hạn — liên hệ hoặc sắp xếp trả sớm.", kRed);
            if (f.planDone > 0)
                add(L"Hoàn thành " + std::to_wstring(f.planDone) + L" mục kế hoạch.", kGreen);
            if (f.income > 0 || f.expense > 0) {
                if (f.expense > f.income)
                    add(L"Chi (" + one::FormatMoney(f.expense) + L") nhiều hơn thu (" + one::FormatMoney(f.income) + L") trong kỳ này.", kRed);
                else
                    add(L"Thu nhiều hơn chi " + one::FormatMoney(f.income - f.expense) + L" — tốt cho quỹ tiết kiệm.", kGreen);
            }
            if (s.lines.empty() && f.changes == 0)
                add(L"Chưa có dữ liệu nào trong kỳ này. Hãy dùng các module (checklist, học tập, tài chính…) rồi quay lại xem tổng kết.", kMuted);
            else if (s.lines.empty())
                add(L"Có " + std::to_wstring(f.changes) + L" thao tác được ghi nhận trong kỳ này.", kBlue);
        }
        rep.sections.insert(rep.sections.begin(), std::move(s));
    }

    // ---- Ô số liệu lớn (KPI)
    if (!future) {
        if (f.studySec >= 0 && (f.studySec > 0 || f.prevStudySec > 0)) {
            Kpi k;
            k.title = L"Học tập";
            k.value = Dur(f.studySec);
            k.accent = RGB(236, 112, 60);
            if (f.prevStudySec > 0) {
                const double ch = static_cast<double>(f.studySec - f.prevStudySec) / f.prevStudySec;
                k.sub = (ch >= 0 ? L"▲ " : L"▼ ") + Pct(std::abs(ch)) + L" so với kỳ trước";
                k.subColor = ch >= 0 ? kGreen : kRed;
            } else if (f.studyDays > 0) {
                k.sub = std::to_wstring(f.studyDays) + L" ngày có học";
            }
            rep.kpis.push_back(std::move(k));
        }
        if (f.checkScheduled > 0) {
            Kpi k;
            k.title = L"Checklist";
            const double rate = static_cast<double>(f.checkDone) / f.checkScheduled;
            k.value = Pct(rate);
            k.sub = std::to_wstring(f.checkDone) + L"/" + std::to_wstring(f.checkScheduled) + L" việc đã làm";
            k.ratio = rate;
            k.accent = rate >= 0.8 ? kGreen : (rate >= 0.5 ? kOrange : kRed);
            k.subColor = kMuted;
            rep.kpis.push_back(std::move(k));
        }
        if (f.income > 0 || f.expense > 0) {
            Kpi k;
            k.title = L"Thu − chi";
            const int64_t net = f.income - f.expense;
            k.value = (net >= 0 ? L"+" : L"−") + one::FormatMoneyShort(std::llabs(net));
            k.sub = L"Thu " + one::FormatMoneyShort(f.income) + L" · Chi " + one::FormatMoneyShort(f.expense);
            k.accent = net >= 0 ? kGreen : kRed;
            rep.kpis.push_back(std::move(k));
        }
        {
            Kpi k;
            k.title = L"Việc đã làm";
            k.value = std::to_wstring(f.changes);
            k.sub = f.planDone > 0 ? std::to_wstring(f.planDone) + L" mục kế hoạch hoàn thành" : L"thao tác được ghi nhận";
            k.accent = kBlue;
            rep.kpis.push_back(std::move(k));
        }
    }

    // ---- Biểu đồ cột từng ngày (tuần / tháng)
    if (!future && period != Period::Day) {
        bool any = false;
        for (one::Date d = r.from; d < effEnd || d == effEnd; d = d.AddDays(1)) {
            DayPoint dp;
            dp.date = d;
            if (auto it = f.studyByDay.find(d.ToSerial()); it != f.studyByDay.end())
                dp.studySec = it->second;
            any = any || dp.studySec > 0;
            rep.daily.push_back(dp);
        }
        if (!any)
            rep.daily.clear();
    }
    return rep;
}

} // namespace summary
