#include "pch.h"
#include "Modules/Meals/MealsService.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <bcrypt.h>
#include <set>

#pragma comment(lib, "bcrypt.lib")

namespace meals {

namespace {
uint32_t Rand32()
{
    uint32_t v = 0;
    ::BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&v), sizeof(v), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return v;
}
const char* kSlotCols[] = { "for_breakfast", "for_lunch", "for_dinner" };
const int kSlotPercent[] = { 25, 40, 35 };
} // namespace

const wchar_t* SlotName(int slot)
{
    static const wchar_t* n[] = { L"Sáng", L"Trưa", L"Tối" };
    return slot >= 0 && slot < SlotCount ? n[slot] : L"?";
}

int64_t MealsService::DailyBudget() { return core_.Settings().GetInt("dailyBudget", 100000); }

void MealsService::SetDailyBudget(int64_t v)
{
    if (v < 10000 || v > 10000000)
        throw one::Error(L"Ngân sách ăn mỗi ngày nên từ 10.000 đ đến 10.000.000 đ.");
    core_.Settings().SetInt("dailyBudget", v);
    Publish();
}

int64_t MealsService::SlotBudget(int slot) { return DailyBudget() * kSlotPercent[slot] / 100; }

std::vector<Dish> MealsService::Dishes(bool activeOnly)
{
    std::vector<Dish> v;
    auto st = core_.Db().Prepare(std::string("SELECT id, uid, name, COALESCE(note,''), for_breakfast, for_lunch, for_dinner, "
                                             "est_cost, active FROM meals_dishes ") +
                                 (activeOnly ? "WHERE active = 1 " : "") + "ORDER BY sort_order, id");
    while (st->Step()) {
        Dish d;
        d.id = st->GetInt64(0);
        d.uid = st->GetText(1);
        d.name = st->GetText(2);
        d.note = st->GetText(3);
        for (int s = 0; s < SlotCount; ++s)
            d.slots[s] = st->GetBool(4 + s);
        d.cost = st->GetInt64(7);
        d.active = st->GetBool(8);
        v.push_back(std::move(d));
    }
    return v;
}

std::vector<PlannedMeal> MealsService::Plan(const Date& from, const Date& to)
{
    std::vector<PlannedMeal> v;
    auto st = core_.Db().Prepare(
        "SELECT p.id, p.plan_date, p.slot, p.dish_id, COALESCE(d.name, '(món đã xóa)'), COALESCE(d.note, ''), p.cost, p.eaten "
        "FROM meals_plan p LEFT JOIN meals_dishes d ON d.id = p.dish_id "
        "WHERE p.plan_date BETWEEN ?1 AND ?2 ORDER BY p.plan_date, p.slot");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step()) {
        PlannedMeal m;
        m.id = st->GetInt64(0);
        if (auto d = Date::Parse(st->GetUtf8(1)))
            m.date = *d;
        m.slot = st->GetInt(2);
        m.dishId = st->GetInt64(3);
        m.dishName = st->GetText(4);
        m.note = st->GetText(5);
        m.cost = st->GetInt64(6);
        m.eaten = st->GetBool(7);
        v.push_back(std::move(m));
    }
    return v;
}

std::map<int64_t, int64_t> MealsService::LastUsed(const Date& before)
{
    std::map<int64_t, int64_t> r;   // dish -> serial gần nhất
    auto st = core_.Db().Prepare("SELECT dish_id, MAX(plan_date) FROM meals_plan WHERE plan_date >= ?1 GROUP BY dish_id");
    st->BindDate(1, before.AddDays(-14));
    while (st->Step())
        if (auto d = Date::Parse(st->GetUtf8(1)))
            r[st->GetInt64(0)] = d->ToSerial();
    return r;
}

