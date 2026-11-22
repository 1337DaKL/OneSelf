#pragma once
// Truy cập SQL thuần cho module Kế hoạch. Không chứa luật nghiệp vụ, không phát event.

#include <optional>
#include <vector>
#include "Core/Sdk/IDatabase.h"
#include "Modules/Planner/Model/PlannerTypes.h"

namespace planner {

class PlannerRepository {
public:
    explicit PlannerRepository(one::IDatabase& db) : db_(db) {}

    Catalog LoadCatalog();

    // ---- Kế hoạch
    std::vector<Plan>   ListPlans();
    std::optional<Plan> GetPlan(int64_t id);
    std::optional<Plan> FindPlanByUid(const std::wstring& uid);
    int64_t InsertPlan(const Plan& p);
    void    UpdatePlan(const Plan& p);
    void    SetPlanArchived(int64_t id, const std::wstring& note);
    void    UpdatePlanAll(const Plan& p);   // mọi cột (dùng khi nhập JSON)
    void    SetPreviousPlan(int64_t id, std::optional<int64_t> previousId);
    void    MoveItemToPlan(int64_t itemId, int64_t planId);
    void    SetCompletedAt(int64_t itemId, const std::wstring& completedAt);
    void    DeletePlan(int64_t id);

    // ---- Mục
    std::vector<PlanItem>   ListItems(int64_t planId);        // kèm nhãn và liên kết
    std::optional<PlanItem> GetItem(int64_t id);
    std::optional<PlanItem> FindItemByUid(const std::wstring& uid);
    std::optional<PlanItem> FindLatestByOrigin(const std::wstring& originUid);  // mục ở phiên bản sau
    int64_t InsertItem(const PlanItem& item);                 // gồm nhãn + liên kết
    void    UpdateItem(const PlanItem& item);                 // gồm nhãn + liên kết
    void    DeleteItem(int64_t id);
    void    SetStatus(int64_t id, int64_t statusId, const std::wstring& completedAt);
    void    SetDates(int64_t id, const DateValue& start, const DateValue& due);
    void    SetParentAndOrder(int64_t id, std::optional<int64_t> parentId, int64_t sortOrder);
    std::vector<int64_t> SiblingIds(int64_t planId, std::optional<int64_t> parentId);   // theo thứ tự
    int64_t NextSortOrder(int64_t planId, std::optional<int64_t> parentId);
    int     CountOverdueActive(const Date& today);

private:
    void SaveTags(int64_t itemId, const std::vector<int64_t>& tagIds);
    void SaveLinks(int64_t itemId, const std::vector<ItemLink>& links);
    static PlanItem ReadItem(one::IStatement& st);
    static Plan     ReadPlan(one::IStatement& st);

    one::IDatabase& db_;
};

} // namespace planner
