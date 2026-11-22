#include "pch.h"
#include "Modules/Planner/Json/PlannerJson.h"
#include "Modules/Planner/Service/PlannerService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <set>

namespace planner {

using one::Json;
using one::FromUtf8;
using one::ToUtf8;

namespace {

// Giá trị cột để upsert một dòng danh mục.
struct ColVal {
    const char*                                         column;
    std::variant<std::monostate, int64_t, std::wstring> value;
};

class Importer {
public:
    Importer(PlannerService& svc, const one::ImportOptions& opt, one::ImportReport& rep)
        : svc_(svc), db_(svc.Core().Db()), repo_(svc.Repo()), opt_(opt), rep_(rep)
    {
    }

    void Run(const Json& data)
    {
        if (!data.is_object()) {
            Fail("data", L"phải là object");
            return;
        }
        CheckKeys(data, "data", { "catalogs", "plans" });
        if (opt_.mode == one::ImportMode::Replace)
            ClearForReplace(data);

        if (auto c = data.find("catalogs"); c != data.end())
            ImportCatalogs(*c, "data.catalogs");
        if (rep_.HasErrors())
            return;   // danh mục lỗi thì các tham chiếu bên dưới sẽ lỗi dây chuyền
        cat_ = repo_.LoadCatalog();

        if (auto p = data.find("plans"); p != data.end()) {
            if (!p->is_array()) {
                Fail("data.plans", L"phải là mảng");
            } else {
                for (size_t i = 0; i < p->size(); ++i)
                    ImportPlan((*p)[i], "data.plans[" + std::to_string(i) + "]");
            }
        }
        for (const auto& link : previousLinks_) {
            auto prev = repo_.FindPlanByUid(link.previousUid);
            if (prev)
                repo_.SetPreviousPlan(link.planId, prev->id);
            else
                Warn(link.path + ".previousPlan", L"không tìm thấy kế hoạch \"" + link.previousUid + L"\" — bỏ qua liên kết");
        }
        if (!rep_.HasErrors())
            svc_.SyncAllReminders();
    }

private:
    // ---------------------------------------------------------------- tiện ích
    void Fail(const std::string& path, const std::wstring& msg) { rep_.Fail(FromUtf8(path) + L": " + msg); }
    void Warn(const std::string& path, const std::wstring& msg) { rep_.Warn(FromUtf8(path) + L": " + msg); }

    void CheckKeys(const Json& obj, const std::string& path, std::initializer_list<const char*> allowed)
    {
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            bool known = false;
            for (const char* a : allowed)
                if (it.key() == a)
                    known = true;
            if (!known)
                Warn(path, L"bỏ qua trường lạ \"" + FromUtf8(it.key()) + L"\"");
        }
    }

    std::optional<std::wstring> Str(const Json& obj, const char* key, const std::string& path, bool required)
    {
        auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            if (required)
                Fail(path, L"thiếu trường \"" + FromUtf8(key) + L"\"");
            return std::nullopt;
        }
        if (!it->is_string()) {
            Fail(path + "." + key, L"phải là chuỗi");
            return std::nullopt;
        }
        std::wstring v = FromUtf8(it->get_ref<const std::string&>());
        if (required && v.empty()) {
            Fail(path + "." + key, L"không được rỗng");
            return std::nullopt;
        }
        return v;
    }

    std::optional<bool> Bool(const Json& obj, const char* key, const std::string& path)
    {
        auto it = obj.find(key);
        if (it == obj.end() || it->is_null())
            return std::nullopt;
        if (!it->is_boolean()) {
            Fail(path + "." + key, L"phải là true hoặc false");
            return std::nullopt;
        }
        return it->get<bool>();
    }

    // Trả false nếu có trường nhưng sai kiểu/ngoài khoảng.
    bool Number(const Json& obj, const char* key, const std::string& path, double lo, double hi,
                std::optional<double>& out)
    {
        auto it = obj.find(key);
        if (it == obj.end() || it->is_null())
            return true;
        if (!it->is_number() || it->get<double>() < lo || it->get<double>() > hi) {
            wchar_t buf[96];
            swprintf_s(buf, L"phải là số trong khoảng %g đến %g", lo, hi);
            Fail(path + "." + key, buf);
            return false;
        }
        out = it->get<double>();
        return true;
    }

