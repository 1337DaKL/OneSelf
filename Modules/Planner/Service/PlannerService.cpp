#include "pch.h"
#include "Modules/Planner/Service/PlannerService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace planner {

namespace {

std::wstring FormatPercent(std::optional<int> v)
{
    return v ? std::to_wstring(*v) + L"%" : L"";
}

std::wstring FormatWeight(double w)
{
    wchar_t buf[32];
    swprintf_s(buf, L"%g", w);
    return buf;
}

one::LookupColumn Col(const char* column, const wchar_t* label, one::LookupColumnType type, bool required = false,
                      const wchar_t* def = L"")
{
    one::LookupColumn c;
    c.column = column;
    c.label = label;
    c.type = type;
    c.required = required;
    c.defaultValue = def;
    return c;
}

} // namespace

PlannerService::PlannerService(one::ICoreServices& core) : core_(core), repo_(core.Db())
{
}

// ===========================================================================
// Đọc
// ===========================================================================

Catalog PlannerService::LoadCatalog() { return repo_.LoadCatalog(); }
std::vector<Plan> PlannerService::ListPlans() { return repo_.ListPlans(); }
std::optional<Plan> PlannerService::GetPlan(int64_t id) { return repo_.GetPlan(id); }
std::optional<Plan> PlannerService::FindPlanByUid(const std::wstring& uid) { return repo_.FindPlanByUid(uid); }
std::optional<PlanItem> PlannerService::GetItem(int64_t id) { return repo_.GetItem(id); }
std::optional<PlanItem> PlannerService::FindItemByUid(const std::wstring& uid) { return repo_.FindItemByUid(uid); }
std::optional<PlanItem> PlannerService::FindLatestByOrigin(const std::wstring& uid) { return repo_.FindLatestByOrigin(uid); }
int PlannerService::CountOverdueActive() { return repo_.CountOverdueActive(Date::Today()); }

PlanData PlannerService::LoadPlan(int64_t planId)
{
    PlanData d;
    auto plan = repo_.GetPlan(planId);
    if (!plan)
        throw one::Error(L"Kế hoạch không còn tồn tại");
    d.plan = *plan;
    d.catalog = repo_.LoadCatalog();
    d.items = repo_.ListItems(planId);
    ComputeStats(d);
    return d;
}

void PlannerService::ComputeStats(PlanData& d)
{
    const Date today = Date::Today();
    std::map<std::optional<int64_t>, std::vector<const PlanItem*>> children;
    for (const auto& it : d.items)
        children[it.parentId].push_back(&it);

    std::function<void(const PlanItem&)> calc = [&](const PlanItem& it) {
        const StatusCategory cat = d.catalog.CategoryOf(it.statusId);
        const ItemKind* kind = d.catalog.KindById(it.kindId);
        double sumW = 0, sum = 0;
        auto f = children.find(it.id);
        if (f != children.end()) {
            for (const PlanItem* c : f->second) {
                calc(*c);
                const ItemStats& cs = d.stats[c->id];
                if (cs.counted) {
                    sumW += c->weight;
                    sum += c->weight * cs.progress;
                }
            }
        }
        ItemStats s;
        s.hasProgress = sumW > 0;
        if (cat == StatusCategory::Done)
            s.progress = 100;
        else if (sumW > 0)
            s.progress = sum / sumW;
        else
            s.progress = it.progressManual.value_or(0);
        s.counted = cat != StatusCategory::Cancelled && (!kind || kind->countsProgress) && it.weight > 0;
        s.overdue = it.due.date && *it.due.date < today && cat != StatusCategory::Done &&
                    cat != StatusCategory::Cancelled;
        d.stats[it.id] = s;
    };

    double sumW = 0, sum = 0;
    auto roots = children.find(std::nullopt);
    if (roots != children.end()) {
        for (const PlanItem* r : roots->second) {
            calc(*r);
            const ItemStats& s = d.stats[r->id];
            if (s.counted) {
                sumW += r->weight;
                sum += r->weight * s.progress;
            }
        }
    }
    d.progress = sumW > 0 ? sum / sumW : 0;
    d.overdueCount = 0;
    for (const auto& kv : d.stats)
        if (kv.second.overdue)
            ++d.overdueCount;
}

