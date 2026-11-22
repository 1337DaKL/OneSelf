#pragma once
// Hộp thoại hỏi/thông báo cỡ lớn dùng thay cho MessageBox mặc định của Windows (qua COneSelfApp::DoMessageBox):
// chữ to, dòng đầu in đậm làm tiêu đề, dải màu theo mức độ, nút lớn tiếng Việt.

namespace one {

// owner có thể null. type là các cờ MB_* quen thuộc (MB_OK, MB_YESNO, MB_ICONWARNING, MB_DEFBUTTON2...).
// Trả về IDOK / IDCANCEL / IDYES / IDNO / IDRETRY / IDABORT / IDIGNORE; -1 nếu không dựng được hộp thoại.
int ShowBigMessage(CWnd* owner, const wchar_t* text, UINT type);

} // namespace one
