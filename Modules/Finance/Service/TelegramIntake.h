#pragma once
// Phân tích tin nhắn Telegram theo cấu trúc rồi ghi vào Thu-Chi. Module không biết Telegram: chỉ nhận chuỗi và ngày của tin nhắn.
//
//   Thu : 10.000.000đ                 Chi : 50.000đ
//   Nguồn : Lương      (tùy chọn)     Quỹ : Tiền phòng trọ
//   Mô tả : ...        (tùy chọn)     Mô tả : ...
//
// Không phân biệt hoa/thường và dấu tiếng Việt. Thu vào quỹ "Chờ chia"; chi trừ vào quỹ đã nêu.

#include <string>
#include <vector>
#include "Core/Sdk/Date.h"

namespace finance {

class FinanceService;

// Lời nhắc mỗi sáng: hướng dẫn nhập thu chi + tổng hôm qua + danh sách quỹ.
std::wstring BuildDailyReminder(FinanceService& svc, const one::Date& today);

// Tên các quỹ đang dùng theo thứ tự (Q1 = phần tử đầu...), và tin báo khi danh sách quỹ đổi:
// quỹ mới thêm vào cuối -> báo riêng các quỹ mới; thay đổi khác (xóa / đổi tên / đổi thứ tự) -> gửi lại toàn bộ mã quỹ. Rỗng = không cần báo.
std::vector<std::wstring> ActiveFundNames(FinanceService& svc);
std::wstring              DescribeFundChanges(const std::vector<std::wstring>& before, const std::vector<std::wstring>& after);

// Trả về nội dung để bot nhắn lại (đã ghi / lỗi / hướng dẫn).
std::wstring HandleTelegramText(FinanceService& svc, const std::wstring& text, const one::Date& when);

} // namespace finance
