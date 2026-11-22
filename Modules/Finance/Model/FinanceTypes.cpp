#include "pch.h"
#include "Modules/Finance/Model/FinanceTypes.h"

namespace finance {

const char* TxnKindCode(TxnKind k)
{
    switch (k) {
    case TxnKind::Income:   return "income";
    case TxnKind::Transfer: return "transfer";
    default:                return "expense";
    }
}

TxnKind ParseTxnKind(std::string_view s, bool* ok)
{
    if (ok) *ok = true;
    if (s == "income") return TxnKind::Income;
    if (s == "expense") return TxnKind::Expense;
    if (s == "transfer") return TxnKind::Transfer;
    if (ok) *ok = false;
    return TxnKind::Expense;
}

std::wstring TxnKindLabel(TxnKind k)
{
    switch (k) {
    case TxnKind::Income:   return L"Thu";
    case TxnKind::Transfer: return L"Chuyển quỹ";
    default:                return L"Chi";
    }
}

const char* AllocModeCode(AllocMode m)
{
    switch (m) {
    case AllocMode::Fixed:   return "fixed";
    case AllocMode::Percent: return "percent";
    default:                 return "remainder";
    }
}

AllocMode ParseAllocMode(std::string_view s, bool* ok)
{
    if (ok) *ok = true;
    if (s == "fixed") return AllocMode::Fixed;
    if (s == "percent") return AllocMode::Percent;
    if (s == "remainder") return AllocMode::Remainder;
    if (ok) *ok = false;
    return AllocMode::Remainder;
}

const char* PlannedStatusCode(PlannedStatus s)
{
    switch (s) {
    case PlannedStatus::Done:      return "done";
    case PlannedStatus::Cancelled: return "cancelled";
    default:                       return "planned";
    }
}

PlannedStatus ParsePlannedStatus(std::string_view s, bool* ok)
{
    if (ok) *ok = true;
    if (s == "planned") return PlannedStatus::Planned;
    if (s == "done") return PlannedStatus::Done;
    if (s == "cancelled") return PlannedStatus::Cancelled;
    if (ok) *ok = false;
    return PlannedStatus::Planned;
}

std::wstring PlannedStatusLabel(PlannedStatus s)
{
    switch (s) {
    case PlannedStatus::Done:      return L"Đã chi";
    case PlannedStatus::Cancelled: return L"Hủy";
    default:                       return L"Dự kiến";
    }
}

std::wstring PeriodOf(const Date& d)
{
    wchar_t buf[16];
    swprintf_s(buf, L"%04d-%02d", d.y, d.m);
    return buf;
}

} // namespace finance
