#pragma once
// Kiểu dữ liệu module Tài chính (không phụ thuộc MFC). Tiền: int64 đơn vị đồng.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/Date.h"

namespace finance {

using one::Date;

inline constexpr wchar_t kModuleId[] = L"finance";

enum class FundKind { Wallet, Saving };

struct Fund {
    int64_t                id = 0;
    std::wstring           uid, name;
    FundKind               kind = FundKind::Saving;
    int64_t                color = 0x5F6368;
    std::optional<int64_t> target;
    int64_t                openingBalance = 0;
    Date                   openingDate;
    bool                   archived = false;
    int64_t                balance = 0;   // tính sẵn khi nạp
};

struct IncomeRate {
    Date         from;
    int64_t      amount = 0;
    std::wstring note;
};

struct IncomeSource {
    int64_t                 id = 0;
    std::wstring            uid, name, kind = L"salary";   // salary | bonus | freelance | other
    int64_t                 fundId = 0;
    bool                    active = true;
    std::vector<IncomeRate> rates;                          // tăng dần theo ngày

    std::optional<int64_t> RateAt(const Date& d) const
    {
        std::optional<int64_t> r;
        for (const auto& x : rates)
            if (x.from <= d)
                r = x.amount;
        return r;
    }
};

enum class AllocMode { Fixed, Percent, Remainder };

struct Allocation {
    int64_t   fundId = 0;
    AllocMode mode = AllocMode::Remainder;
    int64_t   value = 0;   // Fixed: đồng; Percent: 0..100
};

struct BudgetAmount {
    Date    from;
    int64_t amount = 0;
};

struct BudgetItem {
    int64_t                   id = 0;
    std::wstring              uid, name;
    int64_t                   color = 0x1A73E8;
    bool                      active = true;
    std::vector<BudgetAmount> amounts;       // tăng dần theo ngày
    std::vector<Allocation>   allocations;   // rỗng = khoản chi tiêu (tiền ở lại ví)

    int64_t AmountAt(const Date& d) const
    {
        int64_t r = 0;
        for (const auto& a : amounts)
            if (a.from <= d)
                r = a.amount;
        return r;
    }
    bool IsSaving() const { return !allocations.empty(); }
};

enum class TxnKind { Income, Expense, Transfer };

struct Transaction {
    int64_t                id = 0;
    std::wstring           uid;
    Date                   date;
    TxnKind                kind = TxnKind::Expense;
    int64_t                amount = 0;
    std::optional<int64_t> fromFund, toFund, budgetItem, incomeSource;
    std::wstring           description, batch;
};

struct SavingsPoint {
    Date    date;
    int64_t amount = 0;
};

struct SavingsPlan {
    int64_t                   id = 0;
    std::wstring              uid, name, scope = L"all_saving";   // fund | all_saving | all
    std::optional<int64_t>    fundId;
    int64_t                   color = 0x188038;
    std::vector<SavingsPoint> points;
};

enum class PlannedStatus { Planned, Done, Cancelled };

struct PlannedExpense {
    int64_t                id = 0;
    std::wstring           uid, title;
    std::optional<int64_t> estimated, maxAmount;
    std::optional<Date>    due;
    bool                   dueMonth = false;   // độ chính xác tháng (hạn = cuối tháng)
    std::optional<int64_t> fundId;
    PlannedStatus          status = PlannedStatus::Planned;
    std::wstring           link, note;
    std::optional<int64_t> transactionId;
};

// ---- Chia lương
struct SplitLine {
    std::wstring           text;
    int64_t                amount = 0;
    std::optional<int64_t> toFund;       // nullopt = ở lại ví (chi tiêu)
    int64_t                budgetItemId = 0;
};

struct SplitPlan {
    std::wstring              period;         // "YYYY-MM"
    Date                      date;           // ngày ghi giao dịch
    int64_t                   sourceId = 0;
    std::wstring              sourceName;
    int64_t                   income = 0;
    int64_t                   walletFundId = 0;
    std::vector<SplitLine>    lines;          // mọi khoản ngân sách (chuyển quỹ hoặc ở lại ví)
    int64_t                   transferred = 0;
    int64_t                   spending = 0;
    int64_t                   unallocated = 0;   // thu nhập - tổng ngân sách (âm = vượt)
    bool                      alreadyDone = false;
    std::vector<std::wstring> warnings;
};

struct MonthSummary {
    int64_t income = 0, expense = 0;
    std::vector<std::pair<int64_t, int64_t>> spentByBudget;   // (budgetItemId, đã chi)
    int64_t SpentFor(int64_t budgetId) const
    {
        for (const auto& p : spentByBudget)
            if (p.first == budgetId)
                return p.second;
        return 0;
    }
};

const char*  TxnKindCode(TxnKind k);
TxnKind      ParseTxnKind(std::string_view s, bool* ok = nullptr);
std::wstring TxnKindLabel(TxnKind k);
const char*  AllocModeCode(AllocMode m);
AllocMode    ParseAllocMode(std::string_view s, bool* ok = nullptr);
const char*  PlannedStatusCode(PlannedStatus s);
PlannedStatus ParsePlannedStatus(std::string_view s, bool* ok = nullptr);
std::wstring PlannedStatusLabel(PlannedStatus s);
std::wstring PeriodOf(const Date& d);   // "2026-11"

} // namespace finance
