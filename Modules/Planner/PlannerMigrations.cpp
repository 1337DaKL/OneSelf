// Migration của module Kế hoạch. CHỈ THÊM migration mới, không sửa migration đã phát hành.
#include "pch.h"
#include "Modules/Planner/PlannerMigrations.h"

namespace planner {

std::vector<one::Migration> Migrations()
{
    return {
        { 1, L"Bảng kế hoạch: danh mục, kế hoạch, mục, nhãn, liên kết", R"SQL(
            CREATE TABLE plan_statuses (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, color INTEGER,
                category TEXT NOT NULL CHECK (category IN ('todo','doing','done','deferred','cancelled')),
                is_default INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
            );
            CREATE TABLE plan_priorities (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, level INTEGER NOT NULL DEFAULT 0, color INTEGER,
                sort_order INTEGER NOT NULL
            );
            CREATE TABLE plan_tags (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, color INTEGER, sort_order INTEGER NOT NULL
            );
            CREATE TABLE plan_item_kinds (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, icon INTEGER,
                allow_children  INTEGER NOT NULL DEFAULT 1,
                is_point        INTEGER NOT NULL DEFAULT 0,
                counts_progress INTEGER NOT NULL DEFAULT 1,
                sort_order INTEGER NOT NULL
            );

            CREATE TABLE plan_plans (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                title TEXT NOT NULL, description TEXT,
                start_date TEXT, start_precision TEXT NOT NULL DEFAULT 'day',
                end_date   TEXT, end_precision   TEXT NOT NULL DEFAULT 'day',
                state TEXT NOT NULL DEFAULT 'active' CHECK (state IN ('active','archived')),
                version_no INTEGER NOT NULL DEFAULT 1,
                previous_plan_id INTEGER REFERENCES plan_plans(id) ON DELETE SET NULL,
                archived_at TEXT, archive_note TEXT,
                sort_order INTEGER NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
            );

            CREATE TABLE plan_items (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                plan_id   INTEGER NOT NULL REFERENCES plan_plans(id) ON DELETE CASCADE,
                parent_id INTEGER REFERENCES plan_items(id) ON DELETE CASCADE,
                kind_id   INTEGER NOT NULL REFERENCES plan_item_kinds(id),
                title TEXT NOT NULL, description TEXT, criteria TEXT,
                start_date TEXT, start_precision TEXT NOT NULL DEFAULT 'day',
                due_date   TEXT, due_precision   TEXT NOT NULL DEFAULT 'day',
                status_id   INTEGER NOT NULL REFERENCES plan_statuses(id),
                priority_id INTEGER REFERENCES plan_priorities(id),
                weight REAL NOT NULL DEFAULT 1,
                progress_manual INTEGER CHECK (progress_manual BETWEEN 0 AND 100),
                origin_uid TEXT,
                sort_order INTEGER NOT NULL,
                completed_at TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
            );
            CREATE INDEX ix_plan_items_tree   ON plan_items(plan_id, parent_id, sort_order);
            CREATE INDEX ix_plan_items_due    ON plan_items(due_date);
            CREATE INDEX ix_plan_items_origin ON plan_items(origin_uid);

            CREATE TABLE plan_item_tags (
                item_id INTEGER NOT NULL REFERENCES plan_items(id) ON DELETE CASCADE,
                tag_id  INTEGER NOT NULL REFERENCES plan_tags(id)  ON DELETE CASCADE,
                PRIMARY KEY (item_id, tag_id)
            );

            CREATE TABLE plan_item_links (
                id INTEGER PRIMARY KEY,
                item_id INTEGER NOT NULL REFERENCES plan_items(id) ON DELETE CASCADE,
                ref TEXT NOT NULL,
                relation TEXT NOT NULL DEFAULT 'related'
            );
            CREATE INDEX ix_plan_item_links_item ON plan_item_links(item_id);

            -- Danh mục mặc định chung (không phải dữ liệu cá nhân); sửa/xóa được trong app,
            -- và uid trùng với seed JSON nên nạp seed sẽ cập nhật đúng các dòng này.
            INSERT INTO plan_statuses(uid, name, color, category, is_default, sort_order) VALUES
                ('todo',      'Chưa làm', 10133670, 'todo',      1, 1),
                ('doing',     'Đang làm', 1733608,  'doing',     0, 2),
                ('done',      'Xong',     1605688,  'done',      0, 3),
                ('deferred',  'Hoãn',     16362240, 'deferred',  0, 4),
                ('cancelled', 'Hủy',      14233637, 'cancelled', 0, 5);
            INSERT INTO plan_priorities(uid, name, level, color, sort_order) VALUES
                ('high',   'Cao',         3, 14233637, 1),
                ('normal', 'Bình thường', 2, 1733608,  2),
                ('low',    'Thấp',        1, 10133670, 3);
            INSERT INTO plan_item_kinds(uid, name, allow_children, is_point, counts_progress, sort_order) VALUES
                ('phase',        'Giai đoạn',       1, 0, 1, 1),
                ('goal',         'Mục tiêu',        1, 0, 1, 2),
                ('task',         'Task',            1, 0, 1, 3),
                ('milestone',    'Mốc',             0, 1, 1, 4),
                ('track',        'Lộ trình',        1, 0, 0, 5),
                ('career_stage', 'Chặng sự nghiệp', 1, 0, 0, 6);
        )SQL", nullptr },
    };
}

} // namespace planner
