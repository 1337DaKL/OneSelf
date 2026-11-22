// Module Tổng kết: báo cáo theo ngày / tuần / tháng từ dữ liệu của các module khác (chỉ đọc). Không có bảng riêng.
// Toàn bộ module nằm trong thư mục này; lõi chỉ biết nó qua IModule + dòng ONE_REGISTER_MODULE cuối file.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include "Modules/Summary/SummaryRes.h"
#include "Modules/Summary/SummaryService.h"
#include "Modules/Summary/SummaryView.h"

namespace summary {

class SummaryModule final : public one::IModule {
public:
    ~SummaryModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Tổng kết"; }
    int GetDefaultOrder() const override { return 1; }
    int GetResourceBase() const override { return 15000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_SUMMARY, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override { return {}; }

    void Initialize(one::ICoreServices* core) override { svc_ = std::make_unique<SummaryService>(*core); }
    void Shutdown() override { svc_.reset(); }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest& request) override
    {
        if (!svc_)
            throw one::Error(L"Module Tổng kết chưa sẵn sàng");
        auto view = std::make_unique<CSummaryView>(*svc_);
        if (!view->CreateView(parent, request))
            throw one::Error(L"Không tạo được màn hình Tổng kết");
        return view;
    }

    // Module không có dữ liệu riêng: nhập/xuất JSON là rỗng.
    void ImportJson(const one::Json&, const one::ImportOptions&, one::ImportReport&) override {}
    one::Json ExportJson(const one::ExportOptions&) override { return one::Json::object(); }

private:
    std::unique_ptr<SummaryService> svc_;
    mutable std::map<int, HICON>    icons_;
};

} // namespace summary

ONE_REGISTER_MODULE(summary::SummaryModule)   // ← dòng đăng ký duy nhất
