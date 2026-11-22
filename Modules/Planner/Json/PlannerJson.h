#pragma once
// Nhập / xuất dữ liệu module Kế hoạch dạng JSON (định dạng: docs/ARCHITECTURE.md mục 7.2).

#include "Core/Sdk/Json.h"
#include "Core/Sdk/DataPort.h"

namespace planner {

class PlannerService;

// Chạy bên trong transaction của lõi. Mọi lỗi ghi vào report (kèm đường dẫn JSON);
// lõi sẽ rollback toàn bộ nếu report có lỗi.
void ImportPlannerJson(PlannerService& service, const one::Json& data, const one::ImportOptions& options,
                       one::ImportReport& report);

one::Json ExportPlannerJson(PlannerService& service, const one::ExportOptions& options);

} // namespace planner
