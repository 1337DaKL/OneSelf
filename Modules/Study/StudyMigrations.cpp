// Migration của module Học tập. CHỈ THÊM migration mới, không sửa migration đã phát hành.
#include "pch.h"
#include "Modules/Study/StudyMigrations.h"

namespace study {

std::vector<one::Migration> Migrations()
{
    return {
        { 1, L"Bảng học tập: môn học, nhật ký học, kỳ thi, kỹ năng, lần thi, điểm", R"SQL(
            CREATE TABLE study_subjects (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, color INTEGER,
                daily_goal_minutes INTEGER,
                archived INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
            );

            CREATE TABLE study_sessions (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                session_date TEXT NOT NULL,
                subject_id INTEGER NOT NULL REFERENCES study_subjects(id),
                minutes INTEGER NOT NULL CHECK (minutes > 0),
                note TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
            );
            CREATE INDEX ix_study_sessions_date ON study_sessions(session_date);

            CREATE TABLE study_exams (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL,
                subject_id INTEGER REFERENCES study_subjects(id) ON DELETE SET NULL,
                total_mode TEXT NOT NULL CHECK (total_mode IN ('sum','average','ielts_band','manual')),
                total_min REAL NOT NULL, total_max REAL NOT NULL, total_step REAL NOT NULL,
                target_total REAL, target_date TEXT,
                description TEXT, archived INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
            );
            CREATE TABLE study_exam_skills (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                exam_id INTEGER NOT NULL REFERENCES study_exams(id) ON DELETE CASCADE,
                name TEXT NOT NULL,
                score_min REAL NOT NULL, score_max REAL NOT NULL, score_step REAL NOT NULL,
                target_score REAL, sort_order INTEGER NOT NULL
            );
            CREATE TABLE study_attempts (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                exam_id INTEGER NOT NULL REFERENCES study_exams(id) ON DELETE CASCADE,
                attempt_date TEXT NOT NULL,
                kind TEXT NOT NULL CHECK (kind IN ('mock','official')),
                total_override REAL,
                source TEXT, note TEXT, created_at TEXT NOT NULL
            );
            CREATE INDEX ix_study_attempts_exam ON study_attempts(exam_id, attempt_date);
            CREATE TABLE study_attempt_scores (
                attempt_id INTEGER NOT NULL REFERENCES study_attempts(id) ON DELETE CASCADE,
                skill_id   INTEGER NOT NULL REFERENCES study_exam_skills(id) ON DELETE CASCADE,
                score REAL NOT NULL,
                PRIMARY KEY (attempt_id, skill_id)
            );
        )SQL", nullptr },
        { 2, L"Nhật ký học tính bằng giây (đổi cột minutes -> seconds, nhân dữ liệu cũ với 60)", R"SQL(
            ALTER TABLE study_sessions RENAME COLUMN minutes TO seconds;
            UPDATE study_sessions SET seconds = seconds * 60;
        )SQL", nullptr },
        { 3, L"Nhật ký học: thêm giờ bắt đầu (phút từ 0h) để thống kê học vào khung giờ nào", R"SQL(
            ALTER TABLE study_sessions ADD COLUMN start_minute INTEGER CHECK (start_minute IS NULL OR (start_minute >= 0 AND start_minute < 1440));
        )SQL", nullptr },
    };
}

} // namespace study