MonthStats PlannerService::StatsForMonth(const PlanData& d, int year, int month)
{
    MonthStats m;
    for (const auto& it : d.items) {
        if (!it.due.date || it.due.date->y != year || it.due.date->m != month)
            continue;
        const StatusCategory cat = d.catalog.CategoryOf(it.statusId);
        if (cat == StatusCategory::Cancelled)
            continue;
        ++m.total;
        if (cat == StatusCategory::Done)
            ++m.done;
    }
    return m;
}

int PlannerService::CountDescendants(const PlanData& d, int64_t id)
{
    int n = 0;
    for (const auto& it : d.items) {
        if (it.parentId == id)
            n += 1 + CountDescendants(d, it.id);
    }
    return n;
}

// ===========================================================================
// Kế hoạch
// ===========================================================================

void PlannerService::CheckWritable(int64_t planId)
{
    auto p = repo_.GetPlan(planId);
    if (!p)
        throw one::Error(L"Kế hoạch không còn tồn tại");
    if (p->archived)
        throw one::Error(L"Kế hoạch '" + p->title + L"' đã được lưu trữ nên chỉ xem được, không sửa được.");
}

void PlannerService::PublishPlan(const char* topic, const Plan& plan)
{
    core_.Events().Publish({ topic, L"", one::Json{ { "uid", one::ToUtf8(plan.uid) }, { "planId", plan.id } } });
}

int64_t PlannerService::CreatePlan(Plan plan)
{
    if (plan.title.empty())
        throw one::Error(L"Kế hoạch cần có tiêu đề");
    plan.start = NormalizeStart(plan.start);
    plan.end = NormalizeDue(plan.end);
    if (plan.start.date && plan.end.date && *plan.end.date < *plan.start.date)
        throw one::Error(L"Ngày kết thúc phải sau ngày bắt đầu");
    if (plan.uid.empty())
        plan.uid = one::NewUid();
    plan.archived = false;

    one::Transaction tx(core_.Db());
    plan.id = repo_.InsertPlan(plan);
    core_.History().Record(L"plan", plan.uid, one::ChangeAction::Create, L"Tiêu đề", L"", plan.title);
    PublishPlan("planner.plan.created", plan);
    tx.Commit();
    return plan.id;
}

void PlannerService::UpdatePlan(const Plan& input)
{
    Plan plan = input;
    if (plan.title.empty())
        throw one::Error(L"Kế hoạch cần có tiêu đề");
    plan.start = NormalizeStart(plan.start);
    plan.end = NormalizeDue(plan.end);
    if (plan.start.date && plan.end.date && *plan.end.date < *plan.start.date)
        throw one::Error(L"Ngày kết thúc phải sau ngày bắt đầu");
    CheckWritable(plan.id);
    const Plan old = *repo_.GetPlan(plan.id);

    one::Transaction tx(core_.Db());
    repo_.UpdatePlan(plan);
    auto& h = core_.History();
    if (old.title != plan.title)
        h.Record(L"plan", plan.uid, one::ChangeAction::Update, L"Tiêu đề", old.title, plan.title);
    if (old.description != plan.description)
        h.Record(L"plan", plan.uid, one::ChangeAction::Update, L"Mô tả", old.description, plan.description);
    if (old.start != plan.start)
        h.Record(L"plan", plan.uid, one::ChangeAction::Update, L"Bắt đầu", FormatDate(old.start), FormatDate(plan.start));
    if (old.end != plan.end)
        h.Record(L"plan", plan.uid, one::ChangeAction::Update, L"Kết thúc", FormatDate(old.end), FormatDate(plan.end));
    PublishPlan("planner.plan.updated", plan);
    tx.Commit();
}

