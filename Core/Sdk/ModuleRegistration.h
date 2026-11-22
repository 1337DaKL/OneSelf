#pragma once
// Đăng ký module tích hợp sẵn (biên dịch cùng exe) bằng MỘT dòng trong file .cpp của module:
//
//     ONE_REGISTER_MODULE(NotesModule)
//
// Plugin DLL không dùng macro này mà export OneSelf_CreateModule() (xem tài liệu kiến trúc mục 11).

#include <memory>
#include "IModule.h"

namespace one::detail {

using ModuleFactoryFn = std::unique_ptr<IModule> (*)();

// Cài đặt trong Core/Registry/ModuleRegistry.cpp.
void RegisterModuleFactory(ModuleFactoryFn factory);

struct ModuleRegistrar {
    explicit ModuleRegistrar(ModuleFactoryFn factory) { RegisterModuleFactory(factory); }
};

} // namespace one::detail

#define ONE_DETAIL_CONCAT2(a, b) a##b
#define ONE_DETAIL_CONCAT(a, b) ONE_DETAIL_CONCAT2(a, b)

// Dùng được cả với tên có namespace: ONE_REGISTER_MODULE(planner::PlannerModule)
#define ONE_REGISTER_MODULE(ModuleClass)                                                   \
    static ::one::detail::ModuleRegistrar ONE_DETAIL_CONCAT(s_oneModuleRegistrar_, __COUNTER__)( \
        []() -> std::unique_ptr<::one::IModule> { return std::make_unique<ModuleClass>(); });
