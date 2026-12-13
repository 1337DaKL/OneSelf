#pragma once
// Module Ngân sách: mỗi THÁNG là một kỳ riêng. Đầu tháng chia "quỹ tháng" (lương hoặc số dư ví chính + dư/âm từ tháng trước) cho các
// khoản ngân sách; chi tiêu ghi bên Tài chính (CHỈ ĐỌC fin_transactions / fin_budget_items) trừ vào từng khoản.
// Cuối tháng còn dư thì cộng vào quỹ tháng sau; chi vượt thì bị trừ vào quỹ tháng sau. Tiền là đồng (số nguyên).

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
    std::wstring month;          // "YYYY-MM"; rỗng khi lưu = tháng hiện tại
    std::wstring itemUid;        // uid hạng mục của Tài chính; rỗng = tổng chi tiêu cả tháng
    int64_t      amount = 0;
    int          alertPct = 80;  // nhắc khi dùng tới % này
};

struct Category {
    std::wstring uid;
    std::wstring name;
    bool         saving = false;   // loại "Tiết kiệm" (còn lại là "Chi tiêu")
};

enum class Level { Ok, Warn, Over };

struct LimitRow {
    Limit        limit;
    std::wstring name;
    bool         total() const { return limit.itemUid.empty(); }
    bool         saving = false;   // quỹ loại Tiết kiệm
    int64_t      spent = 0;
    int64_t      remaining = 0;   // âm = vượt
    int          percent = 0;     // đã dùng bao nhiêu % hạn mức
    Level        level = Level::Ok;
    int64_t      projected = 0;   // dự kiến cả tháng nếu giữ nhịp chi hiện tại (chỉ tháng hiện tại)
};

// Nguồn tiền để chia: ví chính (số dư hiện có) hoặc lương (lương đã nhận trong tháng; chưa nhận thì theo mức lương).
struct Source {
    bool         salary = false;
    std::wstring uid;
    std::wstring name;
    int64_t      amount = 0;
    bool         received = false;   // lương: đã ghi thu trong tháng
    std::wstring Key() const { return (salary ? L"salary:" : L"fund:") + uid; }
};

// Kỳ ngân sách của một tháng (đã chia).
struct Period {
    std::wstring month;
    int64_t      pool = 0;        // quỹ tháng đã chia
    std::wstring source;          // Source::Key() đã dùng
    std::optional<one::Date> from;   // chỉ tính chi tiêu từ ngày này (khi làm lại giữa tháng); rỗng = từ đầu tháng
};

struct MonthStat {
    one::Date month;
    int64_t   allocated = 0;   // tổng đã chia vào các khoản trong tháng
    int64_t   spent = 0;       // tổng đã chi trong tháng (mọi khoản)
};

struct Spend {
    std::wstring name;
    int64_t      spent = 0;
};

struct Overview {
    one::Date             month;            // ngày đầu tháng
    std::vector<LimitRow> rows;             // dòng "tổng" (nếu có) đứng đầu
    std::vector<Spend>    uncapped;         // hạng mục có chi tiêu nhưng chưa được chia
    int64_t               totalSpent = 0;   // tổng chi cả tháng (mọi hạng mục)
    int                   overCount = 0, warnCount = 0;
    int                   daysLeft = 0;     // số ngày còn lại của tháng hiện tại (0 nếu tháng khác)
    bool                  financeMissing = false;
    bool                  hasPeriod = false;   // tháng này đã chia quỹ
    int64_t               pool = 0;            // quỹ tháng đã chia
    int64_t               carryIn = 0;         // dư (+) hoặc vượt (-) từ tháng trước
    int64_t               allocated = 0;       // tổng số đã chia vào các khoản (không tính dòng "tổng cả tháng")
    int64_t               cash = 0;            // tổng tiền đang có (Thu-Chi): chờ chia + còn trong các khoản
    int64_t               remainingSum = 0;    // còn lại trong các khoản CHI TIÊU = "Ví chính"
    int64_t               savingTotal = 0;     // tổng đã chuyển vào các quỹ TIẾT KIỆM (cộng dồn mọi tháng, trừ phần đã chi) — nằm trong module Tiết kiệm
    int64_t               pending = 0;         // "Chờ chia": tiền đã thu nhưng chưa chia vào khoản nào (gồm dư tháng trước; vượt thì trừ)
    int64_t               Unallocated() const { return pool - allocated; }   // quỹ tháng chưa chia vào các khoản
    int64_t               Left() const { return pool - totalSpent; }   // còn lại của quỹ tháng; sẽ chuyển sang tháng sau
    const LimitRow*       TotalRow() const { return !rows.empty() && rows.front().total() ? &rows.front() : nullptr; }
};