void PlannerService::DeletePlan(int64_t planId)
{
    auto plan = repo_.GetPlan(planId);
    if (!plan)
        return;
    const auto items = repo_.ListItems(planId);

    one::Transaction tx(core_.Db());
    for (const auto& it : items)
        core_.Reminders().RemoveByPrefix(L"item:" + it.uid + L":");
    repo_.DeletePlan(planId);
    core_.History().Record(L"plan", plan->uid, one::ChangeAction::Delete, L"Tiêu đề", plan->title,
                           std::to_wstring(items.size()) + L" mục bị xóa theo");
    PublishPlan("planner.plan.deleted", *plan);
    tx.Commit();
}

int64_t PlannerService::ArchiveAndCreateVersion(int64_t planId, const std::wstring& newTitle, const std::wstring& note)
{
    auto old = repo_.GetPlan(planId);
    if (!old)
        throw one::Error(L"Kế hoạch không còn tồn tại");
    if (old->archived)
        throw one::Error(L"Kế hoạch này đã được lưu trữ rồi");
    const Catalog cat = repo_.LoadCatalog();
    const auto items = repo_.ListItems(planId);   // thứ tự cây: cha luôn đứng trước con

    one::Transaction tx(core_.Db());
    one::ChangeBatch batch(core_.History(), L"Lưu trữ '" + old->title + L"' và tạo phiên bản " +
                                                std::to_wstring(old->version + 1));
    Plan np = *old;
    np.id = 0;
    np.uid = one::NewUid();
    np.title = newTitle.empty() ? old->title : newTitle;
    np.version = old->version + 1;
    np.previousPlanId = old->id;
    np.archived = false;
    np.archivedAt.clear();
    np.archiveNote.clear();
    np.id = repo_.InsertPlan(np);

    std::map<int64_t, int64_t> idMap;
    for (const auto& it : items) {
        PlanItem c = it;
        c.id = 0;
        c.uid = one::NewUid();
        c.planId = np.id;
        c.originUid = it.uid;
        c.createdAt.clear();
        if (it.parentId) {
            auto f = idMap.find(*it.parentId);
            c.parentId = f != idMap.end() ? std::optional<int64_t>(f->second) : std::nullopt;
        }
        c.id = repo_.InsertItem(c);
        idMap[it.id] = c.id;
        core_.Reminders().RemoveByPrefix(L"item:" + it.uid + L":");
        SyncReminders(c, cat.CategoryOf(c.statusId), true);
    }
    repo_.SetPlanArchived(old->id, note);

    core_.History().Record(L"plan", old->uid, one::ChangeAction::Archive, L"Ghi chú", L"", note);
    core_.History().Record(L"plan", np.uid, one::ChangeAction::Create, L"Phiên bản", std::to_wstring(old->version),
                           std::to_wstring(np.version));
    core_.Events().Publish({ "planner.plan.archived", L"",
                             one::Json{ { "uid", one::ToUtf8(old->uid) }, { "planId", old->id },
                                        { "newUid", one::ToUtf8(np.uid) }, { "newPlanId", np.id } } });
    tx.Commit();
    return np.id;
}

// ===========================================================================
// Mục
// ===========================================================================

void PlannerService::Publish(const char* topic, const PlanItem& item)
{
    core_.Events().Publish({ topic, L"",
                             one::Json{ { "uid", one::ToUtf8(item.uid) }, { "id", item.id }, { "planId", item.planId },
                                        { "title", one::ToUtf8(item.title) } } });
}

