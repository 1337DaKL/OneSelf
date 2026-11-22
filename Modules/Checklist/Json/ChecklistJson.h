#pragma once
// Nhập / xuất dữ liệu Checklist dạng JSON (khớp seed/checklist.json).
//
// data = {
//   "items":  [ { "id", "title", "note"?, "repeat": "daily|weekly|once", "days"?: ["T2","T4",...],
//                 "date"?: "YYYY-MM-DD" (once), "due"?: "HH:MM", "active"?: bool, "start"?: "YYYY-MM-DD" } ],
//   "checks": [ { "item": "<id>", "date": "YYYY-MM-DD", "at"?: "YYYY-MM-DDTHH:MM:SS" } ]
// }

#include "Core/Sdk/Json.h"
#include "Core/Sdk/DataPort.h"

namespace checklist {

class ChecklistService;

void      ImportChecklistJson(ChecklistService& service, const one::Json& data, const one::ImportOptions& options,
                              one::ImportReport& report);
one::Json ExportChecklistJson(ChecklistService& service, const one::ExportOptions& options);

} // namespace checklist