// Khoản chi tiêu (Tiền trọ, Tiền ăn...): thuộc module Chia tiêu dùng; Thu-Chi chỉ chọn trong danh sách này khi ghi một khoản chi.
struct Item {
    int64_t      id = 0;
    std::wstring uid, name;
    bool         active = true;
    int          sortOrder = 0;
    bool         saving = false;   // loại: false = Chi tiêu (cộng vào Ví chính), true = Tiết kiệm (chuyển sang module Tiết kiệm)
};

std::wstring MonthKey(const one::Date& d);   // "YYYY-MM"

class BudgetRepository {
public:
    explicit BudgetRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    bool                       FinanceAvailable();
    int64_t                    PendingCash(const one::Date& anyDayInMonth);   // phần Chờ chia thực sự (chưa nằm trong quỹ nào)
    int64_t                    DivisibleCash(const one::Date& anyDayInMonth);   // tiền có thể chia cho tháng này: tổng tiền đang có trừ tiền đã chuyển vào quỹ tiết kiệm từ các tháng trước
    int64_t                    CashTotal();   // tổng tiền đang có theo Thu-Chi (thu - chi + số dư đầu)
    std::vector<Category>      Categories();
    Overview                   Compute(const one::Date& anyDayInMonth);
    int64_t                    AverageSpent(const std::wstring& itemUid, int months = 3);   // trung bình các tháng trước (itemUid rỗng = tổng)
    int64_t                    SpentInMonth(const one::Date& anyDayInMonth);
    std::vector<MonthStat>     History(const one::Date& endMonth, int months);   // `months` tháng kết thúc ở endMonth (cũ -> mới)

    std::vector<Limit>         Limits(const std::wstring& month);
    std::vector<Limit>         AllLimits();
    std::optional<Limit>       Get(int64_t id);
    std::optional<Limit>       FindByUid(const std::wstring& uid);
    std::optional<Limit>       FindByItem(const std::wstring& itemUid, const std::wstring& month);
    int64_t                    Save(Limit l);
    void                       Delete(int64_t id);
    void                       ClearAll();
    std::wstring               NameOf(const std::wstring& itemUid);

    // ---- Khoản chi tiêu
    std::vector<Item>          Items();
    int64_t                    SaveItem(Item it);            // id == 0: thêm mới (xếp cuối)
    void                       DeleteItem(int64_t id);       // xóa luôn phần đã chia cho khoản đó
    void                       MoveItem(int64_t id, int delta);
    void                       ClearItems();
    void                       InitialSync();                // lần đầu: lấy danh sách cũ từ Thu-Chi; rồi báo Thu-Chi cập nhật bản sao của nó

    // ---- Kỳ tháng
    std::optional<Period>      PeriodOf(const std::wstring& month);
    std::vector<Period>        AllPeriods();
    void                       SavePeriod(const Period& p);
    // Làm lại từ đầu: xóa toàn bộ thông tin chia (mọi tháng), đặt quỹ của tháng đó còn `pool` đồng và CHƯA chia; chỉ tính chi tiêu từ hôm nay.
    void                       ResetFresh(const std::wstring& month, int64_t pool);
    int64_t                    CarryIn(const one::Date& anyDayInMonth);   // dư (+) / vượt (-) của tháng trước (0 nếu tháng trước chưa chia)

    // ---- Chia quỹ tháng
    std::vector<Source>        Sources(const one::Date& anyDayInMonth);   // ví chính rồi các nguồn lương
    std::optional<Source>      CurrentSource(const one::Date& anyDayInMonth);
    int64_t                    PreviousAmount(const std::wstring& itemUid, const std::wstring& month);   // số đã chia cho khoản ở tháng gần nhất trước đó
    int64_t                    PlannedAmount(const std::wstring& itemUid);   // định mức cũ đặt trong Tài chính (gợi ý lần đầu)
    // Ghi số tiền chia cho từng hạng mục của tháng (0 = bỏ khoản đó) và quỹ tháng. sourceKey = Source::Key().
    void                       SaveAllocation(const std::wstring& month, const std::wstring& sourceKey, int64_t pool,
                                              const std::vector<std::pair<std::wstring, int64_t>>& amounts, const std::wstring& surplusItemUid);
    std::wstring               SurplusItemUid();   // hạng mục nhận phần tiền dư khi chia tự động

    // Gửi thông báo cho hạng mục mới chạm ngưỡng / vượt trong tháng hiện tại (mỗi mức chỉ báo một lần mỗi tháng).
    void CheckAlerts();
    void Publish();

private:
    struct FundBalance {
        std::wstring uid, name;
        int64_t      balance = 0;
    };
    std::vector<FundBalance> Wallets();
    std::vector<Source> SourcesLegacy(const one::Date& anyDayInMonth);   // cách cũ (ví / lương), không còn dùng
    std::map<std::wstring, int64_t> SpentByItem(const one::Date& from, const one::Date& to, std::map<std::wstring, std::wstring>* names);
    one::ICoreServices& core_;
};

Level LevelOf(int64_t spent, int64_t amount, int alertPct);

} // namespace budget