void PlannerService::ValidateItem(const PlanItem& item, const Catalog& cat)
{
    if (item.title.empty())
        throw one::Error(L"Mục cần có tiêu đề");
    if (!cat.KindById(item.kindId))
        throw one::Error(L"Loại mục không hợp lệ");
    if (!cat.StatusById(item.statusId))
        throw one::Error(L"Trạng thái không hợp lệ");
    if (item.priorityId && !cat.PriorityById(*item.priorityId))
        throw one::Error(L"Độ ưu tiên không hợp lệ");
    if (item.start.date && item.due.date && *item.due.date < *item.start.date)
        throw one::Error(L"Hạn phải sau (hoặc bằng) ngày bắt đầu");
    if (item.progressManual && (*item.progressManual < 0 || *item.progressManual > 100))
        throw one::Error(L"Tiến độ phải từ 0 đến 100%");
    if (item.weight < 0)
        throw one::Error(L"Trọng số không được âm");
    for (int64_t t : item.tagIds)
        if (!cat.TagById(t))
            throw one::Error(L"Nhãn không hợp lệ");
}

std::wstring PlannerService::ParentTitle(std::optional<int64_t> parentId)
{
    if (!parentId)
        return L"(gốc)";
    auto p = repo_.GetItem(*parentId);
    return p ? p->title : L"?";
}

int64_t PlannerService::CreateItem(PlanItem item)
{
    CheckWritable(item.planId);
    const Catalog cat = repo_.LoadCatalog();
    if (item.statusId == 0 && cat.DefaultStatus())
        item.statusId = cat.DefaultStatus()->id;
    const ItemKind* kind = cat.KindById(item.kindId);
    if (kind && kind->isPoint)
        item.start = {};
    item.start = NormalizeStart(item.start);
    item.due = NormalizeDue(item.due);
    ValidateItem(item, cat);
    if (item.parentId) {
        auto parent = repo_.GetItem(*item.parentId);
        if (!parent || parent->planId != item.planId)
            throw one::Error(L"Mục cha không hợp lệ");
        const ItemKind* pk = cat.KindById(parent->kindId);
        if (pk && !pk->allowChildren)
            throw one::Error(L"Loại mục '" + pk->name + L"' không chứa được mục con");
    }
    if (item.uid.empty())
        item.uid = one::NewUid();
    const StatusCategory category = cat.CategoryOf(item.statusId);
    item.completedAt = category == StatusCategory::Done ? one::NowIso() : L"";

    one::Transaction tx(core_.Db());
    item.sortOrder = repo_.NextSortOrder(item.planId, item.parentId);
    item.id = repo_.InsertItem(item);
    core_.History().Record(L"item", item.uid, one::ChangeAction::Create, L"Tiêu đề", L"", item.title);
    SyncReminders(item, category, true);
    Publish("planner.item.created", item);
    tx.Commit();
    return item.id;
}

