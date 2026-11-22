#pragma once
// Nhập / xuất dữ liệu Học tập dạng JSON (khớp seed/study.json; mô tả: docs/ARCHITECTURE.md mục 7.4).

#include "Core/Sdk/Json.h"
#include "Core/Sdk/DataPort.h"

namespace study {

class StudyService;

void      ImportStudyJson(StudyService& service, const one::Json& data, const one::ImportOptions& options,
                          one::ImportReport& report);
one::Json ExportStudyJson(StudyService& service, const one::ExportOptions& options);

} // namespace study
