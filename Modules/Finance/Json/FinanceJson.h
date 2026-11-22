#pragma once
// Nhập / xuất dữ liệu Tài chính dạng JSON (khớp seed/finance.json; mô tả: docs/ARCHITECTURE.md mục 7.3).

#include "Core/Sdk/Json.h"
#include "Core/Sdk/DataPort.h"

namespace finance {

class FinanceService;

void      ImportFinanceJson(FinanceService& service, const one::Json& data, const one::ImportOptions& options,
                            one::ImportReport& report);
one::Json ExportFinanceJson(FinanceService& service, const one::ExportOptions& options);

} // namespace finance