std::optional<int64_t> MealsService::PickDish(int slot, const std::vector<Dish>& dishes,
                                              const std::map<int64_t, int64_t>& lastUsed, int64_t serial, int64_t avoidId)
{
    const int64_t budget = SlotBudget(slot);
    // Ưu tiên: hợp bữa, không vượt ngân sách bữa quá 15%, không lặp trong 2 ngày gần nhất.
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<const Dish*> pool;
        for (const auto& d : dishes) {
            if (!d.slots[slot] || d.id == avoidId)
                continue;
            if (pass < 2 && d.cost > budget * 115 / 100)
                continue;
            auto f = lastUsed.find(d.id);
            if (pass == 0 && f != lastUsed.end() && std::llabs(serial - f->second) <= 2)
                continue;
            pool.push_back(&d);
        }
        if (!pool.empty())
            return pool[Rand32() % pool.size()]->id;
    }
    return std::nullopt;
}

int MealsService::Generate(const GenerateOptions& o)
{
    if (!o.from.IsValid() || !o.to.IsValid() || o.to.ToSerial() < o.from.ToSerial())
        throw one::Error(L"Khoảng ngày không hợp lệ.");
    if (o.to.ToSerial() - o.from.ToSerial() > 92)
        throw one::Error(L"Mỗi lần sinh tối đa 3 tháng.");
    const auto dishes = Dishes(true);
    if (dishes.empty())
        throw one::Error(L"Chưa có món ăn nào. Bấm \"Danh sách món...\" để thêm, hoặc nạp dữ liệu mẫu (Tệp > Nạp dữ liệu mẫu).");
    auto lastUsed = LastUsed(o.from);
    auto& db = core_.Db();
    one::Transaction tx(db);
    int created = 0;
    for (int64_t s = o.from.ToSerial(); s <= o.to.ToSerial(); ++s) {
        const Date d = Date::FromSerial(s);
        if (!(o.weekdays & (1u << ((d.DayOfWeek() + 6) % 7))))
            continue;
        for (int slot = 0; slot < SlotCount; ++slot) {
            if (!o.slots[slot])
                continue;
            auto exists = db.Prepare("SELECT id FROM meals_plan WHERE plan_date = ?1 AND slot = ?2");
            exists->BindDate(1, d).Bind(2, slot);
            const bool has = exists->Step();
            if (has && !o.overwrite)
                continue;
            auto pick = PickDish(slot, dishes, lastUsed, s, 0);
            if (!pick)
                continue;
            int64_t cost = 0;
            for (const auto& x : dishes)
                if (x.id == *pick)
                    cost = x.cost;
            auto st = db.Prepare(
                "INSERT INTO meals_plan(plan_date, slot, dish_id, cost, eaten) VALUES(?1, ?2, ?3, ?4, 0) "
                "ON CONFLICT(plan_date, slot) DO UPDATE SET dish_id = excluded.dish_id, cost = excluded.cost, eaten = 0");
            st->BindDate(1, d).Bind(2, slot).Bind(3, *pick).Bind(4, cost);
            st->Step();
            lastUsed[*pick] = s;
            ++created;
        }
    }
    tx.Commit();
    Publish();
    return created;
}

void MealsService::Reroll(int64_t mealId)
{
    auto st = core_.Db().Prepare("SELECT plan_date, slot, dish_id FROM meals_plan WHERE id = ?1");
    st->Bind(1, mealId);
    if (!st->Step())
        return;
    const auto d = Date::Parse(st->GetUtf8(0));
    const int slot = st->GetInt(1);
    const int64_t cur = st->GetInt64(2);
    const auto dishes = Dishes(true);
    auto pick = PickDish(slot, dishes, LastUsed(*d), d->ToSerial(), cur);
    if (!pick)
        throw one::Error(L"Không còn món nào khác phù hợp với bữa này.");
    SetDish(mealId, *pick);
}

void MealsService::SetDish(int64_t mealId, int64_t dishId)
{
    int64_t cost = 0;
    for (const auto& x : Dishes(false))
        if (x.id == dishId)
            cost = x.cost;
    auto st = core_.Db().Prepare("UPDATE meals_plan SET dish_id = ?2, cost = ?3 WHERE id = ?1");
    st->Bind(1, mealId).Bind(2, dishId).Bind(3, cost);
    st->Step();
    Publish();
}

void MealsService::SetEaten(int64_t mealId, bool eaten)
{
    auto st = core_.Db().Prepare("UPDATE meals_plan SET eaten = ?2 WHERE id = ?1");
    st->Bind(1, mealId).BindBool(2, eaten);
    st->Step();
    Publish();
}

