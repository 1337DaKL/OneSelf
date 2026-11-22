#pragma once
// Lưu trữ sổ tiết kiệm (bảng fin_deposits, migration v2 của module Tài chính) + nhắc đáo hạn.

#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Modules/Finance/Model/Deposit.h"

namespace finance {

class DepositStore {
public:
    explicit DepositStore(one::ICoreServices& core) : core_(core) {}

    std::vector<Deposit>   List(bool includeClosed = true);
    std::optional<Deposit> Get(int64_t id);
    std::optional<Deposit> FindByUid(const std::wstring& uid);
    int64_t Save(Deposit d);                 // id == 0 -> thêm
    void    Delete(int64_t id);
    void    Close(int64_t id, const Date& date, int64_t actualInterest);
    void    SyncReminders();                 // nhắc trước ngày đáo hạn 7 ngày, 1 ngày và đúng ngày
    void    Upsert(const Deposit& d);        // nhập JSON (theo uid)
    void    ClearAll();

private:
    void Validate(const Deposit& d);
    one::ICoreServices& core_;
};

const char*  DepositKindCode(DepositKind k);
const char*  InterestModeCode(InterestMode m);
std::wstring DepositKindText(DepositKind k);
std::wstring InterestModeText(InterestMode m);

} // namespace finance
