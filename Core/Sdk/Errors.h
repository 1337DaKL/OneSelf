#pragma once
// Các loại lỗi dùng chung. what() luôn là UTF-8; dùng WhatW() để hiển thị.

#include <stdexcept>
#include <string>
#include <string_view>
#include "Text.h"

namespace one {

class Error : public std::runtime_error {
public:
    explicit Error(const std::string& utf8) : std::runtime_error(utf8) {}
    explicit Error(std::wstring_view message) : std::runtime_error(ToUtf8(message)) {}
};

// Lỗi SQLite: Code() là mã lỗi mở rộng của sqlite3 (0 nếu lỗi do wrapper).
class DbError : public Error {
public:
    DbError(const std::string& utf8, int code) : Error(utf8), code_(code) {}
    int Code() const noexcept { return code_; }
private:
    int code_;
};

class ModuleError : public Error { public: using Error::Error; };
class ImportError : public Error { public: using Error::Error; };

inline std::wstring WhatW(const std::exception& e) { return FromUtf8(e.what()); }

} // namespace one