void PlannerService::UpdateItem(const PlanItem& input)
{
    auto oldOpt = repo_.GetItem(input.id);
    if (!oldOpt)
        throw one::Error(L"Mục không còn tồn tại");
    const PlanItem old = *oldOpt;
    CheckWritable(old.planId);
    const Catalog cat = repo_.LoadCatalog();

    PlanItem item = input;
    item.planId = old.planId;
    item.parentId = old.parentId;
    item.sortOrder = old.sortOrder;
    item.uid = old.uid;
    item.originUid = old.originUid;
    const ItemKind* kind = cat.KindById(item.kindId);
    if (kind && kind->isPoint)
        item.start = {};
    item.start = NormalizeStart(item.start);
    item.due = NormalizeDue(item.due);
    ValidateItem(item, cat);
    if (kind && !kind->allowChildren && !repo_.SiblingIds(item.planId, item.id).empty())
        throw one::Error(L"Mục đang có mục con nên không đổi sang loại '" + kind->name + L"' được");

    const StatusCategory oldCat = cat.CategoryOf(old.statusId);
    const StatusCategory newCat = cat.CategoryOf(item.statusId);
    if (newCat == StatusCategory::Done)
        item.completedAt = oldCat == StatusCategory::Done && !old.completedAt.empty() ? old.completedAt : one::NowIso();
    else
        item.completedAt.clear();

    auto name = [](auto* p) { return p ? p->name : std::wstring(); };
    auto tagNames = [&](const std::vector<int64_t>& ids) {
        std::wstring s;
        for (int64_t id : ids) {
            if (!s.empty()) s += L", ";
            s += name(cat.TagById(id));
        }
        return s;
    };
    auto linkText = [](const std::vector<ItemLink>& links) {
        std::wstring s;
        for (const auto& l : links) {
            if (!s.empty()) s += L", ";
            s += l.ref;
        }
        return s;
    };

    one::Transaction tx(core_.Db());
    repo_.UpdateItem(item);
    auto& h = core_.History();
    auto rec = [&](const wchar_t* field, const std::wstring& a, const std::wstring& b) {
        if (a != b)
            h.Record(L"item", item.uid, one::ChangeAction::Update, field, a, b);
    };
    rec(L"Tiêu đề", old.title, item.title);
    rec(L"Loại", name(cat.KindById(old.kindId)), name(cat.KindById(item.kindId)));
    rec(L"Trạng thái", name(cat.StatusById(old.statusId)), name(cat.StatusById(item.statusId)));
    rec(L"Ưu tiên", old.priorityId ? name(cat.PriorityById(*old.priorityId)) : L"",
        item.priorityId ? name(cat.PriorityById(*item.priorityId)) : L"");
    rec(L"Bắt đầu", FormatDate(old.start), FormatDate(item.start));
    rec(L"Hạn", FormatDate(old.due), FormatDate(item.due));
    rec(L"Tiến độ", FormatPercent(old.progressManual), FormatPercent(item.progressManual));
    rec(L"Trọng số", FormatWeight(old.weight), FormatWeight(item.weight));
    rec(L"Tiêu chí", old.criteria, item.criteria);
    rec(L"Mô tả", old.description, item.description);
    rec(L"Nhãn", tagNames(old.tagIds), tagNames(item.tagIds));
    rec(L"Liên kết", linkText(old.links), linkText(item.links));

    SyncReminders(item, newCat, true);
    Publish("planner.item.updated", item);
    if (newCat == StatusCategory::Done && oldCat != StatusCategory::Done)
        Publish("planner.item.completed", item);
    tx.Commit();
}

void PlannerService::SetStatus(int64_t itemId, int64_t statusId)
{
    auto item = repo_.GetItem(itemId);
    if (!item)
        throw one::Error(L"Mục không còn tồn tại");
    if (item->statusId == statusId)
        return;
    item->statusId = statusId;
    UpdateItem(*item);
}

void PlannerService::DeleteItem(int64_t itemId)
{
    auto item = repo_.GetItem(itemId);
    if (!item)
        return;
    CheckWritable(item->planId);
    PlanData d;
    d.items = repo_.ListItems(item->planId);

    one::Transaction tx(core_.Db());
    one::ChangeBatch batch(core_.History(), L"Xóa '" + item->title + L"'");
    std::function<void(int64_t)> removeReminders = [&](int64_t id) {
        for (const auto& it : d.items) {
            if (it.id == id)
                core_.Reminders().RemoveByPrefix(L"item:" + it.uid + L":");
            if (it.parentId == id) {
                core_.History().Record(L"item", it.uid, one::ChangeAction::Delete, L"Tiêu đề", it.title, L"");
                removeReminders(it.id);
            }
        }
    };
    removeReminders(itemId);
    repo_.DeleteItem(itemId);   // ON DELETE CASCADE xóa luôn mục con, nhãn, liên kết
    core_.History().Record(L"item", item->uid, one::ChangeAction::Delete, L"Tiêu đề", item->title, L"");
    Publish("planner.item.deleted", *item);
    tx.Commit();
}