void MealsService::DeleteMeal(int64_t mealId)
{
    auto st = core_.Db().Prepare("DELETE FROM meals_plan WHERE id = ?1");
    st->Bind(1, mealId);
    st->Step();
    Publish();
}

std::map<int64_t, int64_t> MealsService::CostByDay(const Date& from, const Date& to, bool eatenOnly)
{
    std::map<int64_t, int64_t> r;
    auto st = core_.Db().Prepare(std::string("SELECT plan_date, SUM(cost) FROM meals_plan WHERE plan_date BETWEEN ?1 AND ?2 ") +
                                 (eatenOnly ? "AND eaten = 1 " : "") + "GROUP BY plan_date");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step())
        if (auto d = Date::Parse(st->GetUtf8(0)))
            r[d->ToSerial()] = st->GetInt64(1);
    return r;
}

one::LookupDescriptor MealsService::DishLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"dish";
    d.title = L"Món ăn";
    d.table = "meals_dishes";
    auto col = [](const char* c, const wchar_t* l, T t, bool req = false, const wchar_t* def = L"") {
        one::LookupColumn x;
        x.column = c;
        x.label = l;
        x.type = t;
        x.required = req;
        x.defaultValue = def;
        return x;
    };
    one::LookupColumn cost = col("est_cost", L"Giá ước tính / suất", T::Money, true, L"30000");
    cost.maxValue = 5000000;
    d.columns = { col("name", L"Tên món", T::Text, true), col("for_breakfast", L"Bữa sáng", T::Bool),
                  col("for_lunch", L"Bữa trưa", T::Bool, false, L"1"), col("for_dinner", L"Bữa tối", T::Bool, false, L"1"),
                  cost, col("note", L"Lưu ý (thận, cách nấu)", T::Text), col("active", L"Đang dùng", T::Bool, false, L"1") };
    d.inUseSql = "SELECT COUNT(*) FROM meals_plan WHERE dish_id = ?1";
    d.changedTopic = "meals.changed";
    return d;
}

void MealsService::Publish()
{
    core_.Events().Publish({ "meals.changed", L"", one::Json::object() });
}

// ---------------------------------------------------------------------------
// JSON: { "dishes": [ {id, name, meals: ["sang","trua","toi"], cost, note, active} ],
//         "plan":   [ {date, meal: "sang|trua|toi", dish: <id>, cost, eaten} ] }
// ---------------------------------------------------------------------------

