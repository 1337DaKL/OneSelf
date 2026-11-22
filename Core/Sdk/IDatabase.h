#pragma once
// Truy cập CSDL cho module. Luôn dùng prepared statement + Bind, không ghép chuỗi SQL.
//
//   auto st = db.Prepare("SELECT title FROM plan_items WHERE plan_id = ?1 AND due_date < ?2");
//   st->Bind(1, planId).BindDate(2, Date::Today());
//   while (st->Step()) { std::wstring t = st->GetText(0); ... }
//
//   Transaction tx(db);          // BEGIN (lồng nhau -> SAVEPOINT)
//   ...ghi nhiều dòng...
//   tx.Commit();                 // không Commit -> tự ROLLBACK khi ra khỏi scope
//
// Mọi lỗi SQLite -> ném one::DbError.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include "Date.h"

namespace one {

class IStatement {
public:
    virtual ~IStatement() = default;

    // ---- Bind (chỉ số tham số bắt đầu từ 1, như sqlite3_bind_*)
    virtual IStatement& Bind(int idx, std::nullptr_t) = 0;
    virtual IStatement& Bind(int idx, int64_t v) = 0;
    virtual IStatement& Bind(int idx, double v) = 0;
    virtual IStatement& Bind(int idx, std::wstring_view v) = 0;     // chuyển sang UTF-8 bên trong
    virtual IStatement& BindUtf8(int idx, std::string_view v) = 0;

    // ---- Thực thi
    virtual bool Step() = 0;    // true: có một dòng kết quả; false: đã xong
    virtual void Reset() = 0;   // reset + xóa tham số để chạy lại với giá trị mới

    // ---- Đọc cột (chỉ số cột bắt đầu từ 0)
    virtual bool         IsNull(int col) const = 0;
    virtual int64_t      GetInt64(int col) const = 0;
    virtual double       GetDouble(int col) const = 0;
    virtual std::wstring GetText(int col) const = 0;
    virtual std::string  GetUtf8(int col) const = 0;

    // ---- Helper không ảo
    IStatement& Bind(int idx, int v) { return Bind(idx, static_cast<int64_t>(v)); }
    IStatement& Bind(int idx, const std::wstring& v) { return Bind(idx, std::wstring_view(v)); }
    IStatement& Bind(int idx, const wchar_t* v) { return v ? Bind(idx, std::wstring_view(v)) : Bind(idx, nullptr); }
    IStatement& BindBool(int idx, bool v) { return Bind(idx, static_cast<int64_t>(v ? 1 : 0)); }
    IStatement& BindDate(int idx, const Date& d) { return d.IsValid() ? BindUtf8(idx, d.ToIso()) : Bind(idx, nullptr); }
    IStatement& BindDate(int idx, const std::optional<Date>& d) { return d ? BindDate(idx, *d) : Bind(idx, nullptr); }
    template <class T>
    IStatement& BindOpt(int idx, const std::optional<T>& v) { return v ? Bind(idx, *v) : Bind(idx, nullptr); }

    bool GetBool(int col) const { return GetInt64(col) != 0; }
    int  GetInt(int col) const { return static_cast<int>(GetInt64(col)); }
    std::optional<int64_t> GetOptInt64(int col) const
    {
        if (IsNull(col)) return std::nullopt;
        return GetInt64(col);
    }
    std::optional<double> GetOptDouble(int col) const
    {
        if (IsNull(col)) return std::nullopt;
        return GetDouble(col);
    }
    std::optional<std::wstring> GetOptText(int col) const
    {
        if (IsNull(col)) return std::nullopt;
        return GetText(col);
    }
    std::optional<Date> GetDate(int col) const
    {
        if (IsNull(col)) return std::nullopt;
        return Date::Parse(GetUtf8(col));
    }
};

class IDatabase {
public:
    virtual ~IDatabase() = default;
    virtual std::unique_ptr<IStatement> Prepare(std::string_view sqlUtf8) = 0;
    virtual void    Exec(std::string_view sqlUtf8) = 0;   // script nhiều câu, KHÔNG có tham số
    virtual int64_t LastInsertId() const = 0;
    virtual int     Changes() const = 0;
    virtual void    Begin() = 0;      // lồng nhau -> SAVEPOINT tự động
    virtual void    Commit() = 0;
    virtual void    Rollback() = 0;
    virtual bool    InTransaction() const = 0;
};

// RAII transaction: không gọi Commit() thì tự Rollback khi hủy.
class Transaction {
public:
    explicit Transaction(IDatabase& db) : db_(db) { db_.Begin(); }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction()
    {
        if (!done_) {
            try { db_.Rollback(); } catch (...) {}
        }
    }
    void Commit()
    {
        db_.Commit();
        done_ = true;
    }
private:
    IDatabase& db_;
    bool done_ = false;
};

// Tiện ích: lấy một số nguyên từ câu SELECT không tham số.
inline int64_t QueryInt(IDatabase& db, std::string_view sql, int64_t def = 0)
{
    auto st = db.Prepare(sql);
    if (st->Step() && !st->IsNull(0))
        return st->GetInt64(0);
    return def;
}

} // namespace one