    bool Color(const Json& obj, const std::string& path, int64_t& out)
    {
        auto s = Str(obj, "color", path, false);
        if (!s)
            return !obj.contains("color") || obj["color"].is_null();
        auto v = one::ParseHexColor(*s);
        if (!v) {
            Fail(path + ".color", L"màu phải dạng \"#RRGGBB\", nhận được \"" + *s + L"\"");
            return false;
        }
        out = *v;
        return true;
    }

    bool DateField(const Json& obj, const char* key, const std::string& path, bool isDue, DateValue& out)
    {
        auto s = Str(obj, key, path, false);
        if (!s)
            return !obj.contains(key) || obj[key].is_null();
        auto v = ParseJsonDate(ToUtf8(*s), isDue);
        if (!v) {
            Fail(path + "." + key, L"ngày không hợp lệ \"" + *s + L"\" (dùng YYYY-MM-DD, YYYY-MM, YYYY-Qn hoặc YYYY)");
            return false;
        }
        out = *v;
        return true;
    }

    // ---------------------------------------------------------------- Thay thế
    void ClearForReplace(const Json& data)
    {
        const int plans = static_cast<int>(one::QueryInt(db_, "SELECT COUNT(*) FROM plan_plans"));
        const int items = static_cast<int>(one::QueryInt(db_, "SELECT COUNT(*) FROM plan_items"));
        db_.Exec("DELETE FROM plan_plans");   // CASCADE: mục, nhãn của mục, liên kết
        svc_.Core().Reminders().RemoveByPrefix(L"item:");
        rep_.removed += plans + items;

        // Danh mục có trong file: xóa dòng không còn trong file (lúc này không còn mục nào tham chiếu).
        auto c = data.find("catalogs");
        if (c == data.end() || !c->is_object())
            return;
        const std::pair<const char*, const char*> lists[] = {
            { "statuses", "plan_statuses" }, { "priorities", "plan_priorities" },
            { "tags", "plan_tags" }, { "kinds", "plan_item_kinds" } };
        for (const auto& [key, table] : lists) {
            auto arr = c->find(key);
            if (arr == c->end() || !arr->is_array())
                continue;
            std::set<std::wstring> keep;
            for (const auto& x : *arr)
                if (x.is_object() && x.contains("id") && x["id"].is_string())
                    keep.insert(FromUtf8(x["id"].get<std::string>()));
            std::vector<int64_t> drop;
            auto st = db_.Prepare(std::string("SELECT id, uid FROM ") + table);
            while (st->Step())
                if (!keep.count(st->GetText(1)))
                    drop.push_back(st->GetInt64(0));
            auto del = db_.Prepare(std::string("DELETE FROM ") + table + " WHERE id = ?1");
            for (int64_t id : drop) {
                del->Reset();
                del->Bind(1, id);
                del->Step();
                ++rep_.removed;
            }
        }
    }

    // ---------------------------------------------------------------- Danh mục
    void UpsertCatalogRow(const char* table, const std::wstring& uid, int sortOrder, const std::vector<ColVal>& cols)
    {
        auto find = db_.Prepare(std::string("SELECT id FROM ") + table + " WHERE uid = ?1");
        find->Bind(1, uid);
        const bool exists = find->Step();

        std::string sql;
        if (exists) {
            sql = std::string("UPDATE ") + table + " SET sort_order = ?2";
            for (size_t i = 0; i < cols.size(); ++i)
                sql += std::string(", ") + cols[i].column + " = ?" + std::to_string(i + 3);
            sql += " WHERE uid = ?1";
        } else {
            std::string names = "uid, sort_order", params = "?1, ?2";
            for (size_t i = 0; i < cols.size(); ++i) {
                names += std::string(", ") + cols[i].column;
                params += ", ?" + std::to_string(i + 3);
            }
            sql = std::string("INSERT INTO ") + table + "(" + names + ") VALUES(" + params + ")";
        }
        auto st = db_.Prepare(sql);
        st->Bind(1, uid).Bind(2, sortOrder);
        for (size_t i = 0; i < cols.size(); ++i) {
            const int idx = static_cast<int>(i) + 3;
            if (auto p = std::get_if<int64_t>(&cols[i].value))
                st->Bind(idx, *p);
            else if (auto s = std::get_if<std::wstring>(&cols[i].value))
                st->Bind(idx, *s);
            else
                st->Bind(idx, nullptr);
        }
        st->Step();
        exists ? ++rep_.updated : ++rep_.added;
    }

