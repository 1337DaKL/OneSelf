#pragma once
// Module Tiết kiệm: sổ gửi tiết kiệm ngân hàng (kỳ hạn, lãi, đáo hạn, nhắc nhở) + tổng tiền đã chuyển vào các quỹ loại Tiết kiệm của
// module Chia tiêu dùng. Chỉ ghi chép, không kết nối ngân hàng. Tiền là đồng (số nguyên).

#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"

namespace savings {

inline constexpr wchar_t kModuleId[] = L"savings";

enum class DepositKind { Term, Flexible };   // có kỳ hạn / không kỳ hạn

struct Deposit {
    int64_t                  id = 0;
    std::wstring             uid, name, place, note;
    DepositKind              kind = DepositKind::Term;
    int64_t                  principal = 0;
    double                   rate = 0;          // %/năm
    int                      termMonths = 6;
    one::Date                start;
    bool                     closed = false;
    std::optional<one::Date> closedDate;
    int64_t                  actualInterest = 0;
    bool                     funded = false;   // gửi bằng tiền được chia cho quỹ Tiết kiệm (sổ nhập từ dữ liệu cũ thì false)
};

struct DepositRow {
    Deposit                  d;
    std::optional<one::Date> maturity;
    int                      daysToMaturity = 0;   // âm = đã quá hạn mà chưa tất toán
    bool                     matured = false;
    int64_t                  accrued = 0;          // lãi đã tích lũy đến hôm nay (sổ đã tất toán: lãi thực nhận; quá hạn thì tính đến ngày đáo hạn)
    int64_t                  interest = 0;         // Term: lãi cuối kỳ dự kiến; Flexible: lãi tạm tính đến hôm nay; đã tất toán: lãi thực nhận
};

struct Totals {
    int64_t depositsPrincipal = 0;
    int64_t interestExpected = 0;   // lãi dự kiến của các sổ đang gửi
    int     openDeposits = 0;
    int     dueSoon = 0;            // sổ đáo hạn trong 30 ngày tới
    int     matured = 0;            // sổ đã đáo hạn mà chưa tất toán
    int64_t fromBudget = 0;         // tiền trong quỹ Tiết kiệm (Chia tiêu dùng) còn có thể dùng để gửi sổ mới
    int64_t Total() const { return depositsPrincipal + fromBudget; }
};

int64_t InterestFor(int64_t principal, double rate, int64_t days);
const wchar_t* KindLabel(DepositKind k);

class SavingsRepository {
public:
    explicit SavingsRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<DepositRow>    Deposits(bool openOnly);
    std::optional<DepositRow>  GetDeposit(int64_t id);
    std::optional<DepositRow>  FindDepositByUid(const std::wstring& uid);
    int64_t                    SaveDeposit(Deposit d);
    int64_t                    SaveDepositUnfunded(Deposit d);   // nhập từ dữ liệu cũ / JSON: không bị giới hạn bởi số tiền được chia, đánh dấu sổ cũ
    void                       DeleteDeposit(int64_t id);
    void                       CloseDeposit(int64_t id, const one::Date& when, int64_t actualInterest);

    Totals                     Summarize();
    int64_t                    AvailableToDeposit();   // quỹ Tiết kiệm đã chia - đã chi - gốc các sổ đã gửi / tất toán: còn gửi sổ mới được bấy nhiêu
    void                       SyncReminders();

    int                        ImportFromFinance();  // số sổ nhập từ sổ tiết kiệm cũ của Tài chính; bỏ qua cái đã nhập
    bool                       HasLegacyData();
    void                       ClearAll();
    void                       Publish();

private:
    DepositRow MakeDepositRow(const Deposit& d);
    one::ICoreServices& core_;
    bool legacy_ = false;
};

} // namespace savings
