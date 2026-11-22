#pragma once
// Module Mua sắm: danh sách đồ cần mua, chia theo danh mục, mức ưu tiên và mức cần thiết.
// Danh mục có cờ "luôn ưu tiên cao nhất" (mặc định: Thức ăn) — món thuộc danh mục đó tự động đứng đầu.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Lookup.h"
#include "Core/Sdk/Date.h"

namespace shopping {

inline constexpr wchar_t kModuleId[] = L"shopping";

enum class Necessity { Need, Should, Want };   // Cần thiết / Nên có / Muốn (không cần)

struct Category {
    int64_t      id = 0;
    std::wstring uid, name;
    bool         autoTop = false;   // tự động ưu tiên cao nhất (thức ăn)
};

struct Item {
    int64_t                id = 0;
    std::wstring           uid, name;
    int64_t                categoryId = 0;
    std::wstring           qty;
    int                    priority = 2;          // 1 Cao, 2 Trung bình, 3 Thấp (người dùng chọn)
    Necessity              necessity = Necessity::Should;
    std::optional<int64_t> estPrice;              // đồng
    std::wstring           note;
    bool                   bought = false;
    std::wstring           boughtAt;              // ISO ngày
};

struct ItemRow {
    Item         item;
    std::wstring categoryName;
    bool         autoTop = false;
    // Ưu tiên thực tế: 0 = quan trọng nhất (danh mục tự động), còn lại = item.priority.
    int EffectivePriority() const { return autoTop ? 0 : item.priority; }
};

const wchar_t* PriorityLabel(int effective);        // 0..3
const wchar_t* NecessityLabel(Necessity n);
const char*    NecessityCode(Necessity n);
std::optional<Necessity> NecessityFromCode(const std::string& c);

struct Filter {
    enum class Status { Todo, Bought, All } status = Status::Todo;
    int64_t                  categoryId = 0;     // 0 = tất cả
    std::optional<Necessity> necessity;
    std::wstring             search;
};

struct Summary {
    int     todoCount = 0;
    int64_t todoTotal = 0;      // dự kiến tổng các món cần mua
    int     wantCount = 0;      // món "Muốn (không cần)" chưa mua
    int64_t wantTotal = 0;      // tiền có thể tiết kiệm nếu bỏ chúng
    int     noPriceCount = 0;
};

class ShopRepository {
public:
    explicit ShopRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<Category> Categories();
    std::optional<Category> FindCategoryByName(const std::wstring& name);
    one::LookupDescriptor CategoryLookup() const;

    std::vector<ItemRow>    Items(const Filter& f);   // đã sắp xếp: chưa mua trước, rồi ưu tiên, mức cần thiết, tên
    std::optional<ItemRow>  GetItem(int64_t id);
    std::optional<ItemRow>  FindByUid(const std::wstring& uid);
    int64_t SaveItem(Item item);
    void    SetBought(int64_t id, bool bought);
    void    DeleteItem(int64_t id);
    int     DeleteBought();
    Summary Summarize();
    void    ClearAll();

    void Publish();

private:
    one::ICoreServices& core_;
};

} // namespace shopping