    template <class F>
    void ImportCatalogList(const Json& c, const char* key, const std::string& basePath, const char* table, F build)
    {
        auto arr = c.find(key);
        if (arr == c.end())
            return;
        const std::string path = basePath + "." + key;
        if (!arr->is_array()) {
            Fail(path, L"phải là mảng");
            return;
        }
        std::set<std::wstring> seen;
        for (size_t i = 0; i < arr->size(); ++i) {
            const Json& o = (*arr)[i];
            const std::string p = path + "[" + std::to_string(i) + "]";
            if (!o.is_object()) {
                Fail(p, L"phải là object");
                continue;
            }
            auto id = Str(o, "id", p, true);
            auto name = Str(o, "name", p, true);
            if (!id || !name)
                continue;
            if (!seen.insert(*id).second) {
                Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                continue;
            }
            std::vector<ColVal> cols{ { "name", *name } };
            if (!build(o, p, cols))
                continue;
            UpsertCatalogRow(table, *id, static_cast<int>(i) + 1, cols);
        }
    }

    void ImportCatalogs(const Json& c, const std::string& path)
    {
        if (!c.is_object()) {
            Fail(path, L"phải là object");
            return;
        }
        CheckKeys(c, path, { "statuses", "priorities", "tags", "kinds" });

        std::optional<std::wstring> defaultStatus;
        ImportCatalogList(c, "statuses", path, "plan_statuses", [&](const Json& o, const std::string& p, auto& cols) {
            auto cat = Str(o, "category", p, true);
            if (!cat)
                return false;
            static const char* valid[] = { "todo", "doing", "done", "deferred", "cancelled" };
            const std::string code = ToUtf8(*cat);
            if (std::find(std::begin(valid), std::end(valid), code) == std::end(valid)) {
                Fail(p + ".category", L"phải là todo, doing, done, deferred hoặc cancelled");
                return false;
            }
            int64_t color = 0x9AA0A6;
            if (!Color(o, p, color))
                return false;
            const auto def = Bool(o, "default", p);
            if (def && *def)
                defaultStatus = FromUtf8(o["id"].get<std::string>());
            CheckKeys(o, p, { "id", "name", "category", "color", "default" });
            cols.push_back({ "category", *cat });
            cols.push_back({ "color", color });
            return true;
        });
        if (defaultStatus) {
            auto st = db_.Prepare("UPDATE plan_statuses SET is_default = (uid = ?1)");
            st->Bind(1, *defaultStatus);
            st->Step();
        }

        ImportCatalogList(c, "priorities", path, "plan_priorities", [&](const Json& o, const std::string& p, auto& cols) {
            std::optional<double> level;
            if (!Number(o, "level", p, 0, 100, level))
                return false;
            int64_t color = 0x1A73E8;
            if (!Color(o, p, color))
                return false;
            CheckKeys(o, p, { "id", "name", "level", "color" });
            cols.push_back({ "level", static_cast<int64_t>(level.value_or(0)) });
            cols.push_back({ "color", color });
            return true;
        });

        ImportCatalogList(c, "tags", path, "plan_tags", [&](const Json& o, const std::string& p, auto& cols) {
            int64_t color = 0x1A73E8;
            if (!Color(o, p, color))
                return false;
            CheckKeys(o, p, { "id", "name", "color" });
            cols.push_back({ "color", color });
            return true;
        });

        ImportCatalogList(c, "kinds", path, "plan_item_kinds", [&](const Json& o, const std::string& p, auto& cols) {
            CheckKeys(o, p, { "id", "name", "allowChildren", "isPoint", "countsProgress" });
            cols.push_back({ "allow_children", static_cast<int64_t>(Bool(o, "allowChildren", p).value_or(true)) });
            cols.push_back({ "is_point", static_cast<int64_t>(Bool(o, "isPoint", p).value_or(false)) });
            cols.push_back({ "counts_progress", static_cast<int64_t>(Bool(o, "countsProgress", p).value_or(true)) });
            return true;
        });

        svc_.Core().History().Record(L"catalog", L"planner", one::ChangeAction::Import, L"Danh mục", L"",
                                     L"nhập từ JSON");
    }

