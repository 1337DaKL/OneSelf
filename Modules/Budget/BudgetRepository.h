#pragma once
// Module Ngân sách: đặt hạn mức chi tiêu mỗi tháng theo hạng mục (hoặc tổng cả tháng), so với số đã chi lấy từ module Tài chính
// (CHỈ ĐỌC fin_transactions / fin_budget_items). Nhắc khi dùng tới ngưỡng % và khi vượt hạn mức. Tiền là đồng (số nguyên).

#include <map>
#include <set>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace budget {

inline constexpr wchar_t kModuleId[] = L"budget";

struct Limit {
    int64_t      id = 0;
    std::wstring uid;
    std::wstring itemUid;        // uid hạng mục của Tài chính; rỗng = tổng chi tiêu cả tháng
    int64_t      amount = 0;
    int          alertPct = 80;  // nhắc khi dùng tới % này
};

struct Category {
    std::wstring uid;
    std::wstring name;
};

enum class Level { Ok, Warn, Over };

struct LimitRow {
    Limit        limit;
    std::wstring name;
    bool         total() const { return limit.itemUid.empty(); }
    int64_t      spent = 0;
    int64_t      remaining = 0;   // âm = vượt
    int          percent = 0;     // đã dùng bao nhiêu % hạn mức
    Level        level = Level::Ok;
    int64_t      projected = 0;   // dự kiến cả tháng nếu giữ nhịp chi hiện tại (chỉ tháng hiện tại)
};

struct Spend {
    std::wstring name;
    int64_t      spent = 0;
};

struct Overview {
    one::Date            month;           // ngày đầu tháng
    std::vector<LimitRow> rows;           // dòng "tổng" (nếu có) đứng đầu
    std::vector<Spend>    uncapped;       // hạng mục có chi tiêu nhưng chưa đặt hạn mức
    int64_t              totalSpent = 0;  // tổng chi cả tháng (mọi hạng mục)
    int                  overCount = 0, warnCount = 0;
    int                  daysLeft = 0;    // số ngày còn lại của tháng hiện tại (0 nếu tháng khác)
    bool                 financeMissing = false;
    const LimitRow*      TotalRow() const { return !rows.empty() && rows.front().total() ? &rows.front() : nullptr; }
};

class BudgetRepository {
public:
    explicit BudgetRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    bool                       FinanceAvailable();
    std::vector<Category>      Categories();
    Overview                   Compute(const one::Date& anyDayInMonth);
    int64_t                    AverageSpent(const std::wstring& itemUid, int months = 3);   // trung bình các tháng trước (itemUid rỗng = tổng)

    std::vector<Limit>         Limits();
    std::optional<Limit>       Get(int64_t id);
    std::optional<Limit>       FindByUid(const std::wstring& uid);
    std::optional<Limit>       FindByItem(const std::wstring& itemUid);
    int64_t                    Save(Limit l);
    void                       Delete(int64_t id);
    void                       ClearAll();
    std::wstring               NameOf(const std::wstring& itemUid);

    // Gửi thông báo cho hạng mục mới chạm ngưỡng / vượt trong tháng hiện tại (mỗi mức chỉ báo một lần mỗi tháng).
    void CheckAlerts();
    void Publish();

private:
    std::map<std::wstring, int64_t> SpentByItem(const one::Date& from, const one::Date& to, std::map<std::wstring, std::wstring>* names);
    one::ICoreServices& core_;
};

Level LevelOf(int64_t spent, int64_t amount, int alertPct);

} // namespace budget