void PlannerService::MoveItem(int64_t itemId, std::optional<int64_t> newParentId, std::optional<int64_t> beforeId)
{
    auto item = repo_.GetItem(itemId);
    if (!item)
        throw one::Error(L"Mục không còn tồn tại");
    CheckWritable(item->planId);
    if (newParentId) {
        if (*newParentId == itemId)
            throw one::Error(L"Không thể chuyển một mục vào chính nó");
        auto parent = repo_.GetItem(*newParentId);
        if (!parent || parent->planId != item->planId)
            throw one::Error(L"Mục cha không hợp lệ");
        const Catalog cat = repo_.LoadCatalog();
        const ItemKind* pk = cat.KindById(parent->kindId);
        if (pk && !pk->allowChildren)
            throw one::Error(L"Loại mục '" + pk->name + L"' không chứa được mục con");
        // Không cho chuyển vào con cháu của chính nó.
        std::optional<int64_t> cur = parent->parentId;
        while (cur) {
            if (*cur == itemId)
                throw one::Error(L"Không thể chuyển một mục vào mục con của chính nó");
            auto p = repo_.GetItem(*cur);
            cur = p ? p->parentId : std::nullopt;
        }
    }

    std::vector<int64_t> siblings = repo_.SiblingIds(item->planId, newParentId);
    siblings.erase(std::remove(siblings.begin(), siblings.end(), itemId), siblings.end());
    auto pos = siblings.end();
    if (beforeId)
        pos = std::find(siblings.begin(), siblings.end(), *beforeId);
    siblings.insert(pos, itemId);

    const bool parentChanged = item->parentId != newParentId;
    one::Transaction tx(core_.Db());
    for (size_t i = 0; i < siblings.size(); ++i)
        repo_.SetParentAndOrder(siblings[i], newParentId, static_cast<int64_t>(i + 1) * 1024);
    if (parentChanged) {
        core_.History().Record(L"item", item->uid, one::ChangeAction::Move, L"Thuộc", ParentTitle(item->parentId),
                               ParentTitle(newParentId));
    }
    Publish("planner.item.moved", *item);
    tx.Commit();
}

void PlannerService::MoveSibling(int64_t itemId, int delta)
{
    auto item = repo_.GetItem(itemId);
    if (!item)
        return;
    CheckWritable(item->planId);
    std::vector<int64_t> siblings = repo_.SiblingIds(item->planId, item->parentId);
    auto it = std::find(siblings.begin(), siblings.end(), itemId);
    if (it == siblings.end())
        return;
    const ptrdiff_t idx = it - siblings.begin();
    const ptrdiff_t target = idx + delta;
    if (target < 0 || target >= static_cast<ptrdiff_t>(siblings.size()))
        return;
    std::swap(siblings[static_cast<size_t>(idx)], siblings[static_cast<size_t>(target)]);

    one::Transaction tx(core_.Db());
    for (size_t i = 0; i < siblings.size(); ++i)
        repo_.SetParentAndOrder(siblings[i], item->parentId, static_cast<int64_t>(i + 1) * 1024);
    Publish("planner.item.moved", *item);
    tx.Commit();
}

std::vector<ShiftRow> PlannerService::PreviewShift(int64_t itemId, int months, bool shiftStart)
{
    auto root = repo_.GetItem(itemId);
    if (!root)
        throw one::Error(L"Mục không còn tồn tại");
    const auto items = repo_.ListItems(root->planId);
    std::vector<ShiftRow> rows;
    std::function<void(const PlanItem&)> visit = [&](const PlanItem& it) {
        ShiftRow r;
        r.id = it.id;
        r.title = it.title;
        r.oldStart = it.start;
        r.oldDue = it.due;
        r.newStart = shiftStart ? ShiftMonths(it.start, months, false) : it.start;
        r.newDue = ShiftMonths(it.due, months, true);
        if (r.newStart != r.oldStart || r.newDue != r.oldDue)
            rows.push_back(r);
        for (const auto& c : items)
            if (c.parentId == it.id)
                visit(c);
    };
    for (const auto& it : items)
        if (it.id == itemId)
            visit(it);
    return rows;
}

