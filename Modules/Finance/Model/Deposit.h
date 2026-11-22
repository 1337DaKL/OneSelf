#pragma once
// Sổ tiết kiệm / nơi để tiền tiết kiệm — CHỈ để ghi chép & thống kê (không kết nối ngân hàng).
// Lãi tính theo ngày thực tế / 365 như cách các ngân hàng Việt Nam thường dùng; kết quả là ước tính.

#include <cmath>
#include <optional>
#include <string>
#include "Core/Sdk/Date.h"

namespace finance {

using one::Date;

enum class DepositKind { Term, Flexible };              // có kỳ hạn / không kỳ hạn - để tại chỗ
enum class InterestMode { AtMaturity, Monthly };       // lĩnh cuối kỳ / lĩnh hằng tháng

struct Deposit {
    int64_t                id = 0;
    std::wstring           uid, name, place, note;     // place: "Vietcombank CN..., app Timo, két nhà..."
    DepositKind            kind = DepositKind::Term;
    int64_t                principal = 0;              // tiền gốc (đồng)
    double                 rate = 0;                   // %/năm
    int                    termMonths = 6;             // Term
    Date                   startDate;
    InterestMode           mode = InterestMode::AtMaturity;
    bool                   rollover = false;           // tự tái tục khi đáo hạn (lãi nhập gốc nếu lĩnh cuối kỳ)
    std::optional<int64_t> fundId;                     // quỹ mà khoản này thuộc về (tùy chọn)
    bool                   closed = false;
    Date                   closedDate;
    int64_t                actualInterest = 0;         // lãi thực nhận khi tất toán
};

// Kỳ hiện tại của sổ (sau các lần tái tục).
struct DepositCycle {
    Date    start, maturity;    // maturity không hợp lệ với Flexible
    int64_t principal = 0;
    int     rolled = 0;         // số lần đã tái tục
    bool    matured = false;    // đã đáo hạn mà chưa tất toán (không tái tục)
};

inline int64_t InterestFor(int64_t principal, double rate, int64_t days)
{
    if (days <= 0 || principal <= 0 || rate <= 0)
        return 0;
    return static_cast<int64_t>(std::llround(static_cast<double>(principal) * rate / 100.0 * static_cast<double>(days) / 365.0));
}

inline DepositCycle CurrentCycle(const Deposit& d, const Date& today)
{
    DepositCycle c;
    c.start = d.startDate;
    c.principal = d.principal;
    if (d.kind == DepositKind::Flexible || d.termMonths <= 0 || !d.startDate.IsValid())
        return c;
    c.maturity = c.start.AddMonths(d.termMonths);
    const Date ref = d.closed && d.closedDate.IsValid() ? d.closedDate : today;
    while (!d.closed && d.rollover && c.maturity.ToSerial() <= ref.ToSerial() && c.rolled < 600) {
        if (d.mode == InterestMode::AtMaturity)
            c.principal += InterestFor(c.principal, d.rate, c.maturity.ToSerial() - c.start.ToSerial());
        c.start = c.maturity;
        c.maturity = c.start.AddMonths(d.termMonths);
        ++c.rolled;
    }
    c.matured = !d.closed && c.maturity.ToSerial() <= ref.ToSerial();
    return c;
}

// Lãi dự kiến của kỳ hiện tại (Term) hoặc của 1 năm (Flexible).
inline int64_t ExpectedInterest(const Deposit& d, const Date& today)
{
    const DepositCycle c = CurrentCycle(d, today);
    if (d.kind == DepositKind::Flexible)
        return InterestFor(c.principal, d.rate, 365);
    return InterestFor(c.principal, d.rate, c.maturity.ToSerial() - c.start.ToSerial());
}

// Lãi đã "chạy" tới hôm nay (ước tính, kể cả các kỳ đã tái tục).
inline int64_t AccruedInterest(const Deposit& d, const Date& today)
{
    if (!d.startDate.IsValid())
        return 0;
    if (d.closed)
        return d.actualInterest;
    const DepositCycle c = CurrentCycle(d, today);
    int64_t earnedBefore = c.principal - d.principal;   // lãi đã nhập gốc qua các lần tái tục
    if (d.kind == DepositKind::Term && d.mode == InterestMode::Monthly && c.rolled > 0) {
        Date s = d.startDate;
        for (int i = 0; i < c.rolled; ++i) {
            const Date m = s.AddMonths(d.termMonths);
            earnedBefore += InterestFor(d.principal, d.rate, m.ToSerial() - s.ToSerial());
            s = m;
        }
    }
    const Date end = d.kind == DepositKind::Term && c.maturity.ToSerial() < today.ToSerial() ? c.maturity : today;
    return earnedBefore + InterestFor(c.principal, d.rate, end.ToSerial() - c.start.ToSerial());
}

} // namespace finance
