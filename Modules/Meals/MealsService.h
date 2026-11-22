#pragma once
// Module Ăn uống: ngân sách ăn mỗi ngày, danh sách món (an toàn cho người có một thận: ít muối, đạm vừa phải),
// sinh thực đơn 3 bữa cho các ngày được chọn, đánh dấu đã ăn, thống kê chi phí.

#include <map>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Date.h"
#include "Core/Sdk/Lookup.h"
#include "Core/Sdk/DataPort.h"

namespace meals {

using one::Date;
inline constexpr wchar_t kModuleId[] = L"meals";

enum Slot { Breakfast = 0, Lunch = 1, Dinner = 2, SlotCount = 3 };
const wchar_t* SlotName(int slot);

struct Dish {
    int64_t      id = 0;
    std::wstring uid, name, note;
    bool         slots[SlotCount] = { false, false, false };
    int64_t      cost = 0;       // ước tính / suất (đồng)
    bool         active = true;
};

struct PlannedMeal {
    int64_t      id = 0;
    Date         date;
    int          slot = 0;
    int64_t      dishId = 0;
    std::wstring dishName, note;
    int64_t      cost = 0;
    bool         eaten = false;
};

struct GenerateOptions {
    Date    from, to;
    bool    slots[SlotCount] = { true, true, true };
    uint8_t weekdays = 0x7F;   // bit0 = Thứ Hai
    bool    overwrite = false;
};

class MealsService {
public:
    explicit MealsService(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    int64_t DailyBudget();
    void    SetDailyBudget(int64_t v);
    int64_t SlotBudget(int slot);   // sáng 25%, trưa 40%, tối 35%

    std::vector<Dish>        Dishes(bool activeOnly);
    std::vector<PlannedMeal> Plan(const Date& from, const Date& to);
    int  Generate(const GenerateOptions& o);   // trả số bữa đã tạo
    void Reroll(int64_t mealId);
    void SetDish(int64_t mealId, int64_t dishId);
    void SetEaten(int64_t mealId, bool eaten);
    void DeleteMeal(int64_t mealId);
    std::map<int64_t, int64_t> CostByDay(const Date& from, const Date& to, bool eatenOnly);   // serial -> đồng

    one::LookupDescriptor DishLookup() const;

    void      ImportJson(const one::Json& data, const one::ImportOptions& opt, one::ImportReport& rep);
    one::Json ExportJson();

private:
    std::optional<int64_t> PickDish(int slot, const std::vector<Dish>& dishes, const std::map<int64_t, int64_t>& lastUsed,
                                    int64_t serial, int64_t avoidId);
    std::map<int64_t, int64_t> LastUsed(const Date& before);
    void Publish();
    one::ICoreServices& core_;
};

} // namespace meals
