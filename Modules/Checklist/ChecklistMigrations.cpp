// Migration của module Checklist. CHỈ THÊM migration mới, không sửa migration đã phát hành.
#include "pch.h"
#include "Modules/Checklist/ChecklistMigrations.h"

namespace checklist {

std::vector<one::Migration> Migrations()
{
    return {
        { 1, L"Bảng checklist: việc lặp lại + dấu hoàn thành theo ngày", R"SQL(
            CREATE TABLE checklist_items (
                id          INTEGER PRIMARY KEY,
                uid         TEXT NOT NULL UNIQUE,
                title       TEXT NOT NULL,
                note        TEXT,
                repeat      TEXT NOT NULL DEFAULT 'daily' CHECK (repeat IN ('daily','weekly','once')),
                weekdays    INTEGER NOT NULL DEFAULT 127,      -- bit0 = Thứ Hai ... bit6 = Chủ nhật
                once_date   TEXT,                              -- repeat = 'once'
                due_minute  INTEGER CHECK (due_minute IS NULL OR (due_minute >= 0 AND due_minute < 1440)),
                active      INTEGER NOT NULL DEFAULT 1,
                start_date  TEXT NOT NULL,                     -- không tính vào thống kê trước ngày này
                sort_order  INTEGER NOT NULL,
                created_at  TEXT NOT NULL,
                updated_at  TEXT NOT NULL
            );

            CREATE TABLE checklist_checks (
                item_id     INTEGER NOT NULL REFERENCES checklist_items(id) ON DELETE CASCADE,
                check_date  TEXT NOT NULL,
                checked_at  TEXT NOT NULL,
                PRIMARY KEY (item_id, check_date)
            );
            CREATE INDEX ix_checklist_checks_date ON checklist_checks(check_date);
        )SQL", nullptr },
    };
}

} // namespace checklist
