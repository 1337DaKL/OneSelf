#include "pch.h"
#include "Core/Services/ChangeLog.h"
#include "Core/Sdk/Text.h"
#include <lmcons.h>

namespace one {

ChangeLog::ChangeLog(IDatabase& db) : db_(db)
{
    wchar_t name[UNLEN + 1] = {};
    DWORD len = _countof(name);
    windowsUser_ = ::GetUserNameW(name, &len) ? name : L"user";
}

const char* ChangeLog::ActionCode(ChangeAction a)
{
    switch (a) {
    case ChangeAction::Create:  return "create";
    case ChangeAction::Update:  return "update";
    case ChangeAction::Delete:  return "delete";
    case ChangeAction::Archive: return "archive";
    case ChangeAction::Restore: return "restore";
    case ChangeAction::Import:  return "import";
    case ChangeAction::Move:    return "move";
    }
    return "update";
}

ChangeAction ChangeLog::ParseAction(std::string_view code)
{
    static constexpr ChangeAction all[] = { ChangeAction::Create, ChangeAction::Update, ChangeAction::Delete,
                                            ChangeAction::Archive, ChangeAction::Restore, ChangeAction::Import,
                                            ChangeAction::Move };
    for (auto a : all)
        if (code == ActionCode(a))
            return a;
    return ChangeAction::Update;
}

void ChangeLog::BeginBatch(std::wstring_view description)
{
    if (batchDepth_++ == 0) {
        batchId_ = NewUid();
        batchDesc_ = description;
    }
}

void ChangeLog::EndBatch()
{
    if (batchDepth_ > 0 && --batchDepth_ == 0) {
        batchId_.clear();
        batchDesc_.clear();
    }
}

void ChangeLog::Record(std::wstring_view moduleId, std::wstring_view entityType, std::wstring_view entityUid,
                       ChangeAction action, std::wstring_view field, std::wstring_view oldValue,
                       std::wstring_view newValue)
{
    auto st = db_.Prepare(
        "INSERT INTO core_change_log(batch_id, batch_desc, module_id, entity_type, entity_uid, action, "
        "field, old_value, new_value, changed_at, changed_by) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11)");
    auto optText = [&](int idx, std::wstring_view v) {
        if (v.empty()) st->Bind(idx, nullptr);
        else st->Bind(idx, v);
    };
    optText(1, batchId_);
    optText(2, batchDesc_);
    st->Bind(3, moduleId).Bind(4, entityType).Bind(5, entityUid).BindUtf8(6, ActionCode(action));
    optText(7, field);
    optText(8, oldValue);
    optText(9, newValue);
    st->Bind(10, NowIso()).Bind(11, actor_.empty() ? windowsUser_ : actor_);
    st->Step();
}

std::vector<ChangeEntry> ChangeLog::Query(const ChangeQuery& q)
{
    auto st = db_.Prepare(
        "SELECT id, batch_id, batch_desc, module_id, entity_type, entity_uid, action, field, old_value, "
        "new_value, changed_at, changed_by FROM core_change_log "
        "WHERE (?1 = '' OR module_id = ?1) AND (?2 = '' OR entity_type = ?2) AND (?3 = '' OR entity_uid = ?3) "
        "ORDER BY id DESC LIMIT ?4");
    st->Bind(1, q.moduleId).Bind(2, q.entityType).Bind(3, q.entityUid).Bind(4, q.limit > 0 ? q.limit : 500);

    std::vector<ChangeEntry> out;
    while (st->Step()) {
        ChangeEntry e;
        e.id = st->GetInt64(0);
        e.batchId = st->GetText(1);
        e.batchDesc = st->GetText(2);
        e.moduleId = st->GetText(3);
        e.entityType = st->GetText(4);
        e.entityUid = st->GetText(5);
        e.action = ParseAction(st->GetUtf8(6));
        e.field = st->GetText(7);
        e.oldValue = st->GetText(8);
        e.newValue = st->GetText(9);
        e.changedAt = st->GetText(10);
        e.changedBy = st->GetText(11);
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace one
