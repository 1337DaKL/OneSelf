#pragma once
// Luật nghiệp vụ của module Kế hoạch: kiểm tra hợp lệ, ghi lịch sử, phát event, đồng bộ nhắc nhở.
// Mọi thao tác ghi đều trong transaction; event chỉ phát sau khi commit (EventBus của lõi lo việc này).

#include <functional>
#include <optional>
#include <vector>
#include "Core/Sdk/ICoreServices.h"
#include "Core/Sdk/Lookup.h"
#include "Modules/Planner/Model/PlannerTypes.h"
#include "Modules/Planner/Repo/PlannerRepository.h"

namespace planner {

struct ShiftRow {
    int64_t      id = 0;
    std::wstring title;
    DateValue    oldStart, oldDue, newStart, newDue;
};

struct MonthStats {
    int done = 0;
    int total = 0;
};

class PlannerService {
public:
    explicit PlannerService(one::ICoreServices& core);

    one::ICoreServices& Core() { return core_; }
    PlannerRepository&  Repo() { return repo_; }   // cho bộ nhập/xuất JSON

    // ---- Đọc
    Catalog             LoadCatalog();
    std::vector<Plan>   ListPlans();
    std::optional<Plan> GetPlan(int64_t id);
    std::optional<Plan> FindPlanByUid(const std::wstring& uid);
    PlanData            LoadPlan(int64_t planId);
    std::optional<PlanItem> GetItem(int64_t id);
    std::optional<PlanItem> FindItemByUid(const std::wstring& uid);
    std::optional<PlanItem> FindLatestByOrigin(const std::wstring& uid);
    int                 CountOverdueActive();

    static void       ComputeStats(PlanData& data);
    static MonthStats StatsForMonth(const PlanData& data, int year, int month);
    static int        CountDescendants(const PlanData& data, int64_t id);

    // ---- Kế hoạch
    int64_t CreatePlan(Plan plan);
    void    UpdatePlan(const Plan& plan);
    void    DeletePlan(int64_t planId);
    // Lưu trữ kế hoạch hiện tại (chỉ xem) và tạo bản sao làm phiên bản mới. Trả id kế hoạch mới.
    int64_t ArchiveAndCreateVersion(int64_t planId, const std::wstring& newTitle, const std::wstring& note);

    // ---- Mục
    int64_t CreateItem(PlanItem item);   // item.sortOrder bị bỏ qua: luôn thêm vào cuối nhóm anh em
    void    UpdateItem(const PlanItem& item);
    void    DeleteItem(int64_t itemId);
    void    SetStatus(int64_t itemId, int64_t statusId);
    // Chuyển mục sang cha mới (nullopt = gốc), đặt trước beforeId (nullopt = cuối).
    void    MoveItem(int64_t itemId, std::optional<int64_t> newParentId, std::optional<int64_t> beforeId);
    void    MoveSibling(int64_t itemId, int delta);
    std::vector<ShiftRow> PreviewShift(int64_t itemId, int months, bool shiftStart);
    void    ApplyShift(int64_t itemId, int months, bool shiftStart);

    // ---- Nhắc nhở
    void SyncAllReminders();

    // ---- Danh mục (sửa qua hộp thoại chung của lõi)
    one::LookupDescriptor StatusLookup() const;
    one::LookupDescriptor PriorityLookup() const;
    one::LookupDescriptor TagLookup() const;
    one::LookupDescriptor KindLookup() const;

    // Đổi entity_uid trong lịch sử thành tên dễ đọc.
    std::function<std::wstring(const one::ChangeEntry&)> HistoryDescriber();

private:
    void CheckWritable(int64_t planId);
    void ValidateItem(const PlanItem& item, const Catalog& cat);
    void SyncReminders(const PlanItem& item, StatusCategory category, bool planActive);
    std::vector<int> LeadDays();
    void Publish(const char* topic, const PlanItem& item);
    void PublishPlan(const char* topic, const Plan& plan);
    std::wstring ParentTitle(std::optional<int64_t> parentId);

    one::ICoreServices& core_;
    PlannerRepository   repo_;
};

} // namespace planner