void PlannerService::ApplyShift(int64_t itemId, int months, bool shiftStart)
{
    auto root = repo_.GetItem(itemId);
    if (!root)
        throw one::Error(L"Mục không còn tồn tại");
    CheckWritable(root->planId);
    const auto rows = PreviewShift(itemId, months, shiftStart);
    if (rows.empty())
        return;
    const Catalog cat = repo_.LoadCatalog();

    one::Transaction tx(core_.Db());
    one::ChangeBatch batch(core_.History(), L"Dời '" + root->title + L"' " + (months >= 0 ? L"thêm " : L"lùi ") +
                                                std::to_wstring(std::abs(months)) + L" tháng");
    for (const auto& r : rows) {
        // Hạn mới có thể trước ngày bắt đầu khi chỉ dời hạn lùi -> kiểm tra.
        if (r.newStart.date && r.newDue.date && *r.newDue.date < *r.newStart.date)
            throw one::Error(L"Sau khi dời, hạn của '" + r.title + L"' sẽ trước ngày bắt đầu. Hãy chọn dời cả ngày bắt đầu.");
        repo_.SetDates(r.id, r.newStart, r.newDue);
        auto item = repo_.GetItem(r.id);
        if (r.oldStart != r.newStart)
            core_.History().Record(L"item", item->uid, one::ChangeAction::Update, L"Bắt đầu", FormatDate(r.oldStart),
                                   FormatDate(r.newStart));
        if (r.oldDue != r.newDue)
            core_.History().Record(L"item", item->uid, one::ChangeAction::Update, L"Hạn", FormatDate(r.oldDue),
                                   FormatDate(r.newDue));
        SyncReminders(*item, cat.CategoryOf(item->statusId), true);
    }
    core_.Events().Publish({ "planner.items.shifted", L"",
                             one::Json{ { "uid", one::ToUtf8(root->uid) }, { "planId", root->planId },
                                        { "months", months }, { "count", rows.size() } } });
    tx.Commit();
}

// ===========================================================================
// Nhắc nhở
// ===========================================================================

std::vector<int> PlannerService::LeadDays()
{
    std::vector<int> out;
    const std::wstring raw = core_.Settings().GetString("reminder.leadDays", L"7,1");
    size_t pos = 0;
    while (pos <= raw.size()) {
        size_t comma = raw.find(L',', pos);
        if (comma == std::wstring::npos)
            comma = raw.size();
        const std::wstring part = raw.substr(pos, comma - pos);
        wchar_t* end = nullptr;
        const long v = std::wcstol(part.c_str(), &end, 10);
        if (!part.empty() && end && (*end == L'\0' || *end == L' ') && v >= 0 && v <= 365)
            out.push_back(static_cast<int>(v));
        pos = comma + 1;
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void PlannerService::SyncReminders(const PlanItem& item, StatusCategory category, bool planActive)
{
    auto& rem = core_.Reminders();
    rem.RemoveByPrefix(L"item:" + item.uid + L":");
    if (!planActive || !item.due.date || category == StatusCategory::Done || category == StatusCategory::Cancelled)
        return;
    auto plan = repo_.GetPlan(item.planId);
    for (int lead : LeadDays()) {
        one::ReminderSpec s;
        s.refKey = L"item:" + item.uid + L":due:" + std::to_wstring(lead);
        s.title = lead == 0 ? L"Đến hạn hôm nay: " + item.title : L"Còn " + std::to_wstring(lead) + L" ngày: " + item.title;
        s.message = L"Hạn " + FormatDate(item.due) + (plan ? L" — " + plan->title : L"");
        s.kind = one::ReminderKind::BeforeDue;
        s.date = *item.due.date;
        s.leadDays = lead;
        s.minuteOfDay = 9 * 60;
        one::OpenTarget target;
        target.moduleId = kModuleId;
        target.request.navKey = plan ? L"plan:" + plan->uid : L"";
        target.request.args = one::Json{ { "select", one::ToUtf8(item.uid) } };
        s.onClick = target;
        rem.Upsert(s);
    }
}

void PlannerService::SyncAllReminders()
{
    const Catalog cat = repo_.LoadCatalog();
    one::Transaction tx(core_.Db());
    for (const auto& p : repo_.ListPlans())
        for (const auto& it : repo_.ListItems(p.id))
            SyncReminders(it, cat.CategoryOf(it.statusId), !p.archived);
    tx.Commit();
}

// ===========================================================================
// Danh mục & lịch sử
// ===========================================================================

one::LookupDescriptor PlannerService::StatusLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"status";
    d.title = L"Trạng thái";
    d.table = "plan_statuses";
    auto category = Col("category", L"Ý nghĩa", T::Choice, true, L"todo");
    category.choices = { { "todo", L"Chưa làm" }, { "doing", L"Đang làm" }, { "done", L"Xong (tính 100%)" },
                         { "deferred", L"Hoãn" }, { "cancelled", L"Hủy (không tính %)" } };
    d.columns = { Col("name", L"Tên", T::Text, true), Col("color", L"Màu", T::Color, false, L"#9AA0A6"), category,
                  Col("is_default", L"Mặc định cho mục mới", T::Bool) };
    d.inUseSql = "SELECT COUNT(*) FROM plan_items WHERE status_id = ?1";
    d.changedTopic = "planner.catalog.changed";
    return d;
}

one::LookupDescriptor PlannerService::PriorityLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"priority";
    d.title = L"Độ ưu tiên";
    d.table = "plan_priorities";
    auto level = Col("level", L"Mức (số lớn = quan trọng hơn)", T::Integer, true, L"1");
    level.maxValue = 100;
    d.columns = { Col("name", L"Tên", T::Text, true), level, Col("color", L"Màu", T::Color, false, L"#1A73E8") };
    d.inUseSql = "SELECT COUNT(*) FROM plan_items WHERE priority_id = ?1";
    d.changedTopic = "planner.catalog.changed";
    return d;
}

