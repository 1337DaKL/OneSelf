#include "pch.h"
#include "Core/Services/Cloud/Bson.h"
#include "Core/Sdk/Errors.h"
#include <cstring>

namespace one::cloud {

namespace {

void PutI32(std::vector<uint8_t>& o, int32_t v)
{
    for (int i = 0; i < 4; ++i)
        o.push_back(static_cast<uint8_t>((static_cast<uint32_t>(v) >> (8 * i)) & 0xFF));
}

void PutI64(std::vector<uint8_t>& o, int64_t v)
{
    for (int i = 0; i < 8; ++i)
        o.push_back(static_cast<uint8_t>((static_cast<uint64_t>(v) >> (8 * i)) & 0xFF));
}

void PutCString(std::vector<uint8_t>& o, const std::string& s)
{
    if (s.find('\0') != std::string::npos)
        throw Error(L"BSON: tên trường chứa ký tự NUL");
    o.insert(o.end(), s.begin(), s.end());
    o.push_back(0);
}

void WriteDoc(std::vector<uint8_t>& o, const Json& j, bool asArray);

void WriteElement(std::vector<uint8_t>& o, const std::string& key, const Json& v)
{
    switch (v.type()) {
    case Json::value_t::null:
    case Json::value_t::discarded:
        o.push_back(0x0A);
        PutCString(o, key);
        break;
    case Json::value_t::boolean:
        o.push_back(0x08);
        PutCString(o, key);
        o.push_back(v.get<bool>() ? 1 : 0);
        break;
    case Json::value_t::number_integer:
    case Json::value_t::number_unsigned: {
        const int64_t n = v.is_number_unsigned() ? static_cast<int64_t>(v.get<uint64_t>()) : v.get<int64_t>();
        if (n >= INT32_MIN && n <= INT32_MAX) {
            o.push_back(0x10);
            PutCString(o, key);
            PutI32(o, static_cast<int32_t>(n));
        } else {
            o.push_back(0x12);
            PutCString(o, key);
            PutI64(o, n);
        }
        break;
    }
    case Json::value_t::number_float: {
        o.push_back(0x01);
        PutCString(o, key);
        const double d = v.get<double>();
        uint64_t bits;
        std::memcpy(&bits, &d, 8);
        PutI64(o, static_cast<int64_t>(bits));
        break;
    }
    case Json::value_t::string: {
        o.push_back(0x02);
        PutCString(o, key);
        const auto& s = v.get_ref<const std::string&>();
        PutI32(o, static_cast<int32_t>(s.size() + 1));
        o.insert(o.end(), s.begin(), s.end());
        o.push_back(0);
        break;
    }
    case Json::value_t::binary: {
        o.push_back(0x05);
        PutCString(o, key);
        const auto& b = v.get_binary();
        PutI32(o, static_cast<int32_t>(b.size()));
        o.push_back(0x00);   // subtype generic
        o.insert(o.end(), b.begin(), b.end());
        break;
    }
    case Json::value_t::object:
        o.push_back(0x03);
        PutCString(o, key);
        WriteDoc(o, v, false);
        break;
    case Json::value_t::array:
        o.push_back(0x04);
        PutCString(o, key);
        WriteDoc(o, v, true);
        break;
    }
}

void WriteDoc(std::vector<uint8_t>& o, const Json& j, bool asArray)
{
    const size_t start = o.size();
    PutI32(o, 0);   // điền sau
    if (asArray) {
        size_t i = 0;
        for (const auto& v : j)
            WriteElement(o, std::to_string(i++), v);
    } else {
        for (auto it = j.begin(); it != j.end(); ++it)
            WriteElement(o, it.key(), it.value());
    }
    o.push_back(0);
    const int32_t len = static_cast<int32_t>(o.size() - start);
    for (int i = 0; i < 4; ++i)
        o[start + i] = static_cast<uint8_t>((static_cast<uint32_t>(len) >> (8 * i)) & 0xFF);
}

class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), n_(n) {}