    template <class T>
    static const T* ByUid(const std::vector<T>& v, const std::wstring& uid)
    {
        for (const auto& x : v)
            if (x.uid == uid)
                return &x;
        return nullptr;
    }

    // ---------------------------------------------------------------- Kế hoạch
    void ImportPlan(const Json& o, const std::string& path)
    {
        if (!o.is_object()) {
            Fail(path, L"phải là object");
            return;
        }
        CheckKeys(o, path, { "id", "title", "description", "start", "end", "state", "version", "previousPlan",
                             "archivedAt", "archiveNote", "items" });
        auto uid = Str(o, "id", path, true);
        auto title = Str(o, "title", path, true);
        if (!uid || !title)
            return;
        if (!seenPlans_.insert(*uid).second) {
            Fail(path + ".id", L"trùng id kế hoạch \"" + *uid + L"\"");
            return;
        }
        Plan plan;
        plan.uid = *uid;
        plan.title = *title;
        plan.description = Str(o, "description", path, false).value_or(L"");
        bool ok = DateField(o, "start", path, false, plan.start) && DateField(o, "end", path, true, plan.end);
        if (plan.start.date && plan.end.date && *plan.end.date < *plan.start.date) {
            Fail(path, L"\"end\" phải sau \"start\"");
            ok = false;
        }
        const std::wstring state = Str(o, "state", path, false).value_or(L"active");
        if (state != L"active" && state != L"archived") {
            Fail(path + ".state", L"phải là \"active\" hoặc \"archived\"");
            ok = false;
        }
        plan.archived = state == L"archived";
        std::optional<double> version;
        ok = Number(o, "version", path, 1, 100000, version) && ok;
        plan.version = static_cast<int>(version.value_or(1));
        plan.archivedAt = Str(o, "archivedAt", path, false).value_or(plan.archived ? one::NowIso() : L"");
        plan.archiveNote = Str(o, "archiveNote", path, false).value_or(L"");
        if (!ok)
            return;

        auto existing = repo_.FindPlanByUid(plan.uid);
        if (existing) {
            plan.id = existing->id;
            repo_.UpdatePlanAll(plan);
            ++rep_.updated;
        } else {
            plan.id = repo_.InsertPlan(plan);
            ++rep_.added;
        }
        if (auto prev = Str(o, "previousPlan", path, false))
            previousLinks_.push_back({ plan.id, *prev, path });

        int count = 0;
        if (auto items = o.find("items"); items != o.end())
            count = ImportItems(*items, plan.id, std::nullopt, nullptr, path + ".items");
        svc_.Core().History().Record(L"plan", plan.uid, one::ChangeAction::Import, L"Nhập JSON", L"",
                                     std::to_wstring(count) + L" mục");
    }

