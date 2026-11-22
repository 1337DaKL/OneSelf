#include "pch.h"
#include "Modules/Shopping/ShopRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace shopping {

namespace {

constexpr char kItemSelect[] =
    "SELECT i.id, i.uid, i.name, i.category_id, i.qty, i.priority, i.necessity, i.est_price, i.note, i.bought, i.bought_at, "
    "c.name, c.auto_top FROM shop_items i JOIN shop_categories c ON c.id = i.category_id ";

ItemRow ReadRow(one::IStatement& st)
{
    ItemRow r;
    r.item.id = st.GetInt64(0);
    r.item.uid = st.GetText(1);
    r.item.name = st.GetText(2);
    r.item.categoryId = st.GetInt64(3);
    r.item.qty = st.GetText(4);
    r.item.priority = st.GetInt(5);
    r.item.necessity = NecessityFromCode(one::ToUtf8(st.GetText(6))).value_or(Necessity::Should);
    r.item.estPrice = st.GetOptInt64(7);
    r.item.note = st.GetText(8);
    r.item.bought = st.GetBool(9);
    r.item.boughtAt = st.GetText(10);
    r.categoryName = st.GetText(11);
    r.autoTop = st.GetBool(12);
    return r;
}

std::wstring Lower(std::wstring s)
{
    for (auto& c : s)
        c = static_cast<wchar_t>(::towlower(c));
    return s;
}

} // namespace

const wchar_t* PriorityLabel(int effective)
{
    switch (effective) {
    case 0: return L"Quan trọng nhất";
    case 1: return L"Cao";
    case 3: return L"Thấp";
    default: return L"Trung bình";
    }
}

const wchar_t* NecessityLabel(Necessity n)
{
    switch (n) {
    case Necessity::Need: return L"Cần thiết";
    case Necessity::Want: return L"Muốn (không cần)";
    default: return L"Nên có";
    }
}

const char* NecessityCode(Necessity n)
{
    switch (n) {
    case Necessity::Need: return "need";
    case Necessity::Want: return "want";
    default: return "should";
    }
}

std::optional<Necessity> NecessityFromCode(const std::string& c)
{
    if (c == "need")
        return Necessity::Need;
    if (c == "should")
        return Necessity::Should;
    if (c == "want")
        return Necessity::Want;
    return std::nullopt;
}

void ShopRepository::Publish()
{
    core_.Events().Publish({ "shopping.changed", L"", one::Json::object() });
}

std::vector<Category> ShopRepository::Categories()
{
    std::vector<Category> v;
    auto st = core_.Db().Prepare("SELECT id, uid, name, auto_top FROM shop_categories ORDER BY sort_order, id");
    while (st->Step()) {
        Category c;
        c.id = st->GetInt64(0);
        c.uid = st->GetText(1);
        c.name = st->GetText(2);
        c.autoTop = st->GetBool(3);
        v.push_back(std::move(c));
    }
    return v;
}

std::optional<Category> ShopRepository::FindCategoryByName(const std::wstring& name)
{
    const std::wstring key = Lower(name);
    for (auto& c : Categories())
        if (Lower(c.name) == key)
            return c;
    return std::nullopt;
}

one::LookupDescriptor ShopRepository::CategoryLookup() const
{
    using T = one::LookupColumnType;
    one::LookupDescriptor d;
    d.moduleId = kModuleId;
    d.entityType = L"category";
    d.title = L"Danh mục mua sắm";
    d.table = "shop_categories";
    auto col = [](const char* c, const wchar_t* l, T t, bool req = false, const wchar_t* def = L"") {
        one::LookupColumn x;
        x.column = c;
        x.label = l;
        x.type = t;
        x.required = req;
        x.defaultValue = def;
        return x;
    };
    d.columns = { col("name", L"Tên danh mục", T::Text, true),
                  col("auto_top", L"Luôn ưu tiên cao nhất (vd. Thức ăn)", T::Bool) };
    d.inUseSql = "SELECT COUNT(*) FROM shop_items WHERE category_id = ?1";
    d.changedTopic = "shopping.changed";
    return d;
}

std::vector<ItemRow> ShopRepository::Items(const Filter& f)
{
    std::string sql = std::string(kItemSelect) + "WHERE 1=1 ";
    if (f.status == Filter::Status::Todo)
        sql += "AND i.bought = 0 ";
    else if (f.status == Filter::Status::Bought)
        sql += "AND i.bought = 1 ";
    if (f.categoryId)
        sql += "AND i.category_id = ?1 ";
    sql += "ORDER BY i.bought, CASE WHEN c.auto_top = 1 THEN 0 ELSE i.priority END, "
           "CASE i.necessity WHEN 'need' THEN 0 WHEN 'should' THEN 1 ELSE 2 END, i.name COLLATE NOCASE";
    auto st = core_.Db().Prepare(sql);
    if (f.categoryId)
        st->Bind(1, f.categoryId);
    const std::wstring needle = Lower(f.search);
    std::vector<ItemRow> out;
    while (st->Step()) {
        ItemRow r = ReadRow(*st);
        if (f.necessity && r.item.necessity != *f.necessity)
            continue;
        if (!needle.empty() && Lower(r.item.name + L" " + r.item.note + L" " + r.categoryName).find(needle) == std::wstring::npos)
            continue;
        out.push_back(std::move(r));
    }
    return out;
}

std::optional<ItemRow> ShopRepository::GetItem(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kItemSelect) + "WHERE i.id = ?1");
    st->Bind(1, id);
    if (!st->Step())
        return std::nullopt;
    return ReadRow(*st);
}

