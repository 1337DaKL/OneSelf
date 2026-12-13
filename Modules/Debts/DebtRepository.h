#pragma once
// Module Công nợ: tiền mình nợ người khác, tiền người khác nợ mình; trả từng phần, hạn trả, lãi (đơn giản), nhắc nhở,
// tổng hợp theo người. Số tiền là đồng (số nguyên).

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace debts {

inline constexpr wchar_t kModuleId[] = L"debts";

enum class Direction { Owe, Lent };   // Owe: mình nợ người khác; Lent: người khác nợ mình

// Quỹ chi tiêu (Chia tiêu dùng) dùng để lấy tiền cho vay / trả nợ: được chia bao nhiêu và đã chi bao nhiêu trong tháng này.
struct QuyOption {
    std::wstring uid, name;
    int64_t      allocated = 0, spent = 0;
    int64_t      Remaining() const { return allocated - spent; }
};
int DefaultQuyIndex(const std::vector<QuyOption>& quy);   // mặc định: quỹ "Dự phòng tháng" (tên có "dự phòng"), không có thì quỹ còn nhiều tiền nhất

struct Debt {
    int64_t                id = 0;
    std::wstring           uid;
    Direction              direction = Direction::Owe;
    std::wstring           person;
    int64_t                principal = 0;
    one::Date              startDate;
    std::optional<one::Date> dueDate;
    std::optional<double>  ratePct;      // lãi đơn, % mỗi năm
    std::wstring           note;
    std::wstring           quyUid;      // chỉ dùng lúc tạo mới khoản cho vay: lấy tiền từ quỹ nào
};

struct Payment {
    int64_t      id = 0;
    std::wstring uid;
    int64_t      debtId = 0;
    one::Date    date;
    int64_t      amount = 0;
    std::wstring note;
    std::wstring quyUid;        // chỉ dùng khi mình trả nợ: trả từ quỹ nào
};

struct DebtRow {
    Debt    debt;
    int64_t paid = 0;
    int64_t remaining = 0;    // gốc còn lại
    int64_t interest = 0;     // lãi tạm tính đến hôm nay (0 nếu không có lãi suất)
    bool    closed() const { return remaining <= 0; }
    bool    overdue = false;  // chưa trả hết và quá hạn
    int     daysToDue = 0;    // âm = quá hạn (chỉ có nghĩa khi có hạn trả)
};

struct Filter {
    enum class Status { Open, Closed, All } status = Status::Open;
    std::optional<Direction> direction;
    std::wstring             search;
};

struct Totals {
    int64_t oweRemaining = 0, lentRemaining = 0;
    int     oweCount = 0, lentCount = 0;
    int     overdueCount = 0;      // cả hai chiều
    int     dueSoonCount = 0;      // đến hạn trong 7 ngày tới
    int64_t paidThisMonth = 0;     // tổng tiền đã trả/thu trong tháng này (cả hai chiều)
};

struct PersonNet {
    std::wstring person;
    int64_t      net = 0;          // > 0: họ nợ mình; < 0: mình nợ họ
    int          count = 0;
};

const wchar_t* DirectionLabel(Direction d);   // "Mình nợ" / "Họ nợ mình"
const char*    DirectionCode(Direction d);
std::optional<Direction> DirectionFromCode(const std::string& c);

class DebtRepository {
public:
    explicit DebtRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<DebtRow>      Debts(const Filter& f);
    std::optional<DebtRow>    Get(int64_t id);
    std::optional<DebtRow>    FindByUid(const std::wstring& uid);
    int64_t                   Save(Debt d);
    void                      Delete(int64_t id);

    std::vector<Payment>      Payments(int64_t debtId);
    int64_t                   AddPayment(Payment p);
    void                      DeletePayment(int64_t paymentId);

    std::vector<std::wstring> Persons();
    std::vector<PersonNet>    PersonNets();     // chỉ các khoản chưa trả hết
    Totals                    Summarize();
    std::vector<QuyOption>    Quy();
    void                      SyncReminders();
    void                      ClearAll();

    void Publish();

private:
    void RequireQuy(const std::wstring& quyUid, int64_t amount);
    void CashOut(int64_t amount, const std::wstring& quyUid, const std::wstring& description);   // báo Thu-Chi ghi một khoản chi từ quỹ
    void CashIn(int64_t amount, const std::wstring& source, const std::wstring& description);    // báo Thu-Chi ghi một khoản thu vào Chờ chia
    DebtRow MakeRow(const Debt& d, const std::vector<Payment>& pays) const;
    one::ICoreServices& core_;
};

} // namespace debts
