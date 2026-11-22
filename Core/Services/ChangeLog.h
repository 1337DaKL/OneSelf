#pragma once

#include <string>
#include <vector>
#include "Core/Sdk/IDatabase.h"
#include "Core/Sdk/IChangeLog.h"

namespace one {

// Lịch sử thay đổi dùng chung cho mọi module (bảng core_change_log).
class ChangeLog {
public:
    explicit ChangeLog(IDatabase& db);

    void BeginBatch(std::wstring_view description);
    void EndBatch();
    void Record(std::wstring_view moduleId, std::wstring_view entityType, std::wstring_view entityUid,
                ChangeAction action, std::wstring_view field, std::wstring_view oldValue,
                std::wstring_view newValue);
    std::vector<ChangeEntry> Query(const ChangeQuery& q);

    // Người thực hiện ghi vào changed_by. Rỗng = tên người dùng Windows. Ví dụ L"import" khi nhập JSON.
    void SetActor(std::wstring actor) { actor_ = std::move(actor); }

    static const char*  ActionCode(ChangeAction a);
    static ChangeAction ParseAction(std::string_view code);

private:
    IDatabase&   db_;
    int          batchDepth_ = 0;
    std::wstring batchId_, batchDesc_;
    std::wstring windowsUser_, actor_;
};

class ScopedChangeLog final : public IChangeLog {
public:
    ScopedChangeLog(ChangeLog& base, std::wstring moduleId) : base_(base), module_(std::move(moduleId)) {}
    void BeginBatch(std::wstring_view description) override { base_.BeginBatch(description); }
    void EndBatch() override { base_.EndBatch(); }
    void Record(std::wstring_view entityType, std::wstring_view entityUid, ChangeAction action,
                std::wstring_view field, std::wstring_view oldValue, std::wstring_view newValue) override
    {
        base_.Record(module_, entityType, entityUid, action, field, oldValue, newValue);
    }
    std::vector<ChangeEntry> Query(const ChangeQuery& q) override
    {
        ChangeQuery scoped = q;
        if (scoped.moduleId.empty())
            scoped.moduleId = module_;
        return base_.Query(scoped);
    }
private:
    ChangeLog&   base_;
    std::wstring module_;
};

} // namespace one
