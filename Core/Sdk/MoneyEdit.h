#pragma once
// Ô nhập tiền: tự định dạng cho dễ nhìn.
//  - Đang gõ số thuần ("2000000"): hiện ngay "2.000.000 đ", con trỏ đứng sau chữ số vừa gõ.
//  - Gõ kiểu "2tr", "6,5tr", "500k": không đụng tới khi đang gõ; rời ô thì đổi thành "2.000.000 đ".
// Dùng: one::AttachMoneyFormat(edit.GetSafeHwnd()) sau khi tạo ô (hoặc GetDlgItem(id)->GetSafeHwnd() với hộp thoại tạo từ resource).

#include <commctrl.h>
#include "Core/Sdk/Money.h"

#pragma comment(lib, "comctl32.lib")

namespace one {

namespace detail {

// Dạng hiển thị trong ô nhập: "2.500đ" (chữ đ liền số).
inline std::wstring Compact(int64_t v)
{
    return FormatMoney(v, false) + L"đ";
}

inline std::wstring ReadEditText(HWND hwnd)
{
    const int len = ::GetWindowTextLengthW(hwnd);
    if (len <= 0 || len >= 64)
        return L"";
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    ::GetWindowTextW(hwnd, text.data(), len + 1);
    text.resize(static_cast<size_t>(len));
    return text;
}

// Đang gõ số thuần (chỉ chữ số, dấu nghìn đúng chỗ, khoảng trắng, đ): định dạng lại ngay và giữ vị trí con trỏ theo chữ số.
inline void LiveFormat(HWND hwnd)
{
    static bool busy = false;
    if (busy)
        return;
    const std::wstring t = ReadEditText(hwnd);
    if (t.empty())
        return;
    std::wstring digits;
    size_t coreEnd = 0;
    bool formatted = false;   // đã có chữ "đ": văn bản do chính mình định dạng, gõ thêm chữ số thì dồn lại dấu chấm
    for (size_t i = 0; i < t.size(); ++i) {
        const wchar_t ch = t[i];
        if (ch >= L'0' && ch <= L'9') {
            digits += ch;
            coreEnd = i + 1;
        } else if (ch == L'.') {
            coreEnd = i + 1;
        } else if (ch == L' ' || ch == 0x0111 || ch == 0x0110) {
            if (ch != L' ')
                formatted = true;
            continue;
        } else {
            return;   // có chữ khác (tr, k, tỷ, dấu phẩy...): để người dùng gõ tự do
        }
    }
    if (digits.empty() || digits.size() > 15)
        return;
    // Dấu '.' chỉ coi là dấu nghìn khi các nhóm sau nhóm đầu đúng 3 chữ số ("1.234.567"); "6.5tr" không đụng tới.
    // Văn bản đã định dạng sẵn (có "đ") thì luôn dồn lại: "2.5000 đ" -> "25.000 đ".
    if (!formatted) {
        std::wstring core = t.substr(0, coreEnd);
        size_t start = 0;
        int group = 0;
        while (start <= core.size()) {
            size_t dot = core.find(L'.', start);
            const size_t end = dot == std::wstring::npos ? core.size() : dot;
            const size_t n = end - start;
            if (group == 0 ? (n < 1 || (dot != std::wstring::npos && n > 3)) : n != 3)
                return;
            ++group;
            if (dot == std::wstring::npos)
                break;
            start = dot + 1;
        }
    }
    const std::wstring pretty = Compact(static_cast<int64_t>(_wtoi64(digits.c_str())));
    if (pretty == t)
        return;
    DWORD selStart = 0, selEnd = 0;
    ::SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&selStart), reinterpret_cast<LPARAM>(&selEnd));
    size_t digitsBefore = 0;
    for (size_t i = 0; i < t.size() && i < selEnd; ++i)
        if (t[i] >= L'0' && t[i] <= L'9')
            ++digitsBefore;
    busy = true;
    ::SetWindowTextW(hwnd, pretty.c_str());
    busy = false;
    size_t pos = 0, seen = 0;
    while (pos < pretty.size() && seen < digitsBefore) {
        if (pretty[pos] >= L'0' && pretty[pos] <= L'9')
            ++seen;
        ++pos;
    }
    ::SendMessageW(hwnd, EM_SETSEL, static_cast<WPARAM>(pos), static_cast<LPARAM>(pos));
}

inline LRESULT CALLBACK MoneyEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR)
{
    if (msg == WM_KILLFOCUS) {
        const std::wstring text = ReadEditText(hwnd);
        if (!text.empty()) {
            if (auto v = ParseMoney(text); v && *v >= 0) {
                const std::wstring pretty = Compact(*v);
                if (pretty != text)
                    ::SetWindowTextW(hwnd, pretty.c_str());
            }
        }
    } else if (msg == WM_SETTEXT) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        static bool busy = false;   // số do code điền sẵn ("1.000 đ"): đổi sang dạng liền "1.000đ" cho đồng nhất
        if (!busy) {
            const std::wstring t = ReadEditText(hwnd);
            if (t.size() > 3 && t.compare(t.size() - 3, 3, L" đ") == 0) {
                busy = true;
                std::wstring c = t.substr(0, t.size() - 3) + L"đ";
                ::SetWindowTextW(hwnd, c.c_str());
                busy = false;
            }
        }
        return r;
    } else if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, MoneyEditProc, id);
    } else if (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR || (msg == WM_KEYDOWN && wp == VK_DELETE)) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        LiveFormat(hwnd);
        return r;
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

} // namespace detail

inline void AttachMoneyFormat(HWND edit)
{
    if (edit)
        ::SetWindowSubclass(edit, detail::MoneyEditProc, 1, 0);
}

} // namespace one
