#include "pch.h"
#include "Modules/Planner/Repo/PlannerRepository.h"
#include "Core/Sdk/Text.h"

namespace planner {

namespace {

constexpr char kItemColumns[] =
    "id, uid, plan_id, parent_id, kind_id, title, description, criteria, start_date, start_precision, "
    "due_date, due_precision, status_id, priority_id, weight, progress_manual, origin_uid, sort_order, "
    "completed_at, created_at, updated_at";

constexpr char kPlanColumns[] =
    "id, uid, title, description, start_date, start_precision, end_date, end_precision, state, version_no, "
    "previous_plan_id, archived_at, archive_note, sort_order";

void BindDateValue(one::IStatement& st, int dateIdx, int precIdx, const DateValue& v)
{
    st.BindDate(dateIdx, v.date);
    st.BindUtf8(precIdx, PrecisionCode(v.precision));
}

DateValue ReadDateValue(one::IStatement& st, int dateCol, int precCol)
{
    DateValue v;
    v.date = st.GetDate(dateCol);
    v.precision = ParsePrecision(st.GetUtf8(precCol));
    return v;
}

void BindOptText(one::IStatement& st, int idx, const std::wstring& v)
{
    if (v.empty())
        st.Bind(idx, nullptr);
    else
        st.Bind(idx, v);
}

} // namespace

// ---------------------------------------------------------------------------
Catalog PlannerRepository::LoadCatalog()
{
    Catalog c;
    {
        auto st = db_.Prepare("SELECT id, uid, name, color, category, is_default FROM plan_statuses ORDER BY sort_order, id");
        while (st->Step()) {
            Status s;
            s.id = st->GetInt64(0);
            s.uid = st->GetText(1);
            s.name = st->GetText(2);
            s.color = st->IsNull(3) ? 0x9AA0A6 : st->GetInt64(3);
            s.category = ParseCategory(st->GetUtf8(4));
            s.isDefault = st->GetBool(5);
            c.statuses.push_back(std::move(s));
        }
    }
    {
        auto st = db_.Prepare("SELECT id, uid, name, level, color FROM plan_priorities ORDER BY sort_order, id");
        while (st->Step()) {
            Priority p;
            p.id = st->GetInt64(0);
            p.uid = st->GetText(1);
            p.name = st->GetText(2);
            p.level = st->GetInt(3);
            p.color = st->IsNull(4) ? 0x9AA0A6 : st->GetInt64(4);
            c.priorities.push_back(std::move(p));
        }
    }
    {
        auto st = db_.Prepare("SELECT id, uid, name, color FROM plan_tags ORDER BY sort_order, id");
        while (st->Step()) {
            Tag t;
            t.id = st->GetInt64(0);
            t.uid = st->GetText(1);
            t.name = st->GetText(2);
            t.color = st->IsNull(3) ? 0x9AA0A6 : st->GetInt64(3);
            c.tags.push_back(std::move(t));
        }
    }
    {
        auto st = db_.Prepare(
            "SELECT id, uid, name, allow_children, is_point, counts_progress FROM plan_item_kinds ORDER BY sort_order, id");
        while (st->Step()) {
            ItemKind k;
            k.id = st->GetInt64(0);
            k.uid = st->GetText(1);
            k.name = st->GetText(2);
            k.allowChildren = st->GetBool(3);
            k.isPoint = st->GetBool(4);
            k.countsProgress = st->GetBool(5);
            c.kinds.push_back(std::move(k));
        }
    }
    return c;
}

// ---------------------------------------------------------------------------
Plan PlannerRepository::ReadPlan(one::IStatement& st)
{
    Plan p;
    p.id = st.GetInt64(0);
    p.uid = st.GetText(1);
    p.title = st.GetText(2);
    p.description = st.GetText(3);
    p.start = ReadDateValue(st, 4, 5);
    p.end = ReadDateValue(st, 6, 7);
    p.archived = st.GetUtf8(8) == "archived";
    p.version = st.GetInt(9);
    p.previousPlanId = st.GetOptInt64(10);
    p.archivedAt = st.GetText(11);
    p.archiveNote = st.GetText(12);
    p.sortOrder = st.GetInt64(13);
    return p;
}

std::vector<Plan> PlannerRepository::ListPlans()
{
    std::vector<Plan> out;
    auto st = db_.Prepare(std::string("SELECT ") + kPlanColumns +
                          " FROM plan_plans ORDER BY (state = 'archived'), sort_order, id");
    while (st->Step())
        out.push_back(ReadPlan(*st));
    return out;
}

std::optional<Plan> PlannerRepository::GetPlan(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kPlanColumns + " FROM plan_plans WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadPlan(*st);
}

std::optional<Plan> PlannerRepository::FindPlanByUid(const std::wstring& uid)
{
    auto st = db_.Prepare(std::string("SELECT ") + kPlanColumns + " FROM plan_plans WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadPlan(*st);
}

int64_t PlannerRepository::InsertPlan(const Plan& p)
{
    auto st = db_.Prepare(
        "INSERT INTO plan_plans(uid, title, description, start_date, start_precision, end_date, end_precision, "
        "state, version_no, previous_plan_id, archived_at, archive_note, sort_order, created_at, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, "
        "(SELECT COALESCE(MAX(sort_order), 0) + 1 FROM plan_plans), ?13, ?13)");
    st->Bind(1, p.uid).Bind(2, p.title);
    BindOptText(*st, 3, p.description);
    BindDateValue(*st, 4, 5, p.start);
    BindDateValue(*st, 6, 7, p.end);
    st->BindUtf8(8, p.archived ? "archived" : "active").Bind(9, p.version).BindOpt(10, p.previousPlanId);
    BindOptText(*st, 11, p.archivedAt);
    BindOptText(*st, 12, p.archiveNote);
    st->Bind(13, one::NowIso());
    st->Step();
    return db_.LastInsertId();
}

void PlannerRepository::UpdatePlan(const Plan& p)
{
    auto st = db_.Prepare(
        "UPDATE plan_plans SET title = ?2, description = ?3, start_date = ?4, start_precision = ?5, "
        "end_date = ?6, end_precision = ?7, updated_at = ?8 WHERE id = ?1");
    st->Bind(1, p.id).Bind(2, p.title);
    BindOptText(*st, 3, p.description);
    BindDateValue(*st, 4, 5, p.start);
    BindDateValue(*st, 6, 7, p.end);
    st->Bind(8, one::NowIso());
    st->Step();
}

void PlannerRepository::SetPlanArchived(int64_t id, const std::wstring& note)
{
    auto st = db_.Prepare(
        "UPDATE plan_plans SET state = 'archived', archived_at = ?2, archive_note = ?3, updated_at = ?2 WHERE id = ?1");
    st->Bind(1, id).Bind(2, one::NowIso());
    BindOptText(*st, 3, note);
    st->Step();
}

void PlannerRepository::UpdatePlanAll(const Plan& p)
{
    auto st = db_.Prepare(
        "UPDATE plan_plans SET title = ?2, description = ?3, start_date = ?4, start_precision = ?5, end_date = ?6, "
        "end_precision = ?7, state = ?8, version_no = ?9, archived_at = ?10, archive_note = ?11, updated_at = ?12 "
        "WHERE id = ?1");
    st->Bind(1, p.id).Bind(2, p.title);
    BindOptText(*st, 3, p.description);
    BindDateValue(*st, 4, 5, p.start);
    BindDateValue(*st, 6, 7, p.end);
    st->BindUtf8(8, p.archived ? "archived" : "active").Bind(9, p.version);
    BindOptText(*st, 10, p.archivedAt);
    BindOptText(*st, 11, p.archiveNote);
    st->Bind(12, one::NowIso());
    st->Step();
}

void PlannerRepository::SetPreviousPlan(int64_t id, std::optional<int64_t> previousId)
{
    auto st = db_.Prepare("UPDATE plan_plans SET previous_plan_id = ?2 WHERE id = ?1");
    st->Bind(1, id).BindOpt(2, previousId);
    st->Step();
}

void PlannerRepository::MoveItemToPlan(int64_t itemId, int64_t planId)
{
    auto st = db_.Prepare("UPDATE plan_items SET plan_id = ?2 WHERE id = ?1");
    st->Bind(1, itemId).Bind(2, planId);
    st->Step();
}

void PlannerRepository::SetCompletedAt(int64_t itemId, const std::wstring& completedAt)
{
    auto st = db_.Prepare("UPDATE plan_items SET completed_at = ?2 WHERE id = ?1");
    st->Bind(1, itemId);
    BindOptText(*st, 2, completedAt);
    st->Step();
}

void PlannerRepository::DeletePlan(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM plan_plans WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

// ---------------------------------------------------------------------------
PlanItem PlannerRepository::ReadItem(one::IStatement& st)
{
    PlanItem it;
    it.id = st.GetInt64(0);
    it.uid = st.GetText(1);
    it.planId = st.GetInt64(2);
    it.parentId = st.GetOptInt64(3);
    it.kindId = st.GetInt64(4);
    it.title = st.GetText(5);
    it.description = st.GetText(6);
    it.criteria = st.GetText(7);
    it.start = ReadDateValue(st, 8, 9);
    it.due = ReadDateValue(st, 10, 11);
    it.statusId = st.GetInt64(12);
    it.priorityId = st.GetOptInt64(13);
    it.weight = st.IsNull(14) ? 1.0 : st.GetDouble(14);
    if (!st.IsNull(15))
        it.progressManual = st.GetInt(15);
    it.originUid = st.GetText(16);
    it.sortOrder = st.GetInt64(17);
    it.completedAt = st.GetText(18);
    it.createdAt = st.GetText(19);
    it.updatedAt = st.GetText(20);
    return it;
}

std::vector<PlanItem> PlannerRepository::ListItems(int64_t planId)
{
    std::vector<PlanItem> raw;
    {
        auto st = db_.Prepare(std::string("SELECT ") + kItemColumns +
                              " FROM plan_items WHERE plan_id = ?1 ORDER BY sort_order, id");
        st->Bind(1, planId);
        while (st->Step())
            raw.push_back(ReadItem(*st));
    }
    std::map<int64_t, PlanItem*> byId;
    for (auto& it : raw)
        byId[it.id] = &it;
    {
        auto st = db_.Prepare(
            "SELECT t.item_id, t.tag_id FROM plan_item_tags t JOIN plan_items i ON i.id = t.item_id "
            "JOIN plan_tags g ON g.id = t.tag_id WHERE i.plan_id = ?1 ORDER BY g.sort_order");
        st->Bind(1, planId);
        while (st->Step()) {
            auto f = byId.find(st->GetInt64(0));
            if (f != byId.end())
                f->second->tagIds.push_back(st->GetInt64(1));
        }
    }
    {
        auto st = db_.Prepare(
            "SELECT l.item_id, l.ref, l.relation FROM plan_item_links l JOIN plan_items i ON i.id = l.item_id "
            "WHERE i.plan_id = ?1 ORDER BY l.id");
        st->Bind(1, planId);
        while (st->Step()) {
            auto f = byId.find(st->GetInt64(0));
            if (f != byId.end())
                f->second->links.push_back({ st->GetText(1), st->GetText(2) });
        }
    }

    // Sắp theo thứ tự cây: cha trước, con theo sort_order (raw đã sắp theo sort_order).
    std::vector<PlanItem> ordered;
    ordered.reserve(raw.size());
    std::map<std::optional<int64_t>, std::vector<PlanItem*>> children;
    for (auto& it : raw) {
        std::optional<int64_t> parent = it.parentId;
        if (parent && !byId.count(*parent))
            parent.reset();   // phòng dữ liệu hỏng: cha không tồn tại -> coi như gốc
        children[parent].push_back(&it);
    }
    std::function<void(std::optional<int64_t>)> walk = [&](std::optional<int64_t> parent) {
        auto f = children.find(parent);
        if (f == children.end())
            return;
        for (PlanItem* it : f->second) {
            ordered.push_back(*it);
            walk(it->id);
        }
    };
    walk(std::nullopt);
    return ordered;
}

std::optional<PlanItem> PlannerRepository::GetItem(int64_t id)
{
    auto st = db_.Prepare(std::string("SELECT ") + kItemColumns + " FROM plan_items WHERE id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    PlanItem it = ReadItem(*st);
    {
        auto t = db_.Prepare(
            "SELECT t.tag_id FROM plan_item_tags t JOIN plan_tags g ON g.id = t.tag_id WHERE t.item_id = ?1 "
            "ORDER BY g.sort_order");
        t->Bind(1, id);
        while (t->Step())
            it.tagIds.push_back(t->GetInt64(0));
    }
    {
        auto l = db_.Prepare("SELECT ref, relation FROM plan_item_links WHERE item_id = ?1 ORDER BY id");
        l->Bind(1, id);
        while (l->Step())
            it.links.push_back({ l->GetText(0), l->GetText(1) });
    }
    return it;
}

std::optional<PlanItem> PlannerRepository::FindItemByUid(const std::wstring& uid)
{
    auto st = db_.Prepare("SELECT id FROM plan_items WHERE uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return GetItem(st->GetInt64(0));
}

std::optional<PlanItem> PlannerRepository::FindLatestByOrigin(const std::wstring& originUid)
{
    // Đi theo chuỗi origin_uid tới phiên bản mới nhất (tối đa 50 bước để tránh vòng lặp).
    std::wstring current = originUid;
    std::optional<int64_t> found;
    for (int i = 0; i < 50; ++i) {
        auto st = db_.Prepare("SELECT id, uid FROM plan_items WHERE origin_uid = ?1 ORDER BY id DESC LIMIT 1");
        st->Bind(1, current);
        if (!st->Step())
            break;
        found = st->GetInt64(0);
        current = st->GetText(1);
    }
    return found ? GetItem(*found) : std::nullopt;
}

void PlannerRepository::SaveTags(int64_t itemId, const std::vector<int64_t>& tagIds)
{
    auto del = db_.Prepare("DELETE FROM plan_item_tags WHERE item_id = ?1");
    del->Bind(1, itemId);
    del->Step();
    auto ins = db_.Prepare("INSERT OR IGNORE INTO plan_item_tags(item_id, tag_id) VALUES(?1, ?2)");
    for (int64_t tag : tagIds) {
        ins->Reset();
        ins->Bind(1, itemId).Bind(2, tag);
        ins->Step();
    }
}

void PlannerRepository::SaveLinks(int64_t itemId, const std::vector<ItemLink>& links)
{
    auto del = db_.Prepare("DELETE FROM plan_item_links WHERE item_id = ?1");
    del->Bind(1, itemId);
    del->Step();
    auto ins = db_.Prepare("INSERT INTO plan_item_links(item_id, ref, relation) VALUES(?1, ?2, ?3)");
    for (const auto& l : links) {
        ins->Reset();
        ins->Bind(1, itemId).Bind(2, l.ref).Bind(3, l.relation.empty() ? std::wstring(L"related") : l.relation);
        ins->Step();
    }
}

int64_t PlannerRepository::InsertItem(const PlanItem& it)
{
    auto st = db_.Prepare(
        "INSERT INTO plan_items(uid, plan_id, parent_id, kind_id, title, description, criteria, start_date, "
        "start_precision, due_date, due_precision, status_id, priority_id, weight, progress_manual, origin_uid, "
        "sort_order, completed_at, created_at, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?19)");
    st->Bind(1, it.uid).Bind(2, it.planId).BindOpt(3, it.parentId).Bind(4, it.kindId).Bind(5, it.title);
    BindOptText(*st, 6, it.description);
    BindOptText(*st, 7, it.criteria);
    BindDateValue(*st, 8, 9, it.start);
    BindDateValue(*st, 10, 11, it.due);
    st->Bind(12, it.statusId).BindOpt(13, it.priorityId).Bind(14, it.weight).BindOpt(15, it.progressManual);
    BindOptText(*st, 16, it.originUid);
    st->Bind(17, it.sortOrder);
    BindOptText(*st, 18, it.completedAt);
    st->Bind(19, it.createdAt.empty() ? one::NowIso() : it.createdAt);
    st->Step();
    const int64_t id = db_.LastInsertId();
    SaveTags(id, it.tagIds);
    SaveLinks(id, it.links);
    return id;
}

void PlannerRepository::UpdateItem(const PlanItem& it)
{
    auto st = db_.Prepare(
        "UPDATE plan_items SET kind_id = ?2, title = ?3, description = ?4, criteria = ?5, start_date = ?6, "
        "start_precision = ?7, due_date = ?8, due_precision = ?9, status_id = ?10, priority_id = ?11, "
        "weight = ?12, progress_manual = ?13, completed_at = ?14, updated_at = ?15 WHERE id = ?1");
    st->Bind(1, it.id).Bind(2, it.kindId).Bind(3, it.title);
    BindOptText(*st, 4, it.description);
    BindOptText(*st, 5, it.criteria);
    BindDateValue(*st, 6, 7, it.start);
    BindDateValue(*st, 8, 9, it.due);
    st->Bind(10, it.statusId).BindOpt(11, it.priorityId).Bind(12, it.weight).BindOpt(13, it.progressManual);
    BindOptText(*st, 14, it.completedAt);
    st->Bind(15, one::NowIso());
    st->Step();
    SaveTags(it.id, it.tagIds);
    SaveLinks(it.id, it.links);
}

void PlannerRepository::DeleteItem(int64_t id)
{
    auto st = db_.Prepare("DELETE FROM plan_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
}

void PlannerRepository::SetStatus(int64_t id, int64_t statusId, const std::wstring& completedAt)
{
    auto st = db_.Prepare("UPDATE plan_items SET status_id = ?2, completed_at = ?3, updated_at = ?4 WHERE id = ?1");
    st->Bind(1, id).Bind(2, statusId);
    BindOptText(*st, 3, completedAt);
    st->Bind(4, one::NowIso());
    st->Step();
}

void PlannerRepository::SetDates(int64_t id, const DateValue& start, const DateValue& due)
{
    auto st = db_.Prepare(
        "UPDATE plan_items SET start_date = ?2, start_precision = ?3, due_date = ?4, due_precision = ?5, "
        "updated_at = ?6 WHERE id = ?1");
    st->Bind(1, id);
    BindDateValue(*st, 2, 3, start);
    BindDateValue(*st, 4, 5, due);
    st->Bind(6, one::NowIso());
    st->Step();
}

void PlannerRepository::SetParentAndOrder(int64_t id, std::optional<int64_t> parentId, int64_t sortOrder)
{
    auto st = db_.Prepare("UPDATE plan_items SET parent_id = ?2, sort_order = ?3, updated_at = ?4 WHERE id = ?1");
    st->Bind(1, id).BindOpt(2, parentId).Bind(3, sortOrder).Bind(4, one::NowIso());
    st->Step();
}

std::vector<int64_t> PlannerRepository::SiblingIds(int64_t planId, std::optional<int64_t> parentId)
{
    auto st = db_.Prepare(
        "SELECT id FROM plan_items WHERE plan_id = ?1 AND parent_id IS ?2 ORDER BY sort_order, id");
    st->Bind(1, planId).BindOpt(2, parentId);
    std::vector<int64_t> out;
    while (st->Step())
        out.push_back(st->GetInt64(0));
    return out;
}

int64_t PlannerRepository::NextSortOrder(int64_t planId, std::optional<int64_t> parentId)
{
    auto st = db_.Prepare(
        "SELECT COALESCE(MAX(sort_order), 0) + 1024 FROM plan_items WHERE plan_id = ?1 AND parent_id IS ?2");
    st->Bind(1, planId).BindOpt(2, parentId);
    return st->Step() ? st->GetInt64(0) : 1024;
}

int PlannerRepository::CountOverdueActive(const Date& today)
{
    auto st = db_.Prepare(
        "SELECT COUNT(*) FROM plan_items i JOIN plan_plans p ON p.id = i.plan_id "
        "JOIN plan_statuses s ON s.id = i.status_id "
        "WHERE p.state = 'active' AND i.due_date IS NOT NULL AND i.due_date < ?1 "
        "AND s.category NOT IN ('done', 'cancelled')");
    st->BindUtf8(1, today.ToIso());
    return st->Step() ? st->GetInt(0) : 0;
}

} // namespace planner
