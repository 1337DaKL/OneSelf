#pragma once
// Câu nói động lực hiển thị ở trang Tổng quan: mỗi ngày trong năm một câu khác nhau (366 câu, đủ cho năm nhuận).

#include "Core/Sdk/Date.h"

namespace one {

struct Quote {
    const wchar_t* text;
    const wchar_t* author;   // rỗng nếu không rõ tác giả
};

// Câu của ngày d. Trong cùng một năm không câu nào lặp lại; thứ tự xoay vòng theo năm nên năm sau khác năm trước.
const Quote& DailyQuote(const Date& d);

} // namespace one
