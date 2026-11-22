// Module Kho mật khẩu: lưu tài khoản/mật khẩu được mã hóa AES-256-GCM bằng khóa sinh từ mật khẩu chủ.
#include "pch.h"
#include "Core/Sdk/ModuleRegistration.h"
#include "Core/Sdk/ResourceIcon.h"
#include "Core/Sdk/Errors.h"
#include "Modules/Vault/VaultRes.h"
#include "Modules/Vault/VaultStore.h"
#include "Modules/Vault/VaultView.h"

namespace vault {

namespace {
// Widget nhỏ: chỉ hiện số mục + trạng thái khóa (không bao giờ hiện nội dung).
class VaultWidget final : public one::IDashboardWidget {
public:
    explicit VaultWidget(VaultStore*& s) : s_(s) {}
    std::wstring Id() const override { return L"status"; }
    std::wstring Title() const override { return L"Kho mật khẩu"; }
    std::vector<std::string> RefreshTopics() const override { return { "vault.*" }; }
    one::WidgetContent Build() override
    {
        one::StatCard c;
        c.accent = RGB(95, 99, 104);
        if (!s_)
            return c;
        if (!s_->IsSetUp()) {
            c.value = L"—";
            c.caption = L"Chưa tạo kho";
            c.delta = L"Mở \"Kho mật khẩu\" để đặt mật khẩu chủ.";
            return c;
        }
        c.value = std::to_wstring(s_->Count()) + L" mục";
        c.caption = s_->IsUnlocked() ? L"🔓 Đang mở" : L"🔒 Đã khóa";
        c.delta = L"Mã hóa AES-256-GCM, tự khóa khi không dùng";
        return c;
    }

private:
    VaultStore*& s_;
};
} // namespace

class VaultModule final : public one::IModule {
public:
    ~VaultModule() override
    {
        for (auto& kv : icons_)
            ::DestroyIcon(kv.second);
    }

    std::wstring GetId() const override { return kModuleId; }
    std::wstring GetDisplayName() const override { return L"Kho mật khẩu"; }
    int GetDefaultOrder() const override { return 60; }
    int GetResourceBase() const override { return 7000; }

    HICON GetIcon(int cx) const override
    {
        auto f = icons_.find(cx);
        if (f != icons_.end())
            return f->second;
        HICON icon = one::LoadIcoResource(AfxGetResourceHandle(), IDI_VAULT, cx);
        icons_[cx] = icon;
        return icon;
    }

    std::vector<one::Migration> GetMigrations() const override
    {
        return {
            { 1, L"Kho mật khẩu (chỉ lưu dữ liệu đã mã hóa)", R"SQL(
                CREATE TABLE vault_meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);
                CREATE TABLE vault_items (
                    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                    blob TEXT NOT NULL,                 -- base64(nonce | AES-256-GCM ciphertext | tag)
                    created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
            )SQL", nullptr },
        };
    }

    void Initialize(one::ICoreServices* core) override
    {
        store_ = std::make_unique<VaultStore>(*core);
        raw_ = store_.get();
    }

    void Shutdown() override
    {
        if (store_)
            store_->Lock();
        raw_ = nullptr;
        store_.reset();
    }

    std::unique_ptr<one::IModuleView> CreateView(CWnd* parent, const one::ViewRequest&) override
    {
        if (!store_)
            throw one::Error(L"Module Kho mật khẩu chưa sẵn sàng");
        auto view = std::make_unique<CVaultView>(*store_);
        if (!view->CreateView(parent))
            throw one::Error(L"Không tạo được màn hình Kho mật khẩu");
        return view;
    }

    std::vector<std::unique_ptr<one::IDashboardWidget>> GetDashboardWidgets() override
    {
        std::vector<std::unique_ptr<one::IDashboardWidget>> w;
        w.push_back(std::make_unique<VaultWidget>(raw_));
        return w;
    }

    // Nhập/xuất luôn ở dạng đã mã hóa: file JSON và bản đồng bộ đám mây không chứa mật khẩu dạng chữ.
    void ImportJson(const one::Json& data, const one::ImportOptions& options, one::ImportReport& report) override
    {
        if (!store_)
            throw one::Error(L"Module Kho mật khẩu chưa sẵn sàng");
        store_->ImportEncrypted(data, options, report);
    }

    one::Json ExportJson(const one::ExportOptions&) override
    {
        if (!store_)
            throw one::Error(L"Module Kho mật khẩu chưa sẵn sàng");
        return store_->ExportEncrypted();
    }

    std::vector<std::string> GetSubscribedTopics() const override { return { "core.app.closing" }; }
    void OnEvent(const one::Event& e) override
    {
        if (store_ && e.topic == "core.app.closing")
            store_->Lock();
    }

private:
    std::unique_ptr<VaultStore>  store_;
    VaultStore*                  raw_ = nullptr;
    mutable std::map<int, HICON> icons_;
};

} // namespace vault

ONE_REGISTER_MODULE(vault::VaultModule)
