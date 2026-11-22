#pragma once
// Interface mọi module phải cài. Xem ví dụ đầy đủ ở docs/ARCHITECTURE.md mục 10 (module Ghi chú).
//
// Thứ tự lõi gọi:
//   GetId/GetDisplayName/GetIcon/GetResourceBase  (ngay khi tạo)
//   GetMigrations  -> lõi chạy migration còn thiếu
//   Initialize(core)
//   ... CreateView / OnEvent / ImportJson / ExportJson ...
//   Shutdown()     (khi tắt module hoặc thoát app; sau đó Initialize có thể được gọi lại)

#include <memory>
#include <string>
#include <vector>
#include "ICoreServices.h"
#include "IModuleView.h"
#include "Migration.h"
#include "Dashboard.h"
#include "DataPort.h"

class CWnd;
class CPropertyPage;

namespace one {

class IModule {
public:
    virtual ~IModule() = default;

    // ---- Nhận diện
    virtual std::wstring GetId() const = 0;            // "planner": bất biến = tiền tố bảng = khóa JSON
    virtual std::wstring GetDisplayName() const = 0;   // L"Kế hoạch"
    virtual HICON        GetIcon(int cxIcon) const = 0; // module giữ quyền sở hữu icon; lõi chỉ sao chép
    virtual int          GetDefaultOrder() const { return 100; }
    virtual int          GetResourceBase() const = 0;  // dải ID resource riêng: 2000, 3000...

    // ---- Vòng đời
    virtual std::vector<Migration> GetMigrations() const = 0;
    virtual void Initialize(ICoreServices* core) = 0;
    virtual void Shutdown() {}

    // ---- Giao diện
    virtual std::vector<NavNode> GetNavNodes() { return {}; }
    virtual std::unique_ptr<IModuleView> CreateView(CWnd* parent, const ViewRequest& request) = 0;
    virtual std::vector<std::unique_ptr<IDashboardWidget>> GetDashboardWidgets() { return {}; }
    virtual std::unique_ptr<CPropertyPage> GetSettingsPage() { return nullptr; }

    // ---- Dữ liệu
    virtual void ImportJson(const Json& data, const ImportOptions& options, ImportReport& report) = 0;
    virtual Json ExportJson(const ExportOptions& options) = 0;
    virtual IEntityProvider* GetEntityProvider() { return nullptr; }

    // ---- Sự kiện & nhắc nhở
    virtual std::vector<std::string> GetSubscribedTopics() const { return {}; }
    virtual void OnEvent(const Event& e) { (void)e; }
    // Lõi hỏi ngay trước khi bắn nhắc nhở; trả false để bỏ qua (ví dụ đã học hôm nay rồi).
    virtual bool OnReminderDue(const ReminderInfo& reminder, std::wstring& messageInOut)
    {
        (void)reminder; (void)messageInOut;
        return true;
    }
};

} // namespace one
