#pragma once
// Lịch sử thay đổi dùng chung (bảng core_change_log): ai sửa gì, lúc nào.
//
//   ChangeBatch batch(core->History(), L"Dời giai đoạn 2 thêm 2 tháng");
//   core->History().Record(L"item", uid, ChangeAction::Update, L"due_date", oldDue, newDue);

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace one {

enum class ChangeAction { Create, Update, Delete, Archive, Restore, Import, Move };

struct ChangeEntry {
    int64_t      id = 0;
    std::wstring batchId, batchDesc;
    std::wstring moduleId, entityType, entityUid;
    ChangeAction action = ChangeAction::Update;
    std::wstring field, oldValue, newValue;
    std::wstring changedAt, changedBy;
};

struct ChangeQuery {
    std::wstring moduleId;      // rỗng = mọi module (với logger của module: module đó)
    std::wstring entityType;    // rỗng = mọi loại
    std::wstring entityUid;     // rỗng = mọi thực thể
    int          limit = 500;
};

class IChangeLog {
public:
    virtual ~IChangeLog() = default;
    // Gom nhiều thay đổi thành một thao tác (lồng nhau được; chỉ batch ngoài cùng có hiệu lực).
    virtual void BeginBatch(std::wstring_view description) = 0;
    virtual void EndBatch() = 0;
    virtual void Record(std::wstring_view entityType, std::wstring_view entityUid, ChangeAction action,
                        std::wstring_view field = {}, std::wstring_view oldValue = {},
                        std::wstring_view newValue = {}) = 0;
    virtual std::vector<ChangeEntry> Query(const ChangeQuery& q) = 0;
};

class ChangeBatch {
public:
    ChangeBatch(IChangeLog& log, std::wstring_view description) : log_(log) { log_.BeginBatch(description); }
    ChangeBatch(const ChangeBatch&) = delete;
    ChangeBatch& operator=(const ChangeBatch&) = delete;
    ~ChangeBatch() { log_.EndBatch(); }
private:
    IChangeLog& log_;
};

} // namespace one
