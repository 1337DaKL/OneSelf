#pragma once
// Mã PIN khóa ứng dụng: chỉ gồm chữ số (4 - 8). Không lưu PIN gốc: lưu muối ngẫu nhiên + băm SHA-256 lặp nhiều vòng trong cài đặt lõi.

#include <string>
#include "Core/Sdk/ISettings.h"

namespace one {

class PinLock {
public:
    explicit PinLock(ISettings& settings) : settings_(settings) {}

    bool HasPin() const;
    bool Verify(const std::wstring& pin) const;
    void SetPin(const std::wstring& pin);   // ném std::exception nếu sai định dạng
    static bool IsValidFormat(const std::wstring& pin);   // 4 - 8 chữ số

private:
    ISettings& settings_;
};

} // namespace one