    int ImportItems(const Json& arr, int64_t planId, std::optional<int64_t> parentId, const ItemKind* parentKind,
                    const std::string& path)
    {
        if (!arr.is_array()) {
            Fail(path, L"phải là mảng");
            return 0;
        }
        if (parentKind && !parentKind->allowChildren && !arr.empty()) {
            Fail(path, L"loại \"" + parentKind->name + L"\" không chứa được mục con");
            return 0;
        }
        int count = 0;
        for (size_t i = 0; i < arr.size(); ++i) {
            const Json& o = arr[i];
            const std::string p = path + "[" + std::to_string(i) + "]";
            if (!o.is_object()) {
                Fail(p, L"phải là object");
                continue;
            }
            CheckKeys(o, p, { "id", "kind", "title", "description", "criteria", "start", "due", "status", "priority",
                              "tags", "weight", "progress", "links", "origin", "children" });
            auto uid = Str(o, "id", p, true);
            auto title = Str(o, "title", p, true);
            auto kindUid = Str(o, "kind", p, true);
            if (!uid || !title || !kindUid)
                continue;
            if (!seenItems_.insert(*uid).second) {
                Fail(p + ".id", L"trùng id \"" + *uid + L"\" (id mục phải duy nhất trong toàn bộ dữ liệu)");
                continue;
            }
            bool ok = true;
            const ItemKind* kind = ByUid(cat_.kinds, *kindUid);
            if (!kind) {
                Fail(p + ".kind", L"không có loại mục \"" + *kindUid + L"\" trong danh mục");
                ok = false;
            }

            PlanItem it;
            it.uid = *uid;
            it.title = *title;
            it.planId = planId;
            it.parentId = parentId;
            it.kindId = kind ? kind->id : 0;
            it.description = Str(o, "description", p, false).value_or(L"");
            it.criteria = Str(o, "criteria", p, false).value_or(L"");
            it.originUid = Str(o, "origin", p, false).value_or(L"");
            it.sortOrder = static_cast<int64_t>(i + 1) * 1024;

            if (auto s = Str(o, "status", p, false)) {
                const Status* st = ByUid(cat_.statuses, *s);
                if (!st) {
                    Fail(p + ".status", L"không có trạng thái \"" + *s + L"\"");
                    ok = false;
                } else {
                    it.statusId = st->id;
                }
            } else if (const Status* def = cat_.DefaultStatus()) {
                it.statusId = def->id;
            } else {
                Fail(p, L"chưa có trạng thái nào trong danh mục");
                ok = false;
            }
            if (auto pr = Str(o, "priority", p, false)) {
                const Priority* prio = ByUid(cat_.priorities, *pr);
                if (!prio) {
                    Fail(p + ".priority", L"không có độ ưu tiên \"" + *pr + L"\"");
                    ok = false;
                } else {
                    it.priorityId = prio->id;
                }
            }
            if (auto tags = o.find("tags"); tags != o.end() && !tags->is_null()) {
                if (!tags->is_array()) {
                    Fail(p + ".tags", L"phải là mảng id nhãn");
                    ok = false;
                } else {
                    for (const auto& t : *tags) {
                        const Tag* tag = t.is_string() ? ByUid(cat_.tags, FromUtf8(t.get<std::string>())) : nullptr;
                        if (!tag) {
                            Fail(p + ".tags", L"không có nhãn " + FromUtf8(t.dump()));
                            ok = false;
                        } else if (std::find(it.tagIds.begin(), it.tagIds.end(), tag->id) == it.tagIds.end()) {
                            it.tagIds.push_back(tag->id);
                        }
                    }
                }
            }
            std::optional<double> weight, progress;
            ok = Number(o, "weight", p, 0, 1000, weight) && ok;
            ok = Number(o, "progress", p, 0, 100, progress) && ok;
            it.weight = weight.value_or(1.0);
            if (progress)
                it.progressManual = static_cast<int>(*progress);
            ok = DateField(o, "start", p, false, it.start) && ok;
            ok = DateField(o, "due", p, true, it.due) && ok;
            if (kind && kind->isPoint && it.start.date) {
                Warn(p + ".start", L"loại \"" + kind->name + L"\" là mốc nên chỉ dùng \"due\" — bỏ qua \"start\"");
                it.start = {};
            }
            if (it.start.date && it.due.date && *it.due.date < *it.start.date) {
                Fail(p, L"\"due\" phải sau hoặc bằng \"start\"");
                ok = false;
            }
            if (auto links = o.find("links"); links != o.end() && !links->is_null()) {
                if (!links->is_array()) {
                    Fail(p + ".links", L"phải là mảng");
                    ok = false;
                } else {
                    for (size_t k = 0; k < links->size(); ++k) {
                        const Json& l = (*links)[k];
                        const std::string lp = p + ".links[" + std::to_string(k) + "]";
                        ItemLink link;
                        if (l.is_string()) {
                            link.ref = FromUtf8(l.get<std::string>());
                        } else if (l.is_object()) {
                            link.ref = Str(l, "ref", lp, true).value_or(L"");
                            link.relation = Str(l, "relation", lp, false).value_or(L"related");
                        }
                        if (!one::EntityRef::Parse(link.ref)) {
                            Fail(lp, L"tham chiếu phải dạng \"module:loại:id\"");
                            ok = false;
                            continue;
                        }
                        if (link.relation.empty())
                            link.relation = L"related";
                        it.links.push_back(link);
                    }
                }
            }
            if (!ok)
                continue;   // bỏ cả nhánh con: cha không hợp lệ

            const bool done = cat_.CategoryOf(it.statusId) == StatusCategory::Done;
            auto existing = repo_.FindItemByUid(it.uid);
            if (existing) {
                it.id = existing->id;
                it.createdAt = existing->createdAt;
                it.completedAt = done ? (existing->completedAt.empty() ? one::NowIso() : existing->completedAt) : L"";
                repo_.UpdateItem(it);
                if (existing->planId != planId) {
                    repo_.MoveItemToPlan(it.id, planId);
                    Warn(p, L"mục \"" + it.uid + L"\" được chuyển từ kế hoạch khác sang kế hoạch này");
                }
                repo_.SetParentAndOrder(it.id, parentId, it.sortOrder);
                ++rep_.updated;
            } else {
                it.completedAt = done ? one::NowIso() : L"";
                it.id = repo_.InsertItem(it);
                ++rep_.added;
            }
            ++count;
            if (auto children = o.find("children"); children != o.end() && !children->is_null())
                count += ImportItems(*children, planId, it.id, kind, p + ".children");
        }
        return count;
    }

