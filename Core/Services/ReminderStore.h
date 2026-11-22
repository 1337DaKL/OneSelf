#pragma once
// Lưu nhắc nhở của module vào core_reminders. Bộ hẹn giờ bắn nhắc nhở được thêm ở Bước 6.

#include <string>
#include "Core/Sdk/IDatabase.h"
#include "Core/Sdk/IReminderService.h"

namespace one {

class ReminderStore {
public:
    explicit ReminderStore(IDatabase& db) : db_(db) {}
    void Upsert(const std::wstring& moduleId, const ReminderSpec& spec);
    void Remove(const std::wstring& moduleId, std::wstring_view refKey);
    void RemoveByPrefix(const std::wstring& moduleId, std::wstring_view prefix);
private:
    IDatabase& db_;
};

class ScopedReminders final : public IReminderService {
public:
    ScopedReminders(ReminderStore& store, std::wstring moduleId) : store_(store), module_(std::move(moduleId)) {}
    void Upsert(const ReminderSpec& spec) override { store_.Upsert(module_, spec); }
    void Remove(std::wstring_view refKey) override { store_.Remove(module_, refKey); }
    void RemoveByPrefix(std::wstring_view prefix) override { store_.RemoveByPrefix(module_, prefix); }
private:
    ReminderStore& store_;
    std::wstring   module_;
};

} // namespace one
