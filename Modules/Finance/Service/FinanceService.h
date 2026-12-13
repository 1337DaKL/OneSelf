#pragma once
// Luật nghiệp vụ Tài chính: kiểm tra giao dịch, chia lương, ngân sách, chi lớn dự kiến, đường tích lũy.
// Mọi thao tác ghi trong transaction; ghi lịch sử; phát event "finance.*" (lõi phát sau khi commit).

#include "Modules/Finance/Service/DepositStore.h"
#include <functional>
#include <optional>
#include <map>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Lookup.h"
#include "Modules/Finance/Model/FinanceTypes.h"
#include "Modules/Finance/Repo/FinanceRepository.h"

namespace finance {

struct SavingsRow {
    Date                   date;
    int64_t                planned = 0;
    std::optional<int64_t> actual;     // chỉ có với ngày <= hôm nay
    bool                   isToday = false;
};

class FinanceService {
public:
    explicit FinanceService(one::ICoreServices& core);

    one::ICoreServices& Core() { return core_; }
    FinanceRepository&  Repo() { return repo_; }
    DepositStore&       Deposits() { return deposits_; }

    // ---- Đọc
    std::vector<Fund>         Funds(bool includeArchived = false) { return repo_.ListFunds(includeArchived); }
    std::vector<IncomeSource> Sources() { return repo_.ListIncomeSources(); }
    std::vector<BudgetItem>   Budgets() { return repo_.ListBudgetItems(); }
    std::vector<Transaction>  Transactions(int yyyymm /*0 = mọi tháng*/, std::optional<int64_t> fundId);
    MonthSummary              SummaryFor(int year, int month);
    std::wstring              FundName(int64_t id);

    // ---- Giao dịch
    // Xóa SẠCH dữ liệu Thu-Chi (giao dịch, khoản chi tiêu, nguồn thu, quỹ, sổ, kế hoạch...) rồi tạo lại một ví chính trống để ghi tiếp.
    void ClearAllData();
    // Quỹ "Chờ chia": mọi khoản thu vào đây trước, rồi module Chia tiêu dùng chia sang các khoản quỹ. Tự tạo nếu chưa có.
    int64_t PendingFundId();
    // Tiền đang có chia theo quỹ (đọc bảng của Chia quỹ): Chờ chia, Ví chính (còn lại của các quỹ chi tiêu), Tiết kiệm.
    struct MoneyPools {
        int64_t cash = 0, wallet = 0, saving = 0, pending = 0;
        bool    hasBudget = false;
    };
    MoneyPools Pools();
    // Nguồn thu theo tên người dùng tự gõ khi ghi thu: có rồi thì dùng, chưa có thì tự tạo (không cần quản lý danh sách nguồn thu).
    int64_t EnsureIncomeSource(const std::wstring& name);

    int64_t SaveTransaction(Transaction t);   // id == 0 -> thêm mới
    void    DeleteTransaction(int64_t id);

    // ---- Chia lương
    // overrides: (id khoản ngân sách -> số tiền tháng này) thay cho định mức; nullptr = dùng định mức.
    SplitPlan PrepareSplit(int64_t sourceId, const Date& date, const std::map<int64_t, int64_t>* overrides = nullptr);
    void      ExecuteSplit(const SplitPlan& plan);

    // ---- Danh mục
    int64_t SaveBudget(BudgetItem b);
    bool    DeleteBudget(int64_t id);          // false: đang được dùng -> chỉ ngừng dùng
    void    MoveBudget(int64_t id, int delta);
    int64_t SaveSource(IncomeSource s);
    bool    DeleteSource(int64_t id);          // false: đang được dùng
    one::LookupDescriptor FundLookup() const;

    // ---- Chi lớn dự kiến
    int64_t SavePlanned(PlannedExpense p);
    void    DeletePlanned(int64_t id);
    // Ghi giao dịch chi cho khoản dự kiến và đánh dấu "Đã chi".
    int64_t RecordPlannedPaid(int64_t plannedId, Transaction expense);

    // ---- Đường tích lũy
    int64_t SaveSavingsPlan(SavingsPlan p);
    void    DeleteSavingsPlan(int64_t id);
    int64_t ScopeBalanceAt(const SavingsPlan& plan, const Date& date);
    std::vector<SavingsRow> CompareSavings(const SavingsPlan& plan);

    std::function<std::wstring(const one::ChangeEntry&)> HistoryDescriber();

private:
    void         Validate(const Transaction& t);
    std::wstring Describe(const Transaction& t);
    void         Publish(const char* topic, one::Json payload);

    one::ICoreServices& core_;
    FinanceRepository   repo_;
    DepositStore        deposits_;
};

} // namespace finance