one::LookupDescriptor PlannerService::TagLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"tag";
    d.title = L"Nhãn / mảng";
    d.table = "plan_tags";
    d.columns = { Col("name", L"Tên", T::Text, true), Col("color", L"Màu", T::Color, false, L"#1A73E8") };
    d.inUseSql = "SELECT COUNT(*) FROM plan_item_tags WHERE tag_id = ?1";
    d.changedTopic = "planner.catalog.changed";
    return d;
}

one::LookupDescriptor PlannerService::KindLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"kind";
    d.title = L"Loại mục";
    d.table = "plan_item_kinds";
    d.columns = { Col("name", L"Tên", T::Text, true), Col("allow_children", L"Chứa được mục con", T::Bool, false, L"1"),
                  Col("is_point", L"Là mốc (chỉ có hạn)", T::Bool),
                  Col("counts_progress", L"Tính vào % hoàn thành", T::Bool, false, L"1") };
    d.inUseSql = "SELECT COUNT(*) FROM plan_items WHERE kind_id = ?1";
    d.changedTopic = "planner.catalog.changed";
    return d;
}

std::function<std::wstring(const one::ChangeEntry&)> PlannerService::HistoryDescriber()
{
    return [this](const one::ChangeEntry& e) -> std::wstring {
        try {
            if (e.entityType == L"item") {
                if (auto it = repo_.FindItemByUid(e.entityUid))
                    return L"Mục: " + it->title;
                // Đã xóa: lấy tiêu đề từ chính bản ghi lịch sử nếu có.
                return L"Mục (đã xóa)" + (e.field == L"Tiêu đề" && !e.oldValue.empty() ? L": " + e.oldValue : L"");
            }
            if (e.entityType == L"plan") {
                if (auto p = repo_.FindPlanByUid(e.entityUid))
                    return L"Kế hoạch: " + p->title + L" (v" + std::to_wstring(p->version) + L")";
                return L"Kế hoạch (đã xóa)";
            }
            if (e.entityType == L"status") return L"Danh mục trạng thái";
            if (e.entityType == L"priority") return L"Danh mục ưu tiên";
            if (e.entityType == L"tag") return L"Danh mục nhãn";
            if (e.entityType == L"kind") return L"Danh mục loại mục";
        } catch (...) {
        }
        return L"";
    };
}

} // namespace planner
