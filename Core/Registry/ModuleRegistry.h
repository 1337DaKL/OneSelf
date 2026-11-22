#pragma once

#include <memory>
#include <string>
#include <vector>
#include "Core/Sdk/IModule.h"
#include "Core/Sdk/ModuleRegistration.h"

namespace one {

class ModuleContext;
class ILogger;

// Trạng thái của một module trong phiên chạy.
struct ModuleEntry {
    ModuleEntry();
    ~ModuleEntry();   // hủy theo thứ tự: subscription -> module -> context

    std::unique_ptr<IModule>       module;
    std::wstring                   id;
    std::wstring                   displayName;
    std::wstring                   source = L"builtin";
    int                            resourceBase = 0;
    int                            order = 100;
    bool                           enabled = true;    // người dùng bật trong Cài đặt
    bool                           active = false;    // đã Initialize thành công
    bool                           failed = false;    // lỗi khi đăng ký / migration / Initialize
    std::wstring                   error;
    HICON                          icon16 = nullptr;  // thuộc module, lõi không DestroyIcon
    std::unique_ptr<ModuleContext> context;
    std::vector<Subscription>      subscriptions;
};

class ModuleRegistry {
public:
    // Tạo instance từ mọi factory đã đăng ký tĩnh; kiểm tra trùng id / dải resource.
    void CreateBuiltins(ILogger& log);
    void DestroyAll();
    void Sort();   // theo order rồi theo tên

    const std::vector<std::unique_ptr<ModuleEntry>>& Entries() const { return entries_; }
    std::vector<ModuleEntry*> All() const;
    std::vector<ModuleEntry*> Active() const;
    ModuleEntry* Find(std::wstring_view id) const;
    ModuleEntry* FindActive(std::wstring_view id) const;

private:
    std::vector<std::unique_ptr<ModuleEntry>> entries_;
};

} // namespace one
