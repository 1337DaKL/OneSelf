#pragma once
// Ghi lại sự cố: khi app gặp lỗi nghiêm trọng (access violation...), ghi call stack (tên hàm, file:dòng)
// vào logs\crash-*.txt và minidump logs\crash-*.dmp để chẩn đoán.

#include <string>

namespace one {

void InstallCrashHandler(const std::wstring& logDir);

} // namespace one
