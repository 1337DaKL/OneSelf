#include "pch.h"
#include "Core/Data/SqliteDatabase.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <sqlite/sqlite3.h>

namespace one {

namespace {

[[noreturn]] void ThrowDb(sqlite3* db, int rc, std::string_view context)
{
    std::string msg(context);
    msg += ": ";
    msg += db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    throw DbError(msg, db ? sqlite3_extended_errcode(db) : rc);
}

class SqliteStatement final : public IStatement {
public:
    SqliteStatement(sqlite3* db, sqlite3_stmt* st, std::string sql)
        : db_(db), st_(st), sql_(std::move(sql)) {}
    ~SqliteStatement() override { sqlite3_finalize(st_); }

    using IStatement::Bind;

    IStatement& Bind(int idx, std::nullptr_t) override
    {
        Check(sqlite3_bind_null(st_, idx), "bind null");
        return *this;
    }
    IStatement& Bind(int idx, int64_t v) override
    {
        Check(sqlite3_bind_int64(st_, idx, v), "bind int");
        return *this;
    }
    IStatement& Bind(int idx, double v) override
    {
        Check(sqlite3_bind_double(st_, idx, v), "bind double");
        return *this;
    }
    IStatement& Bind(int idx, std::wstring_view v) override
    {
        return BindUtf8(idx, ToUtf8(v));
    }
    IStatement& BindUtf8(int idx, std::string_view v) override
    {
        Check(sqlite3_bind_text(st_, idx, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT), "bind text");
        return *this;
    }

    bool Step() override
    {
        const int rc = sqlite3_step(st_);
        if (rc == SQLITE_ROW)
            return true;
        if (rc == SQLITE_DONE)
            return false;
        ThrowDb(db_, rc, "Lỗi thực thi SQL [" + sql_ + "]");
    }

    void Reset() override
    {
        sqlite3_reset(st_);
        sqlite3_clear_bindings(st_);
    }

    bool IsNull(int col) const override { return sqlite3_column_type(st_, col) == SQLITE_NULL; }
    int64_t GetInt64(int col) const override { return sqlite3_column_int64(st_, col); }
    double GetDouble(int col) const override { return sqlite3_column_double(st_, col); }
    std::wstring GetText(int col) const override { return FromUtf8(GetUtf8(col)); }
    std::string GetUtf8(int col) const override
    {
        const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(st_, col));
        if (!p)
            return {};
        return std::string(p, static_cast<size_t>(sqlite3_column_bytes(st_, col)));
    }

private:
    void Check(int rc, const char* what) const
    {
        if (rc != SQLITE_OK)
            ThrowDb(db_, rc, std::string(what) + " [" + sql_ + "]");
    }

    sqlite3*      db_;
    sqlite3_stmt* st_;
    std::string   sql_;
};

} // namespace

SqliteDatabase::~SqliteDatabase()
{
    Close();
}

void SqliteDatabase::Open(const std::wstring& path)
{
    Close();
    sqlite3* db = nullptr;
    const int rc = sqlite3_open_v2(ToUtf8(path).c_str(), &db,
                                   SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
        std::string msg = "Không mở được CSDL: ";
        msg += db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
        if (db)
            sqlite3_close_v2(db);
        throw DbError(msg, rc);
    }
    db_ = db;
    path_ = path;
    depth_ = 0;
    sqlite3_extended_result_codes(db_, 1);
    Exec("PRAGMA journal_mode=WAL;"
         "PRAGMA synchronous=NORMAL;"
         "PRAGMA foreign_keys=ON;"
         "PRAGMA busy_timeout=3000;");
}

void SqliteDatabase::Close()
{
    if (!db_)
        return;
    if (depth_ > 0 && !sqlite3_get_autocommit(db_))
        sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    depth_ = 0;
    sqlite3_close_v2(db_);
    db_ = nullptr;
}

void SqliteDatabase::EnsureOpen() const
{
    if (!db_)
        throw DbError("CSDL chưa được mở", 0);
}

bool SqliteDatabase::TableExists(std::string_view name)
{
    auto st = Prepare("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?1");
    st->BindUtf8(1, name);
    return st->Step();
}