void MealsService::ImportJson(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep)
{
    static const char* kSlotCodes[] = { "sang", "trua", "toi" };
    one::JsonReader r(rep);
    if (!data.is_object()) {
        r.Fail("data", L"phải là object");
        return;
    }
    r.CheckKeys(data, "data", { "dishes", "plan" });
    auto& db = core_.Db();
    if (opt.mode == one::ImportMode::Replace) {
        rep.removed += static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM meals_dishes"));
        db.Exec("DELETE FROM meals_plan; DELETE FROM meals_dishes;");
    }
    std::set<std::wstring> seen;
    if (const one::Json* arr = r.Array(data, "dishes", "data")) {
        for (size_t i = 0; i < arr->size(); ++i) {
            const one::Json& o = (*arr)[i];
            const std::string p = "data.dishes[" + std::to_string(i) + "]";
            r.CheckKeys(o, p, { "id", "name", "meals", "cost", "note", "active" });
            const int before = r.Errors();
            auto id = r.Str(o, "id", p, true);
            auto name = r.Str(o, "name", p, true);
            bool slots[SlotCount] = { false, false, false };
            if (const one::Json* m = r.Array(o, "meals", p))
                for (const auto& x : *m)
                    for (int s = 0; s < SlotCount; ++s)
                        if (x.is_string() && x.get<std::string>() == kSlotCodes[s])
                            slots[s] = true;
            const int64_t cost = r.Int(o, "cost", p, 0, 5000000).value_or(30000);
            const std::wstring note = r.Str(o, "note", p).value_or(L"");
            const bool active = r.Bool(o, "active", p).value_or(true);
            if (!id || !name || r.Errors() != before || !seen.insert(*id).second)
                continue;
            auto ex = db.Prepare("SELECT 1 FROM meals_dishes WHERE uid = ?1");
            ex->Bind(1, *id);
            const bool existed = ex->Step();
            auto st = db.Prepare(
                "INSERT INTO meals_dishes(uid, name, note, for_breakfast, for_lunch, for_dinner, est_cost, active, sort_order) "
                "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) ON CONFLICT(uid) DO UPDATE SET name = excluded.name, "
                "note = excluded.note, for_breakfast = excluded.for_breakfast, for_lunch = excluded.for_lunch, "
                "for_dinner = excluded.for_dinner, est_cost = excluded.est_cost, active = excluded.active");
            st->Bind(1, *id).Bind(2, *name).Bind(3, note).BindBool(4, slots[0]).BindBool(5, slots[1]).BindBool(6, slots[2])
                .Bind(7, cost).BindBool(8, active).Bind(9, static_cast<int64_t>(i + 1) * 10);
            st->Step();
            existed ? ++rep.updated : ++rep.added;
        }
    }
    if (const one::Json* arr = r.Array(data, "plan", "data")) {
        for (size_t i = 0; i < arr->size(); ++i) {
            const one::Json& o = (*arr)[i];
            const std::string p = "data.plan[" + std::to_string(i) + "]";
            auto date = r.DateIso(o, "date", p, true);
            const std::wstring meal = r.Str(o, "meal", p).value_or(L"");
            auto dish = r.Str(o, "dish", p, true);
            int slot = -1;
            for (int s = 0; s < SlotCount; ++s)
                if (meal == one::FromUtf8(kSlotCodes[s]))
                    slot = s;
            if (!date || !dish || slot < 0)
                continue;
            auto q = db.Prepare("SELECT id FROM meals_dishes WHERE uid = ?1");
            q->Bind(1, *dish);
            if (!q->Step()) {
                r.Fail(p + ".dish", L"không có món \"" + *dish + L"\"");
                continue;
            }
            auto st = db.Prepare(
                "INSERT INTO meals_plan(plan_date, slot, dish_id, cost, eaten) VALUES(?1, ?2, ?3, ?4, ?5) "
                "ON CONFLICT(plan_date, slot) DO UPDATE SET dish_id = excluded.dish_id, cost = excluded.cost, eaten = excluded.eaten");
            st->BindDate(1, *date).Bind(2, slot).Bind(3, q->GetInt64(0)).Bind(4, r.Int(o, "cost", p, 0, 5000000).value_or(0))
                .BindBool(5, r.Bool(o, "eaten", p).value_or(false));
            st->Step();
            ++rep.added;
        }
    }
    Publish();
}

one::Json MealsService::ExportJson()
{
    static const char* kSlotCodes[] = { "sang", "trua", "toi" };
    one::Json dishes = one::Json::array();
    for (const auto& d : Dishes(false)) {
        one::Json m = one::Json::array();
        for (int s = 0; s < SlotCount; ++s)
            if (d.slots[s])
                m.push_back(kSlotCodes[s]);
        one::Json o{ { "id", one::ToUtf8(d.uid) }, { "name", one::ToUtf8(d.name) }, { "meals", m }, { "cost", d.cost } };
        if (!d.note.empty())
            o["note"] = one::ToUtf8(d.note);
        if (!d.active)
            o["active"] = false;
        dishes.push_back(std::move(o));
    }
    one::Json plan = one::Json::array();
    auto st = core_.Db().Prepare(
        "SELECT p.plan_date, p.slot, d.uid, p.cost, p.eaten FROM meals_plan p JOIN meals_dishes d ON d.id = p.dish_id "
        "ORDER BY p.plan_date, p.slot");
    while (st->Step())
        plan.push_back({ { "date", st->GetUtf8(0) }, { "meal", kSlotCodes[st->GetInt(1)] }, { "dish", st->GetUtf8(2) },
                         { "cost", st->GetInt64(3) }, { "eaten", st->GetBool(4) } });
    return one::Json{ { "dishes", std::move(dishes) }, { "plan", std::move(plan) } };
}

} // namespace meals
