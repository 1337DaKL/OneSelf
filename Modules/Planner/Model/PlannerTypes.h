#pragma once
// Kiểu dữ liệu của module Kế hoạch (không phụ thuộc MFC).

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/Date.h"
#include "Core/Sdk/Color.h"

namespace planner {

using one::Date;
using one::DatePrecision;

inline constexpr wchar_t kModuleId[] = L"planner";

enum class StatusCategory { Todo, Doing, Done, Deferred, Cancelled };

struct Status {
    int64_t        id = 0;
    std::wstring   uid, name;
    int64_t        color = 0x9AA0A6;     // 0xRRGGBB
    StatusCategory category = StatusCategory::Todo;
    bool           isDefault = false;
};

struct Priority {
    int64_t      id = 0;
    std::wstring uid, name;
    int          level = 0;
    int64_t      color = 0x9AA0A6;
};

struct Tag {
    int64_t      id = 0;
    std::wstring uid, name;
    int64_t      color = 0x9AA0A6;
};

struct ItemKind {
    int64_t      id = 0;
    std::wstring uid, name;
    bool         allowChildren = true;
    bool         isPoint = false;          // mốc: chỉ có ngày hạn
    bool         countsProgress = true;
};

// Ngày kèm độ chính xác. Ngày lưu là ngày đầu kỳ (bắt đầu) hoặc cuối kỳ (hạn).
struct DateValue {
    std::optional<Date> date;
    DatePrecision       precision = DatePrecision::Day;

    bool operator==(const DateValue& o) const { return date == o.date && (!date || precision == o.precision); }
    bool operator!=(const DateValue& o) const { return !(*this == o); }
};

struct Plan {
    int64_t                id = 0;
    std::wstring           uid, title, description;
    DateValue              start, end;
    bool                   archived = false;
    int                    version = 1;
    std::optional<int64_t> previousPlanId;
    std::wstring           archivedAt, archiveNote;
    int64_t                sortOrder = 0;
};

struct ItemLink {
    std::wstring ref;        // "study:exam:toeic"
    std::wstring relation;   // "target" | "related" | "funds"
};

struct PlanItem {
    int64_t                id = 0;
    std::wstring           uid;
    int64_t                planId = 0;
    std::optional<int64_t> parentId;
    int64_t                kindId = 0;
    std::wstring           title, description, criteria;
    DateValue              start, due;
    int64_t                statusId = 0;
    std::optional<int64_t> priorityId;
    double                 weight = 1.0;
    std::optional<int>     progressManual;   // 0..100
    std::wstring           originUid;
    int64_t                sortOrder = 0;
    std::wstring           completedAt, createdAt, updatedAt;
    std::vector<int64_t>   tagIds;
    std::vector<ItemLink>  links;
};

struct Catalog {
    std::vector<Status>   statuses;
    std::vector<Priority> priorities;
    std::vector<Tag>      tags;
    std::vector<ItemKind> kinds;

    template <class T>
    static const T* ById(const std::vector<T>& v, int64_t id)
    {
        for (const auto& x : v)
            if (x.id == id)
                return &x;
        return nullptr;
    }
    const Status*   StatusById(int64_t id) const { return ById(statuses, id); }
    const Priority* PriorityById(int64_t id) const { return ById(priorities, id); }
    const Tag*      TagById(int64_t id) const { return ById(tags, id); }
    const ItemKind* KindById(int64_t id) const { return ById(kinds, id); }

    const Status* DefaultStatus() const
    {
        for (const auto& s : statuses)
            if (s.isDefault)
                return &s;
        return statuses.empty() ? nullptr : &statuses.front();
    }
    const Status* FirstWithCategory(StatusCategory c) const
    {
        for (const auto& s : statuses)
            if (s.category == c)
                return &s;
        return nullptr;
    }
    StatusCategory CategoryOf(int64_t statusId) const
    {
        const Status* s = StatusById(statusId);
        return s ? s->category : StatusCategory::Todo;
    }
};

// Kết quả tính toán cho mỗi mục.
struct ItemStats {
    double progress = 0;      // 0..100
    bool   counted = true;    // false: đã hủy hoặc loại mục không tính tiến độ
    bool   hasProgress = false;   // có con được tính -> % là tổng hợp
    bool   overdue = false;
};

// Toàn bộ dữ liệu một kế hoạch đã nạp + số liệu tính sẵn.
struct PlanData {
    Plan                          plan;
    Catalog                       catalog;
    std::vector<PlanItem>         items;          // theo thứ tự cây (cha trước con, anh em theo sort_order)
    std::map<int64_t, ItemStats>  stats;
    double                        progress = 0;   // % cả kế hoạch
    int                           overdueCount = 0;

    const PlanItem* Find(int64_t id) const
    {
        for (const auto& it : items)
            if (it.id == id)
                return &it;
        return nullptr;
    }
    std::vector<const PlanItem*> ChildrenOf(std::optional<int64_t> parent) const
    {
        std::vector<const PlanItem*> out;
        for (const auto& it : items)
            if (it.parentId == parent)
                out.push_back(&it);
        return out;
    }
};

// ---- Tiện ích ngày theo độ chính xác ----
const char*   PrecisionCode(DatePrecision p);
DatePrecision ParsePrecision(std::string_view code);
std::wstring  PrecisionLabel(DatePrecision p);
// Chuẩn hóa: bắt đầu -> ngày đầu kỳ, hạn -> ngày cuối kỳ.
DateValue     NormalizeStart(DateValue v);
DateValue     NormalizeDue(DateValue v);
// "27/11/2026", "03/2027", "Q1/2027", "2027"
std::wstring  FormatDate(const DateValue& v);
std::wstring  FormatRange(const DateValue& start, const DateValue& due);
// Dời N tháng, giữ ý nghĩa của độ chính xác (hạn tháng vẫn là cuối tháng).
DateValue     ShiftMonths(const DateValue& v, int months, bool isDue);

// Ngày trong JSON: "2027-03-31" (ngày), "2027-03" (tháng), "2027-Q1" (quý), "2027" (năm).
std::optional<DateValue> ParseJsonDate(std::string_view s, bool isDue);
std::string              FormatJsonDate(const DateValue& v);

const char*    CategoryCode(StatusCategory c);
StatusCategory ParseCategory(std::string_view code);

} // namespace planner