    Json ReadDoc(bool asArray)
    {
        const size_t start = pos_;
        const int32_t len = I32();
        if (len < 5 || start + static_cast<size_t>(len) > n_)
            Fail();
        const size_t end = start + static_cast<size_t>(len) - 1;
        Json out = asArray ? Json::array() : Json::object();
        while (pos_ < end) {
            const uint8_t type = U8();
            const std::string key = CStr();
            Json v = ReadValue(type);
            if (asArray)
                out.push_back(std::move(v));
            else
                out[key] = std::move(v);
        }
        if (U8() != 0)
            Fail();
        return out;
    }

private:
    [[noreturn]] void Fail() { throw Error(L"Phản hồi BSON từ máy chủ không hợp lệ"); }
    void Need(size_t k) const
    {
        if (pos_ + k > n_)
            throw Error(L"Phản hồi BSON từ máy chủ bị cắt cụt");
    }
    uint8_t U8()
    {
        Need(1);
        return p_[pos_++];
    }
    int32_t I32()
    {
        Need(4);
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i)
            v |= static_cast<uint32_t>(p_[pos_ + i]) << (8 * i);
        pos_ += 4;
        return static_cast<int32_t>(v);
    }
    int64_t I64()
    {
        Need(8);
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i)
            v |= static_cast<uint64_t>(p_[pos_ + i]) << (8 * i);
        pos_ += 8;
        return static_cast<int64_t>(v);
    }
    std::string CStr()
    {
        const size_t s = pos_;
        while (pos_ < n_ && p_[pos_] != 0)
            ++pos_;
        if (pos_ >= n_)
            Fail();
        std::string r(reinterpret_cast<const char*>(p_ + s), pos_ - s);
        ++pos_;
        return r;
    }
    std::string Bytes(size_t k)
    {
        Need(k);
        std::string r(reinterpret_cast<const char*>(p_ + pos_), k);
        pos_ += k;
        return r;
    }

    Json ReadValue(uint8_t type)
    {
        switch (type) {
        case 0x01: {
            const int64_t bits = I64();
            double d;
            std::memcpy(&d, &bits, 8);
            return d;
        }
        case 0x02:
        case 0x0D:
        case 0x0E: {
            const int32_t len = I32();
            if (len < 1)
                Fail();
            std::string s = Bytes(static_cast<size_t>(len));
            s.pop_back();
            return s;
        }
        case 0x03: return ReadDoc(false);
        case 0x04: return ReadDoc(true);
        case 0x05: {
            const int32_t len = I32();
            if (len < 0)
                Fail();
            U8();   // subtype
            const std::string b = Bytes(static_cast<size_t>(len));
            return Json::binary(std::vector<uint8_t>(b.begin(), b.end()));
        }
        case 0x06:
        case 0x0A:
        case 0xFF:
        case 0x7F:
            return nullptr;
        case 0x07: {
            const std::string b = Bytes(12);
            static const char* hex = "0123456789abcdef";
            std::string s;
            for (unsigned char c : b) {
                s += hex[c >> 4];
                s += hex[c & 15];
            }
            return s;
        }
        case 0x08: return U8() != 0;
        case 0x09: return I64();          // UTC datetime (ms)
        case 0x0B: CStr(); CStr(); return nullptr;   // regex
        case 0x10: return I32();
        case 0x11: return I64();          // timestamp
        case 0x12: return I64();
        case 0x13: Bytes(16); return nullptr;         // decimal128 (không dùng)
        default:
            Fail();
        }
    }

    const uint8_t* p_;
    size_t         n_;
    size_t         pos_ = 0;
};

} // namespace

std::vector<uint8_t> ToBson(const Json& doc)
{
    if (!doc.is_object())
        throw Error(L"BSON: tài liệu gốc phải là object");
    std::vector<uint8_t> o;
    WriteDoc(o, doc, false);
    return o;
}

Json FromBson(const uint8_t* data, size_t size)
{
    Reader r(data, size);
    return r.ReadDoc(false);
}

} // namespace one::cloud