std::optional<ItemRow> ShopRepository::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kItemSelect) + "WHERE i.uid = ?1");
    st->Bind(1, uid);
    if (!st->Step())
        return std::nullopt;
    return ReadRow(*st);
}

int64_t ShopRepository::SaveItem(Item it)
{
    auto trim = [](std::wstring s) {
        const wchar_t* ws = L" \t\r\n";
        const size_t a = s.find_first_not_of(ws);
        if (a == std::wstring::npos)
            return std::wstring();
        return s.substr(a, s.find_last_not_of(ws) - a + 1);
    };
    it.name = trim(it.name);
    it.qty = trim(it.qty);
    it.note = trim(it.note);
    if (it.name.empty())
        throw one::Error(L"Chưa nhập tên món cần mua");
    if (it.priority < 1 || it.priority > 3)
        throw one::Error(L"Mức ưu tiên không hợp lệ");
    if (it.estPrice && (*it.estPrice < 0 || *it.estPrice > 100000000000LL))
        throw one::Error(L"Giá dự kiến không hợp lệ");
    {
        auto st = core_.Db().Prepare("SELECT COUNT(*) FROM shop_categories WHERE id = ?1");
        st->Bind(1, it.categoryId);
        if (!st->Step() || st->GetInt(0) == 0)
            throw one::Error(L"Chưa chọn danh mục");
    }

    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    if (it.id == 0) {
        if (it.uid.empty())
            it.uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO shop_items(uid, name, category_id, qty, priority, necessity, est_price, note, bought, bought_at, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?11)");
        st->Bind(1, it.uid).Bind(2, it.name).Bind(3, it.categoryId).Bind(4, it.qty).Bind(5, it.priority);
        st->BindUtf8(6, NecessityCode(it.necessity));
        st->BindOpt(7, it.estPrice);
        st->Bind(8, it.note).BindBool(9, it.bought);
        if (it.bought)
            st->Bind(10, it.boughtAt.empty() ? one::Date::Today().ToIsoW() : it.boughtAt);
        else
            st->Bind(10, nullptr);
        st->Bind(11, now);
        st->Step();
        it.id = db.LastInsertId();
        core_.History().Record(L"item", it.uid, one::ChangeAction::Create, L"Món mua sắm", L"", it.name);
    } else {
        auto old = GetItem(it.id);
        if (!old)
            throw one::Error(L"Món này không còn tồn tại");
        it.uid = old->item.uid;
        auto st = db.Prepare(
            "UPDATE shop_items SET name = ?2, category_id = ?3, qty = ?4, priority = ?5, necessity = ?6, est_price = ?7, note = ?8, "
            "bought = ?9, bought_at = ?10, updated_at = ?11 WHERE id = ?1");
        st->Bind(1, it.id).Bind(2, it.name).Bind(3, it.categoryId).Bind(4, it.qty).Bind(5, it.priority);
        st->BindUtf8(6, NecessityCode(it.necessity));
        st->BindOpt(7, it.estPrice);
        st->Bind(8, it.note).BindBool(9, it.bought);
        if (it.bought)
            st->Bind(10, !old->item.boughtAt.empty() ? old->item.boughtAt : one::Date::Today().ToIsoW());
        else
            st->Bind(10, nullptr);
        st->Bind(11, now);
        st->Step();
        core_.History().Record(L"item", it.uid, one::ChangeAction::Update, L"Món mua sắm", old->item.name, it.name);
    }
    Publish();
    tx.Commit();
    return it.id;
}

void ShopRepository::SetBought(int64_t id, bool bought)
{
    auto old = GetItem(id);
    if (!old || old->item.bought == bought)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("UPDATE shop_items SET bought = ?2, bought_at = ?3, updated_at = ?4 WHERE id = ?1");
    st->Bind(1, id).BindBool(2, bought);
    if (bought)
        st->Bind(3, one::Date::Today().ToIsoW());
    else
        st->Bind(3, nullptr);
    st->Bind(4, one::NowIso());
    st->Step();
    core_.History().Record(L"item", old->item.uid, one::ChangeAction::Update, bought ? L"Đã mua" : L"Chưa mua", old->item.name, L"");
    Publish();
    tx.Commit();
}

void ShopRepository::DeleteItem(int64_t id)
{
    auto old = GetItem(id);
    if (!old)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM shop_items WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"item", old->item.uid, one::ChangeAction::Delete, L"Món mua sắm", old->item.name, L"");
    Publish();
    tx.Commit();
}

int ShopRepository::DeleteBought()
{
    auto& db = core_.Db();
    one::Transaction tx(db);
    const int n = static_cast<int>(one::QueryInt(db, "SELECT COUNT(*) FROM shop_items WHERE bought = 1"));
    db.Exec("DELETE FROM shop_items WHERE bought = 1;");
    if (n > 0)
        core_.History().Record(L"catalog", L"shopping", one::ChangeAction::Delete, L"Xóa các món đã mua", std::to_wstring(n) + L" món", L"");
    Publish();
    tx.Commit();
    return n;
}

Summary ShopRepository::Summarize()
{
    Summary s;
    auto st = core_.Db().Prepare("SELECT necessity, est_price FROM shop_items WHERE bought = 0");
    while (st->Step()) {
        ++s.todoCount;
        const auto price = st->GetOptInt64(1);
        if (price)
            s.todoTotal += *price;
        else
            ++s.noPriceCount;
        if (st->GetText(0) == L"want") {
            ++s.wantCount;
            s.wantTotal += price.value_or(0);
        }
    }
    return s;
}

void ShopRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM shop_items;");
    Publish();
}

} // namespace shopping
