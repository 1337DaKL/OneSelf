# Build & chạy OneSelf

## Yêu cầu
- Visual Studio 2022 (toolset v143) với workload **Desktop development with C++** và thành phần **C++ MFC for latest v143 build tools (x86 & x64)**.
- Windows 10/11 x64.

Thư viện ngoài đã nằm sẵn trong `third_party/` (không cần cài thêm):

| Thư viện | Phiên bản | Nguồn |
|---|---|---|
| SQLite amalgamation (`sqlite3.c`, `sqlite3.h`) | 3.49.1 | sqlite.org |
| nlohmann/json (`json.hpp`) | 3.11.3 | github.com/nlohmann/json |

## Build trong Visual Studio
1. Mở `OneSelf.sln`.
2. Chọn cấu hình **Debug | x64** hoặc **Release | x64** (project chỉ còn x64).
3. Build → Build Solution (Ctrl+Shift+B). Chạy bằng F5.

## Build bằng dòng lệnh
```bash
"D:\DataApplication\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" OneSelf.sln -p:Configuration=Release -p:Platform=x64 -m
```
File chạy: `x64\Release\OneSelf.exe` (hoặc `x64\Debug\OneSelf.exe`).

## Cấu hình project đáng chú ý
- C++17, Unicode, MFC dùng DLL chung (`UseOfMfc=Dynamic`).
- `/utf-8`: mọi file nguồn là UTF-8, chuỗi `L"tiếng Việt"` biên dịch đúng.
- `OneSelf.rc` là UTF-8 với `#pragma code_page(65001)` ở dòng đầu. Nếu Resource Editor của VS lưu lại thành UTF-16 thì vẫn build được bình thường.
- Đường dẫn include: thư mục project và `third_party`. Code include theo dạng `"Core/Sdk/IModule.h"`, `<nlohmann/json.hpp>`, `<sqlite/sqlite3.h>`.
- `sqlite3.c` biên dịch dạng C, không dùng PCH, với `SQLITE_DQS=0; SQLITE_DEFAULT_FOREIGN_KEYS=1; SQLITE_OMIT_DEPRECATED`.
- Post-build: nếu có thư mục `seed\` thì chép nó ra cạnh file exe (dùng từ Bước 3).

## Dữ liệu khi chạy
- CSDL: `%APPDATA%\OneSelf\oneself.db`. Nếu đặt file `portable.flag` cạnh exe thì dữ liệu nằm ở `<exe>\data\`.
- Log: `%APPDATA%\OneSelf\logs\oneself-YYYYMMDD.log` (menu Trợ giúp → Mở thư mục log).
- Sao lưu: `%APPDATA%\OneSelf\backups\` — `auto-YYYYMMDD.db` (mỗi ngày, giữ 7 bản), `pre-migrate-*.db` (trước nâng cấp schema), `pre-import-*.db` (trước nhập JSON), `before-restore-*.db` (CSDL cũ khi khôi phục).
- Khôi phục: Tệp > Khôi phục CSDL tạo `oneself.db.restore`, app tự khởi động lại và hoán đổi file.
- Chạy ngầm: đóng cửa sổ chỉ thu xuống khay hệ thống (nhắc nhở vẫn hiện). Thoát hẳn: Tệp > Thoát hoặc chuột phải biểu tượng ở khay > Thoát OneSelf. Tham số `/tray` (khởi động cùng Windows) không hiện cửa sổ: chỉ có biểu tượng ở khay và một biểu tượng tròn nhỏ ở góc dưới phải màn hình; bấm vào biểu tượng đó (hoặc biểu tượng khay) mới mở ứng dụng toàn màn hình. Chuột phải biểu tượng góc: Mở / Ẩn.
- Đồng bộ đám mây (MongoDB Atlas): Công cụ > Cài đặt > Đồng bộ đám mây > "Nạp từ file .env..." (đọc `MONGODB_URI`), "Kiểm tra kết nối", Đồng ý. Proxy công ty được tự phát hiện (biến `HTTPS_PROXY` hoặc proxy của Windows); ô Proxy để trống = tự phát hiện, `none` = nối thẳng. Atlas cần cho phép IP (Network Access).
- Sự cố: `logs\crash-*.txt` + `crash-*.dmp`. Debug build có `OneSelf.exe /selftest` (kiểm thử SCRAM, kết quả ở `%TEMP%\oneself-selftest.txt`).
- Khởi động cùng Windows (bật trong Cài đặt > Chung) ghi `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\OneSelf` = `"<exe>" /tray`; bỏ chọn để xóa.
- Registry `HKCU\Software\OneSelf` chỉ chứa trạng thái giao diện của MFC (vị trí các pane), không chứa dữ liệu cá nhân.

## Kiểm tra quy tắc phụ thuộc giữa lõi và module
```bash
powershell -ExecutionPolicy Bypass -File tools\check_deps.ps1
```
Script trả mã 1 nếu một module include thứ ngoài `Core\Sdk` và chính nó, hoặc nếu lõi include vào `Modules\`. Có thể đặt làm Pre-Build Event.

## Thêm một module (từ Bước 2)
1. Tạo `Modules\<Tên>\` gồm các file `.cpp/.h`, file `<Tên>.rc` và `<Tên>Res.h` dùng dải ID riêng (xem `ARCHITECTURE.md` mục 8.2). File `.rc` của module bắt đầu bằng `#pragma code_page(65001)` và chỉ include `<Tên>Res.h` + `afxres.h`. Icon khai báo dạng `RCDATA` (không dùng `ICON`) và tải bằng `one::LoadIcoResource()`. Ví dụ mẫu: `Modules\Planner\`.
2. Trong file `.cpp` của module, thêm dòng `ONE_REGISTER_MODULE(<Lớp>)`.
3. Thêm các file vào `OneSelf.vcxproj`, trong một `ItemGroup` riêng ở phần "Modules".