void SqliteDatabase::BackupTo(const std::wstring& destPath)
{
    EnsureOpen();
    sqlite3* dest = nullptr;
    int rc = sqlite3_open_v2(ToUtf8(destPath).c_str(), &dest,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (rc != SQLITE_OK) {
        std::string msg = "Không tạo được file sao lưu: ";
        msg += dest ? sqlite3_errmsg(dest) : sqlite3_errstr(rc);
        if (dest)
            sqlite3_close_v2(dest);
        throw DbError(msg, rc);
    }
    sqlite3_backup* bk = sqlite3_backup_init(dest, "main", db_, "main");
    if (!bk) {
        std::string msg = std::string("Không khởi tạo được sao lưu: ") + sqlite3_errmsg(dest);
        const int code = sqlite3_errcode(dest);
        sqlite3_close_v2(dest);
        throw DbError(msg, code);
    }
    sqlite3_backup_step(bk, -1);
    sqlite3_backup_finish(bk);
    rc = sqlite3_errcode(dest);
    std::string err = rc == SQLITE_OK ? std::string() : std::string(sqlite3_errmsg(dest));
    sqlite3_close_v2(dest);
    if (rc != SQLITE_OK)
        throw DbError("Sao lưu thất bại: " + err, rc);
}

std::unique_ptr<IStatement> SqliteDatabase::Prepare(std::string_view sqlUtf8)
{
    EnsureOpen();
    sqlite3_stmt* st = nullptr;
    const int rc = sqlite3_prepare_v2(db_, sqlUtf8.data(), static_cast<int>(sqlUtf8.size()), &st, nullptr);
    if (rc != SQLITE_OK)
        ThrowDb(db_, rc, "Lỗi chuẩn bị SQL [" + std::string(sqlUtf8) + "]");
    if (!st)
        throw DbError("Câu SQL rỗng", 0);
    return std::make_unique<SqliteStatement>(db_, st, std::string(sqlUtf8));
}

void SqliteDatabase::Exec(std::string_view sqlUtf8)
{
    EnsureOpen();
    const std::string sql(sqlUtf8);
    char* err = nullptr;
    const int rc = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        std::string msg = "Lỗi thực thi SQL: ";
        msg += err ? err : sqlite3_errstr(rc);
        sqlite3_free(err);
        throw DbError(msg, sqlite3_extended_errcode(db_));
    }
}

int64_t SqliteDatabase::LastInsertId() const
{
    EnsureOpen();
    return sqlite3_last_insert_rowid(db_);
}

int SqliteDatabase::Changes() const
{
    EnsureOpen();
    return sqlite3_changes(db_);
}

void SqliteDatabase::Begin()
{
    if (depth_ == 0)
        Exec("BEGIN IMMEDIATE");
    else
        Exec("SAVEPOINT sp" + std::to_string(depth_));
    ++depth_;
    if (listener_)
        listener_->OnTxBegin();
}

void SqliteDatabase::Commit()
{
    if (depth_ == 0)
        throw DbError("Commit khi không có transaction", 0);
    if (depth_ == 1)
        Exec("COMMIT");
    else
        Exec("RELEASE sp" + std::to_string(depth_ - 1));
    --depth_;
    if (listener_)
        listener_->OnTxRelease(depth_ == 0);
}

void SqliteDatabase::Rollback()
{
    if (depth_ == 0)
        return;
    --depth_;
    const bool outermost = depth_ == 0;
    struct Notify {
        ITransactionListener* l;
        bool outer;
        ~Notify() { if (l) l->OnTxRollback(outer); }
    } notify{ listener_, outermost };

    if (outermost) {
        // SQLite có thể đã tự rollback (một số lỗi nghiêm trọng) -> khi đó không còn transaction.
        if (!sqlite3_get_autocommit(db_))
            Exec("ROLLBACK");
    } else {
        const std::string sp = "sp" + std::to_string(depth_);
        Exec("ROLLBACK TO " + sp + "; RELEASE " + sp);
    }
}

} // namespace one
