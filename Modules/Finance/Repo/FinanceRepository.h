#pragma once
// SQL thuần cho module Tài chính. Không chứa luật nghiệp vụ, không phát event.

#include <optional>
#include <vector>
#include "Core/Sdk/IDatabase.h"
#include "Modules/Finance/Model/FinanceTypes.h"

namespace finance {

class FinanceRepository {
public:
    explicit FinanceRepository(one::IDatabase& db) : db_(db) {}
    one::IDatabase& Db() { return db_; }

    // ---- Quỹ
    std::vector<Fund>   ListFunds(bool includeArchived = true);   // kèm số dư hiện tại
    std::optional<Fund> GetFund(int64_t id);
    std::optional<Fund> FindFundByUid(const std::wstring& uid);
    int64_t InsertFund(const Fund& f, int sortOrder);
    void    UpdateFund(const Fund& f, int sortOrder);
    int64_t BalanceAt(int64_t fundId, const Date& date);          // số dư cuối ngày date

    // ---- Nguồn thu
    std::vector<IncomeSource>   ListIncomeSources();
    std::optional<IncomeSource> FindSourceByUid(const std::wstring& uid);
    int64_t InsertSource(const IncomeSource& s, int sortOrder);
    void    UpdateSource(const IncomeSource& s, int sortOrder);
    void    ReplaceRates(int64_t sourceId, const std::vector<IncomeRate>& rates);
    void    DeleteSource(int64_t id);
    int64_t CountSourceUsage(int64_t id);

    // ---- Ngân sách
    std::vector<BudgetItem>   ListBudgetItems();
    std::optional<BudgetItem> FindBudgetByUid(const std::wstring& uid);
    int64_t InsertBudget(const BudgetItem& b, int sortOrder);
    void    UpdateBudget(const BudgetItem& b);
    void    SetBudgetOrder(int64_t id, int sortOrder);
    void    ReplaceAmounts(int64_t budgetId, const std::vector<BudgetAmount>& amounts);
    void    ReplaceAllocations(int64_t budgetId, const std::vector<Allocation>& allocations);
    void    DeleteBudget(int64_t id);
    int64_t CountBudgetUsage(int64_t id);
    int     NextBudgetOrder();

    // ---- Giao dịch
    std::vector<Transaction>   ListTransactions(std::optional<Date> from, std::optional<Date> to,
                                                std::optional<int64_t> fundId);
    std::optional<Transaction> GetTransaction(int64_t id);
    std::optional<Transaction> FindTransactionByUid(const std::wstring& uid);
    int64_t InsertTransaction(const Transaction& t);
    void    UpdateTransaction(const Transaction& t);
    void    DeleteTransaction(int64_t id);
    MonthSummary Summarize(const Date& first, const Date& last);
    std::vector<int> MonthsWithTransactions();   // y*100+m, giảm dần

    // ---- Chia lương
    bool    IsSplitDone(const std::wstring& period, int64_t sourceId);
    void    InsertSplit(const std::wstring& period, int64_t sourceId, int64_t income, const std::wstring& batch);

    // ---- Đường tích lũy
    std::vector<SavingsPlan>   ListSavingsPlans();
    std::optional<SavingsPlan> FindSavingsPlanByUid(const std::wstring& uid);
    int64_t InsertSavingsPlan(const SavingsPlan& p, int sortOrder);
    void    UpdateSavingsPlan(const SavingsPlan& p);
    void    ReplacePoints(int64_t planId, const std::vector<SavingsPoint>& points);
    void    DeleteSavingsPlan(int64_t id);

    // ---- Chi lớn dự kiến
    std::vector<PlannedExpense>   ListPlanned();
    std::optional<PlannedExpense> GetPlanned(int64_t id);
    std::optional<PlannedExpense> FindPlannedByUid(const std::wstring& uid);
    std::vector<PlannedExpense>   FindPlannedByLink(const std::wstring& ref);
    int64_t InsertPlanned(const PlannedExpense& p, int sortOrder);
    void    UpdatePlanned(const PlannedExpense& p);
    void    DeletePlanned(int64_t id);
    int     NextPlannedOrder();

private:
    static Transaction    ReadTxn(one::IStatement& st);
    static PlannedExpense ReadPlanned(one::IStatement& st);
    one::IDatabase& db_;
};

} // namespace finance
