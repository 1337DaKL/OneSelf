#pragma once
// Dịch vụ giao diện lõi cung cấp cho module.
// (Bước 6 sẽ thêm: ExportCsv.)

#include <functional>
#include <string>
#include <string_view>
#include "ViewTypes.h"
#include "Lookup.h"
#include "IChangeLog.h"
#include "IChartView.h"
#include <memory>

class CWnd;

namespace one {

class IUiServices {
public:
    virtual ~IUiServices() = default;
    virtual void OpenView(std::wstring_view moduleId, const ViewRequest& request = {}) = 0;
    virtual void RefreshNav() = 0;                       // gọi khi nút con của module thay đổi
    virtual void SetStatusText(std::wstring_view text) = 0;
    // Chạy fn; nếu có ngoại lệ: ghi log + hộp thoại lỗi "Không thể <actionName>: ...". Trả false nếu lỗi.
    virtual bool RunGuarded(std::wstring_view actionName, const std::function<void()>& fn) = 0;
    virtual void ShowError(std::wstring_view actionName, std::wstring_view message) = 0;
    virtual CWnd* MainWindow() = 0;

    // Hộp thoại sửa danh mục dùng chung. Trả true nếu có thay đổi.
    virtual bool EditLookup(const LookupDescriptor& descriptor) = 0;

    // Hộp thoại xem lịch sử thay đổi. describeEntity (tùy chọn) đổi entity_uid thành tên dễ đọc.
    virtual void ShowHistory(const std::wstring& title, const ChangeQuery& query,
                             std::function<std::wstring(const ChangeEntry&)> describeEntity = {}) = 0;

    // Biểu đồ dùng chung (line/bar/step/area, đường mục tiêu, mốc dọc, tooltip). Module sở hữu đối tượng trả về.
    virtual std::unique_ptr<IChartView> CreateChart(CWnd* parent, UINT id) = 0;
};

} // namespace one