    struct PreviousLink {
        int64_t      planId;
        std::wstring previousUid;
        std::string  path;
    };

    PlannerService&           svc_;
    one::IDatabase&           db_;
    PlannerRepository&        repo_;
    const one::ImportOptions& opt_;
    one::ImportReport&        rep_;
    Catalog                   cat_;
    std::set<std::wstring>    seenPlans_, seenItems_;
    std::vector<PreviousLink> previousLinks_;
};

std::string Hex(int64_t rgb)
{
    return ToUtf8(one::HexColor(rgb));
}

} // namespace

void ImportPlannerJson(PlannerService& service, const Json& data, const one::ImportOptions& options,
                       one::ImportReport& report)
{
    if (options.dataVersion > 1) {
        report.Fail(L"dataVersion " + std::to_wstring(options.dataVersion) +
                    L" mới hơn bản OneSelf này hỗ trợ (1). Hãy cập nhật OneSelf.");
        return;
    }
    Importer(service, options, report).Run(data);
}

Json ExportPlannerJson(PlannerService& service, const one::ExportOptions& options)
{
    PlannerRepository& repo = service.Repo();
    const Catalog cat = repo.LoadCatalog();
    Json data;

    Json catalogs;
    Json statuses = Json::array();
    for (const auto& s : cat.statuses) {
        Json o{ { "id", ToUtf8(s.uid) }, { "name", ToUtf8(s.name) }, { "category", CategoryCode(s.category) },
                { "color", Hex(s.color) } };
        if (s.isDefault)
            o["default"] = true;
        statuses.push_back(std::move(o));
    }
    catalogs["statuses"] = std::move(statuses);
    Json priorities = Json::array();
    for (const auto& p : cat.priorities)
        priorities.push_back(
            { { "id", ToUtf8(p.uid) }, { "name", ToUtf8(p.name) }, { "level", p.level }, { "color", Hex(p.color) } });
    catalogs["priorities"] = std::move(priorities);
    Json tags = Json::array();
    for (const auto& t : cat.tags)
        tags.push_back({ { "id", ToUtf8(t.uid) }, { "name", ToUtf8(t.name) }, { "color", Hex(t.color) } });
    catalogs["tags"] = std::move(tags);
    Json kinds = Json::array();
    for (const auto& k : cat.kinds)
        kinds.push_back({ { "id", ToUtf8(k.uid) }, { "name", ToUtf8(k.name) }, { "allowChildren", k.allowChildren },
                          { "isPoint", k.isPoint }, { "countsProgress", k.countsProgress } });
    catalogs["kinds"] = std::move(kinds);
    data["catalogs"] = std::move(catalogs);

    const auto plans = repo.ListPlans();
    std::map<int64_t, std::wstring> planUids;
    for (const auto& p : plans)
        planUids[p.id] = p.uid;

    auto uidOf = [](const auto* x) { return x ? ToUtf8(x->uid) : std::string(); };

    Json plansJson = Json::array();
    for (const auto& p : plans) {
        if (p.archived && !options.includeArchived)
            continue;
        Json pj{ { "id", ToUtf8(p.uid) }, { "title", ToUtf8(p.title) } };
        if (!p.description.empty())
            pj["description"] = ToUtf8(p.description);
        if (p.start.date)
            pj["start"] = FormatJsonDate(p.start);
        if (p.end.date)
            pj["end"] = FormatJsonDate(p.end);
        pj["state"] = p.archived ? "archived" : "active";
        pj["version"] = p.version;
        if (p.previousPlanId && planUids.count(*p.previousPlanId))
            pj["previousPlan"] = ToUtf8(planUids[*p.previousPlanId]);
        if (p.archived) {
            if (!p.archivedAt.empty())
                pj["archivedAt"] = ToUtf8(p.archivedAt);
            if (!p.archiveNote.empty())
                pj["archiveNote"] = ToUtf8(p.archiveNote);
        }

        const auto items = repo.ListItems(p.id);   // thứ tự cây
        std::function<Json(std::optional<int64_t>)> build = [&](std::optional<int64_t> parent) {
            Json arr = Json::array();
            for (const auto& it : items) {
                if (it.parentId != parent)
                    continue;
                Json o{ { "id", ToUtf8(it.uid) }, { "kind", uidOf(cat.KindById(it.kindId)) },
                        { "title", ToUtf8(it.title) } };
                if (it.start.date)
                    o["start"] = FormatJsonDate(it.start);
                if (it.due.date)
                    o["due"] = FormatJsonDate(it.due);
                o["status"] = uidOf(cat.StatusById(it.statusId));
                if (it.priorityId)
                    o["priority"] = uidOf(cat.PriorityById(*it.priorityId));
                if (!it.tagIds.empty()) {
                    Json t = Json::array();
                    for (int64_t id : it.tagIds)
                        t.push_back(uidOf(cat.TagById(id)));
                    o["tags"] = std::move(t);
                }
                if (it.weight != 1.0)
                    o["weight"] = it.weight;
                if (it.progressManual)
                    o["progress"] = *it.progressManual;
                if (!it.criteria.empty())
                    o["criteria"] = ToUtf8(it.criteria);
                if (!it.description.empty())
                    o["description"] = ToUtf8(it.description);
                if (!it.links.empty()) {
                    Json l = Json::array();
                    for (const auto& link : it.links)
                        l.push_back({ { "ref", ToUtf8(link.ref) }, { "relation", ToUtf8(link.relation) } });
                    o["links"] = std::move(l);
                }
                if (!it.originUid.empty())
                    o["origin"] = ToUtf8(it.originUid);
                Json children = build(it.id);
                if (!children.empty())
                    o["children"] = std::move(children);
                arr.push_back(std::move(o));
            }
            return arr;
        };
        pj["items"] = build(std::nullopt);
        plansJson.push_back(std::move(pj));
    }
    data["plans"] = std::move(plansJson);
    return data;
}

} // namespace planner
