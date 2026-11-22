#pragma once
// Cài đặt IDatabase bằng SQLite (một connection, dùng trên UI thread).

#include <string>
#include <string_view>
#include "Core/Sdk/IDatabase.h"

struct sqlite3;

namespace one {

// EventBus lắng nghe để giữ event cho tới khi transaction ngoài cùng commit.
class ITransactionListener {
public:
    virtual ~ITransactionListener() = default;
    virtual void OnTxBegin() = 0;
    virtual void OnTxRelease(bool outermost) = 0;    // COMMIT / RELEASE thành công
    virtual void OnTxRollback(bool outermost) = 0;
};

class SqliteDatabase final : public IDatabase {
public:
    SqliteDatabase() = default;
    ~SqliteDatabase() override;
    SqliteDatabase(const SqliteDatabase&) = delete;
    SqliteDatabase& operator=(const SqliteDatabase&) = delete;

    void Open(const std::wstring& path);
    void Close();
    bool IsOpen() const { return db_ != nullptr; }
    const std::wstring& Path() const { return path_; }

    bool TableExists(std::string_view name);
    // Sao lưu trực tuyến (sqlite3_backup) ra file khác; an toàn khi DB đang mở.
    void BackupTo(const std::wstring& destPath);

    void SetTransactionListener(ITransactionListener* listener) { listener_ = listener; }

    // IDatabase
    std::unique_ptr<IStatement> Prepare(std::string_view sqlUtf8) override;
    void    Exec(std::string_view sqlUtf8) override;
    int64_t LastInsertId() const override;
    int     Changes() const override;
    void    Begin() override;
    void    Commit() override;
    void    Rollback() override;
    bool    InTransaction() const override { return depth_ > 0; }

private:
    void EnsureOpen() const;

    sqlite3*              db_ = nullptr;
    int                   depth_ = 0;
    std::wstring          path_;
    ITransactionListener* listener_ = nullptr;
};

} // namespace one
