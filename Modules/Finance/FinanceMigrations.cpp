// Migration của module Tài chính. CHỈ THÊM migration mới, không sửa migration đã phát hành.
#include "pch.h"
#include "Modules/Finance/FinanceMigrations.h"

namespace finance {

std::vector<one::Migration> Migrations()
{
    return {
        { 1, L"Bảng tài chính: quỹ, thu nhập, ngân sách, giao dịch, tích lũy, chi lớn dự kiến", R"SQL(
            CREATE TABLE fin_funds (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL,
                kind TEXT NOT NULL DEFAULT 'saving' CHECK (kind IN ('wallet','saving')),
                color INTEGER, target_amount INTEGER,
                opening_balance INTEGER NOT NULL DEFAULT 0,
                opening_date TEXT NOT NULL DEFAULT (date('now','localtime')),
                archived INTEGER NOT NULL DEFAULT 0,
                sort_order INTEGER NOT NULL
            );

            CREATE TABLE fin_income_sources (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL,
                kind TEXT NOT NULL DEFAULT 'salary' CHECK (kind IN ('salary','bonus','freelance','other')),
                default_fund_id INTEGER NOT NULL REFERENCES fin_funds(id),
                active INTEGER NOT NULL DEFAULT 1,
                sort_order INTEGER NOT NULL
            );
            CREATE TABLE fin_income_rates (
                id INTEGER PRIMARY KEY,
                source_id INTEGER NOT NULL REFERENCES fin_income_sources(id) ON DELETE CASCADE,
                amount INTEGER NOT NULL CHECK (amount >= 0),
                effective_from TEXT NOT NULL, note TEXT,
                UNIQUE (source_id, effective_from)
            );

            CREATE TABLE fin_budget_items (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, color INTEGER,
                active INTEGER NOT NULL DEFAULT 1, sort_order INTEGER NOT NULL
            );
            CREATE TABLE fin_budget_amounts (
                id INTEGER PRIMARY KEY,
                budget_item_id INTEGER NOT NULL REFERENCES fin_budget_items(id) ON DELETE CASCADE,
                amount INTEGER NOT NULL CHECK (amount >= 0),
                effective_from TEXT NOT NULL,
                UNIQUE (budget_item_id, effective_from)
            );
            CREATE TABLE fin_budget_allocations (
                id INTEGER PRIMARY KEY,
                budget_item_id INTEGER NOT NULL REFERENCES fin_budget_items(id) ON DELETE CASCADE,
                fund_id INTEGER NOT NULL REFERENCES fin_funds(id),
                mode TEXT NOT NULL CHECK (mode IN ('fixed','percent','remainder')),
                value INTEGER NOT NULL DEFAULT 0,
                sort_order INTEGER NOT NULL
            );

            CREATE TABLE fin_transactions (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                txn_date TEXT NOT NULL,
                kind TEXT NOT NULL CHECK (kind IN ('income','expense','transfer')),
                amount INTEGER NOT NULL CHECK (amount > 0),
                from_fund_id INTEGER REFERENCES fin_funds(id),
                to_fund_id   INTEGER REFERENCES fin_funds(id),
                budget_item_id   INTEGER REFERENCES fin_budget_items(id),
                income_source_id INTEGER REFERENCES fin_income_sources(id),
                description TEXT, batch_uid TEXT,
                created_at TEXT NOT NULL, updated_at TEXT NOT NULL,
                CHECK ( (kind = 'income'   AND to_fund_id IS NOT NULL AND from_fund_id IS NULL)
                     OR (kind = 'expense'  AND from_fund_id IS NOT NULL AND to_fund_id IS NULL)
                     OR (kind = 'transfer' AND from_fund_id IS NOT NULL AND to_fund_id IS NOT NULL
                                           AND from_fund_id <> to_fund_id) )
            );
            CREATE INDEX ix_fin_txn_date   ON fin_transactions(txn_date);
            CREATE INDEX ix_fin_txn_from   ON fin_transactions(from_fund_id);
            CREATE INDEX ix_fin_txn_to     ON fin_transactions(to_fund_id);
            CREATE INDEX ix_fin_txn_budget ON fin_transactions(budget_item_id);

            CREATE TABLE fin_salary_splits (
                id INTEGER PRIMARY KEY,
                period TEXT NOT NULL,
                income_source_id INTEGER NOT NULL REFERENCES fin_income_sources(id) ON DELETE CASCADE,
                income_amount INTEGER NOT NULL, batch_uid TEXT NOT NULL, executed_at TEXT NOT NULL,
                UNIQUE (period, income_source_id)
            );

            CREATE TABLE fin_savings_plans (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                name TEXT NOT NULL, color INTEGER,
                scope TEXT NOT NULL DEFAULT 'all_saving' CHECK (scope IN ('fund','all_saving','all')),
                fund_id INTEGER REFERENCES fin_funds(id),
                sort_order INTEGER NOT NULL
            );
            CREATE TABLE fin_savings_plan_points (
                id INTEGER PRIMARY KEY,
                plan_id INTEGER NOT NULL REFERENCES fin_savings_plans(id) ON DELETE CASCADE,
                point_date TEXT NOT NULL, target_amount INTEGER NOT NULL,
                UNIQUE (plan_id, point_date)
            );

            CREATE TABLE fin_planned_expenses (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                title TEXT NOT NULL,
                estimated_amount INTEGER, max_amount INTEGER,
                due_date TEXT, due_precision TEXT NOT NULL DEFAULT 'day' CHECK (due_precision IN ('day','month')),
                fund_id INTEGER REFERENCES fin_funds(id),
                status TEXT NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','done','cancelled')),
                linked_ref TEXT,
                transaction_id INTEGER REFERENCES fin_transactions(id) ON DELETE SET NULL,
                note TEXT, sort_order INTEGER NOT NULL
            );

            -- Số dư hiện tại của mỗi quỹ = số dư đầu + tiền vào - tiền ra.
            CREATE VIEW fin_v_fund_balances AS
            SELECT f.id, f.uid, f.name, f.kind, f.target_amount,
                   f.opening_balance
                 + COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.to_fund_id   = f.id), 0)
                 - COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.from_fund_id = f.id), 0) AS balance
            FROM fin_funds f;
        )SQL", nullptr },
        { 2, L"Sổ tiết kiệm: nơi gửi, kỳ hạn, lãi suất, tất toán", R"SQL(
            CREATE TABLE fin_deposits (
                id              INTEGER PRIMARY KEY,
                uid             TEXT NOT NULL UNIQUE,
                name            TEXT NOT NULL,
                place           TEXT,
                kind            TEXT NOT NULL DEFAULT 'term' CHECK (kind IN ('term','flexible')),
                principal       INTEGER NOT NULL CHECK (principal > 0),
                rate            REAL NOT NULL DEFAULT 0,          -- %/năm
                term_months     INTEGER NOT NULL DEFAULT 0,
                start_date      TEXT NOT NULL,
                interest_mode   TEXT NOT NULL DEFAULT 'maturity' CHECK (interest_mode IN ('maturity','monthly')),
                rollover        INTEGER NOT NULL DEFAULT 0,
                fund_id         INTEGER REFERENCES fin_funds(id) ON DELETE SET NULL,
                closed          INTEGER NOT NULL DEFAULT 0,
                closed_date     TEXT,
                actual_interest INTEGER NOT NULL DEFAULT 0,
                note            TEXT,
                created_at      TEXT NOT NULL,
                updated_at      TEXT NOT NULL
            );
        )SQL", nullptr },
    };
}

} // namespace finance
