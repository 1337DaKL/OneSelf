#pragma once
// BSON tối thiểu cho client MongoDB của lõi: chuyển one::Json <-> BSON.
//  - số nguyên: int32 nếu vừa, ngược lại int64; số thực: double
//  - Json binary (nlohmann binary_t) <-> BSON binary (subtype 0) — dùng cho payload SCRAM
//  - đọc thêm: ObjectId (-> chuỗi hex), datetime (-> int64 ms), timestamp/decimal (-> bỏ qua dạng chuỗi)

#include <cstdint>
#include <string>
#include <vector>
#include "Core/Sdk/Json.h"

namespace one::cloud {

std::vector<uint8_t> ToBson(const Json& doc);                       // doc phải là object
Json                 FromBson(const uint8_t* data, size_t size);    // ném Error nếu hỏng

} // namespace one::cloud
