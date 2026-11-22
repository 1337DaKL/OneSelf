#pragma once
// Đọc JSON có kiểm tra, ghi lỗi/cảnh báo kèm đường dẫn vào ImportReport.
//   one::JsonReader r(report);
//   auto name = r.Str(obj, "name", path, true);          // thiếu/sai kiểu -> report.Fail("path: ...")
//   r.CheckKeys(obj, path, { "id", "name" });            // trường lạ -> report.Warn
// Các hàm trả std::optional; trường có nhưng sai -> nullopt + lỗi (biết qua Failed()).

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include "Json.h"
#include "Date.h"
#include "Color.h"
#include "DataPort.h"

namespace one {

class JsonReader {
public:
    explicit JsonReader(ImportReport& report) : rep_(report) {}

    void Fail(const std::string& path, const std::wstring& msg) { rep_.Fail(FromUtf8(path) + L": " + msg); ++errors_; }
    void Warn(const std::string& path, const std::wstring& msg) { rep_.Warn(FromUtf8(path) + L": " + msg); }
    int  Errors() const { return errors_; }

    void CheckKeys(const Json& obj, const std::string& path, std::initializer_list<const char*> allowed)
    {
        if (!obj.is_object())
            return;
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            bool known = false;
            for (const char* a : allowed)
                if (it.key() == a)
                    known = true;
            if (!known)
                Warn(path, L"bỏ qua trường lạ \"" + FromUtf8(it.key()) + L"\"");
        }
    }

    static bool Has(const Json& obj, const char* key)
    {
        auto it = obj.find(key);
        return it != obj.end() && !it->is_null();
    }

    std::optional<std::wstring> Str(const Json& obj, const char* key, const std::string& path, bool required = false)
    {
        if (!Has(obj, key)) {
            if (required)
                Fail(path, L"thiếu trường \"" + FromUtf8(key) + L"\"");
            return std::nullopt;
        }
        const Json& v = obj[key];
        if (!v.is_string()) {
            Fail(path + "." + key, L"phải là chuỗi");
            return std::nullopt;
        }
        std::wstring s = FromUtf8(v.get_ref<const std::string&>());
        if (required && s.empty()) {
            Fail(path + "." + key, L"không được rỗng");
            return std::nullopt;
        }
        return s;
    }

    std::optional<bool> Bool(const Json& obj, const char* key, const std::string& path)
    {
        if (!Has(obj, key))
            return std::nullopt;
        if (!obj[key].is_boolean()) {
            Fail(path + "." + key, L"phải là true hoặc false");
            return std::nullopt;
        }
        return obj[key].get<bool>();
    }

    std::optional<int64_t> Int(const Json& obj, const char* key, const std::string& path, int64_t lo, int64_t hi,
                               bool required = false)
    {
        if (!Has(obj, key)) {
            if (required)
                Fail(path, L"thiếu trường \"" + FromUtf8(key) + L"\"");
            return std::nullopt;
        }
        const Json& v = obj[key];
        if (!v.is_number_integer() || v.get<int64_t>() < lo || v.get<int64_t>() > hi) {
            Fail(path + "." + key, L"phải là số nguyên từ " + std::to_wstring(lo) + L" đến " + std::to_wstring(hi));
            return std::nullopt;
        }
        return v.get<int64_t>();
    }

    std::optional<double> Number(const Json& obj, const char* key, const std::string& path, double lo, double hi,
                                 bool required = false)
    {
        if (!Has(obj, key)) {
            if (required)
                Fail(path, L"thiếu trường \"" + FromUtf8(key) + L"\"");
            return std::nullopt;
        }
        const Json& v = obj[key];
        if (!v.is_number() || v.get<double>() < lo || v.get<double>() > hi) {
            wchar_t buf[96];
            swprintf_s(buf, L"phải là số trong khoảng %g đến %g", lo, hi);
            Fail(path + "." + key, buf);
            return std::nullopt;
        }
        return v.get<double>();
    }

    // Ngày đầy đủ "YYYY-MM-DD".
    std::optional<Date> DateIso(const Json& obj, const char* key, const std::string& path, bool required = false)
    {
        auto s = Str(obj, key, path, required);
        if (!s)
            return std::nullopt;
        auto d = Date::Parse(*s);
        if (!d)
            Fail(path + "." + key, L"ngày không hợp lệ \"" + *s + L"\" (dùng YYYY-MM-DD)");
        return d;
    }

    // "#RRGGBB" -> 0xRRGGBB
    std::optional<int64_t> Color(const Json& obj, const char* key, const std::string& path)
    {
        auto s = Str(obj, key, path);
        if (!s)
            return std::nullopt;
        auto v = ParseHexColor(*s);
        if (!v)
            Fail(path + "." + key, L"màu phải dạng \"#RRGGBB\", nhận được \"" + *s + L"\"");
        return v;
    }

    // Mảng (có thể không có). Trả nullptr nếu thiếu; sai kiểu -> lỗi + nullptr.
    const Json* Array(const Json& obj, const char* key, const std::string& path)
    {
        if (!Has(obj, key))
            return nullptr;
        if (!obj[key].is_array()) {
            Fail(path + "." + key, L"phải là mảng");
            return nullptr;
        }
        return &obj[key];
    }

private:
    ImportReport& rep_;
    int           errors_ = 0;
};

} // namespace one
