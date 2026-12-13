<div align="center">

<img src="res/OneSelf_preview.png" alt="OneSelf" width="640"/>

# OneSelf

**Ứng dụng quản lý cá nhân dạng nền tảng module cho Windows. Dữ liệu nằm trên máy bạn.**

Kế hoạch · Lịch · Thu-Chi · Chia quỹ · Tiết kiệm · Công nợ · Học tập · Nhật ký · Kho mật khẩu · Bot Telegram

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D6?logo=windows)
![Language](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus)
![UI](https://img.shields.io/badge/UI-MFC-5C2D91)
![Database](https://img.shields.io/badge/data-SQLite-003B57?logo=sqlite)
![PRs](https://img.shields.io/badge/PRs-welcome-brightgreen)

</div>

---

## Mục lục

- [Giới thiệu](#giới-thiệu)
- [Tính năng](#tính-năng)
- [Các module](#các-module)
- [Bắt đầu nhanh](#bắt-đầu-nhanh)
- [Build từ mã nguồn](#build-từ-mã-nguồn)
- [Bot Telegram](#bot-telegram)
- [Dữ liệu, sao lưu và quyền riêng tư](#dữ-liệu-sao-lưu-và-quyền-riêng-tư)
- [Kiến trúc](#kiến-trúc)
- [Viết module mới](#viết-module-mới)
- [Cấu trúc thư mục](#cấu-trúc-thư-mục)
- [Đóng góp](#đóng-góp)
- [Lộ trình](#lộ-trình)
- [Giấy phép](#giấy-phép)

## Giới thiệu

OneSelf gom các việc quản lý đời sống hằng ngày vào **một ứng dụng desktop duy nhất**: lập kế hoạch dài hạn, theo dõi chi tiêu, chia quỹ, ghi nhật ký, lưu mật khẩu... Mỗi mảng là một **module** độc lập, cắm vào một lõi dùng chung.

Dự án nhắm tới những người:

- muốn **dữ liệu cá nhân ở lại trên máy mình**, không bắt buộc tài khoản hay đám mây;
- thích công cụ **gọn, chạy nhanh, offline**, không phải mở trình duyệt;
- muốn một mã nguồn **dễ đọc, dễ mở rộng** để tự thêm module theo nhu cầu riêng.

Giao diện hiển thị bằng **tiếng Việt**. Mã nguồn dùng C++17 và MFC, lưu trữ bằng SQLite.

> **Trạng thái:** đang phát triển tích cực. Cấu trúc dữ liệu có thể thay đổi giữa các phiên bản; ứng dụng tự sao lưu trước khi nâng cấp schema (xem [Dữ liệu và sao lưu](#dữ-liệu-sao-lưu-và-quyền-riêng-tư)).

## Tính năng

| Nhóm | Mô tả |
|---|---|
| **Module hóa** | Mỗi chức năng là một module đăng ký bằng một dòng macro; lõi không biết module cụ thể. Có script kiểm tra quy tắc phụ thuộc. |
| **Offline-first** | Một file SQLite duy nhất, chạy cục bộ. Đồng bộ đám mây (MongoDB Atlas) là tùy chọn. |
| **Bảo vệ bằng mã PIN** | Hỏi mã PIN mỗi lần khởi động ứng dụng (kể cả khi tự chạy cùng Windows). |
| **Chạy ngầm** | Đóng cửa sổ chỉ thu xuống khay hệ thống; biểu tượng tròn nhỏ ở góc màn hình có thể kéo thả, nhớ vị trí và nhớ trạng thái ẩn/hiện. Nhắc nhở vẫn hoạt động. |
| **Nhập/xuất JSON** | Nhập dữ liệu mẫu hoặc kế hoạch có sẵn (chế độ Gộp), xuất để lưu trữ; tự sao lưu trước khi nhập. |
| **Sao lưu tự động** | Mỗi ngày một bản, giữ 7 bản gần nhất; có bản trước nâng cấp schema. Khôi phục ngay trong ứng dụng. |
| **Bot Telegram** | Nhắn tin để ghi thu chi, nhận lời nhắc mỗi sáng. Xem [Bot Telegram](#bot-telegram). |
| **Nhật ký sự cố** | Log theo ngày; khi crash tự ghi `crash-*.txt` và `crash-*.dmp`. |

## Các module

| Nhóm điều hướng | Module | Công dụng |
|---|---|---|
| Kế hoạch & công việc | **Kế hoạch** | Kế hoạch dài hạn chia giai đoạn, cột mốc, mục tiêu (hỗ trợ mốc theo tháng/quý/năm) |
| | **Lịch** | Sự kiện và nhắc nhở theo ngày |
| | **Checklist** | Danh sách việc cần làm lặp lại |
| | **Câu hỏi mỗi ngày** | Tự vấn ngắn mỗi ngày |
| Tài chính | **Thu-Chi** | Ghi thu nhập và chi tiêu; thu đi vào quỹ "Chờ chia", chi trừ vào một quỹ |
| | **Chia tiêu dùng** (Chia quỹ) | Chia tiền từ "Chờ chia" vào các quỹ theo tháng, chia dần được, quỹ đã chia không tính lại |
| | **Tiết kiệm** | Theo dõi các khoản tiết kiệm |
| | **Công nợ** | Cho vay và đi vay |
| Học tập | **Học tập** | Theo dõi thời gian và tiến độ học |
| Ghi chép & nội tâm | **Ghi chú**, **Nhật ký**, **Thư gửi chính mình** | Viết cho hiện tại và cho tương lai |
| | **Kho mật khẩu** | Lưu mật khẩu, mã hóa AES-256-GCM |
| (tổng hợp) | **Tổng kết** | Bảng điều khiển gộp số liệu từ các module |

Mô hình tiền: tiền thu vào **Chờ chia** → chia vào các **quỹ** theo tháng → chi tiêu luôn gắn với một quỹ. Số tiền lưu bằng số nguyên đơn vị đồng, không dùng số thực nên không sai số.

## Bắt đầu nhanh

1. Build từ mã nguồn (xem bên dưới) hoặc lấy bản dựng sẵn nếu dự án có phát hành ở mục **Releases**.
2. Chạy `OneSelf.exe`. Lần đầu mở, ứng dụng tạo CSDL tại `%APPDATA%\OneSelf\`.
3. Đặt mã PIN trong **Công cụ > Cài đặt**.
4. (Tùy chọn) Nhập dữ liệu mẫu: **Tệp > Nhập JSON**, chọn một file trong thư mục `seed/` hoặc `docs/import/`, chế độ **Gộp**.
5. (Tùy chọn) Bật khởi động cùng Windows trong **Cài đặt > Chung**.

Thoát hẳn: **Tệp > Thoát**, hoặc chuột phải biểu tượng ở khay hệ thống > **Thoát OneSelf**. Bấm nút đóng cửa sổ chỉ thu ứng dụng xuống khay.

## Build từ mã nguồn

### Yêu cầu

- Windows 10/11 x64.
- **Visual Studio 2022** (toolset v143) với workload *Desktop development with C++* và thành phần *C++ MFC for latest v143 build tools (x86 & x64)*.
- Visual Studio 2019 (toolset v142) cũng build được: thêm `/p:PlatformToolset=v142` khi build dòng lệnh.

Thư viện ngoài đã có sẵn trong `third_party/`, không cần cài thêm:

| Thư viện | Phiên bản | Nguồn |
|---|---|---|
| SQLite amalgamation | 3.49.1 | sqlite.org |
| nlohmann/json | 3.11.3 | github.com/nlohmann/json |

### Visual Studio

1. Mở `OneSelf.sln`.
2. Chọn **Release | x64** (hoặc Debug | x64).
3. **Build > Build Solution** (`Ctrl+Shift+B`), chạy bằng `F5`.

### Dòng lệnh

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" `
    OneSelf.vcxproj /p:Configuration=Release /p:Platform=x64 /m
```

Kết quả: `x64\Release\OneSelf.exe`. Thư mục `seed\` được chép cạnh file exe sau khi build.

### Kiểm tra quy tắc phụ thuộc

```powershell
powershell -ExecutionPolicy Bypass -File tools\check_deps.ps1
```

Script trả mã lỗi nếu một module include thứ ngoài `Core/Sdk/` và chính nó, hoặc nếu lõi include vào `Modules/`. Hãy chạy trước khi gửi PR.

Chi tiết cấu hình project: [`docs/BUILD.md`](docs/BUILD.md).

## Bot Telegram

Ghi thu chi bằng cách nhắn tin cho bot của riêng bạn. Ứng dụng nhận tin khi có mạng và ghi đúng vào ngày của tin nhắn. Bot chỉ chấp nhận tin từ **đúng một Chat ID** bạn cấu hình.

### Cài đặt

1. Mở [@BotFather](https://t.me/BotFather), gửi `/newbot` và làm theo hướng dẫn để lấy **token**.
2. Trong OneSelf: **Công cụ > Bot Telegram...**, dán token, tick **Bật**, bấm **Lưu**. Chưa có Chat ID thì chọn *Có* ở câu hỏi.
3. Mở **bot của bạn** (không phải BotFather), nhắn `/start`. Bot trả lời Chat ID.
4. Quay lại hộp thoại, điền Chat ID, bấm **Lưu**, rồi **Kiểm tra kết nối**.
5. Bấm **Gửi thử lời nhắc ngay** để xem tin nhắc mỗi sáng.

> ⚠️ **Token là bí mật.** Không đăng token lên issue, chat công khai hay commit. Lỡ lộ thì gửi `/revoke` cho BotFather để cấp token mới. Ứng dụng mã hóa token bằng DPAPI và không đưa token vào file xuất JSON.

### Cú pháp nhắn nhanh

```text
T 10000000 N Lương MT tiền lương tháng 12
C 50000 Q1 MT ăn sáng
```

| Ký hiệu | Ý nghĩa |
|---|---|
| `T` | Thu (vào **Chờ chia**) |
| `C` | Chi (trừ vào một quỹ) |
| số tiền | `10000`, `10.000đ`, `50k`, `2tr` đều được |
| `N <tên>` | Nguồn thu (tùy chọn; bỏ thì ghi "Telegram"; chưa có thì tự tạo) |
| `Q<số>` | Mã quỹ, bắt buộc khi chi (`Q1` = quỹ đầu tiên trong danh sách) |
| `MT <mô tả>` | Mô tả (tùy chọn), chạy tới hết tin |

Cú pháp nhiều dòng cũ vẫn dùng được:

```text
Chi : 50.000đ
Quỹ : Tiền phòng trọ
Mô tả : ăn sáng
```

### Những gì bot làm

- **Lời nhắc mỗi sáng** (mặc định 08:00, đổi được): hướng dẫn cú pháp, danh sách mã quỹ và tổng kết hôm qua.
- **Báo khi có quỹ mới** hoặc khi mã quỹ đổi thứ tự, để bạn luôn biết `Qn` đang là quỹ nào.
- **Báo lỗi dễ hiểu** khi cú pháp sai, thiếu quỹ hay mã quỹ không tồn tại.
- Chỉ ghi giao dịch của **tháng hiện tại**; tháng đã khóa thì nhập tay trong ứng dụng.

Bot chạy **trong tiến trình OneSelf**: ứng dụng tắt thì bot không nhận và không gửi tin.

## Dữ liệu, sao lưu và quyền riêng tư

| Thứ | Vị trí |
|---|---|
| CSDL | `%APPDATA%\OneSelf\oneself.db` (chế độ portable: đặt `portable.flag` cạnh exe, dữ liệu vào `<exe>\data\`) |
| Log | `%APPDATA%\OneSelf\logs\` (menu **Trợ giúp > Mở thư mục log**) |
| Sao lưu | `%APPDATA%\OneSelf\backups\` |
| Báo lỗi | `logs\crash-*.txt`, `crash-*.dmp` |

Các loại sao lưu: `auto-YYYYMMDD.db` (hằng ngày, giữ 7 bản), `pre-migrate-*.db` (trước nâng cấp schema), `pre-import-*.db` (trước khi nhập JSON), `before-restore-*.db` (CSDL cũ khi khôi phục). Khôi phục bằng **Tệp > Khôi phục CSDL**.

**Quyền riêng tư:**

- Không có telemetry, không gửi dữ liệu ra ngoài trừ những gì bạn bật: đồng bộ MongoDB Atlas hoặc Bot Telegram.
- Mật khẩu trong Kho mật khẩu được mã hóa bằng AES-256-GCM.
- Token Telegram và chuỗi kết nối đám mây được mã hóa bằng Windows DPAPI; các khóa `state.*` không bao giờ nằm trong file xuất.
- Đồng bộ MongoDB Atlas (tùy chọn): **Công cụ > Cài đặt > Đồng bộ đám mây**, đọc `MONGODB_URI` từ file `.env`. Proxy công ty được tự phát hiện.

## Kiến trúc

```
┌──────────────────────── App (vỏ MFC) ────────────────────────┐
│ COneSelfApp · CMainFrame · NavPane · khay hệ thống · badge    │
└───────────────────────────────┬──────────────────────────────┘
                                │
┌─────────────────────────── Core ─────────────────────────────┐
│ CoreHost: SQLite · Migration · Backup · EventBus · Settings   │
│ Reminder · JSON import/export · CloudSync · TelegramBot       │
│ ModuleRegistry ──tạo──▶ IModule                               │
└───────────────────────────────▲──────────────────────────────┘
                                │ CHỈ qua Core/Sdk/*.h
┌────────────────────────── Modules ───────────────────────────┐
│ Planner · Calendar · Finance · Budget · Savings · Debts · ... │
│ mỗi module: Repository → Service → View → JSON               │
└───────────────────────────────────────────────────────────────┘
```

Nguyên tắc cốt lõi:

1. **Lõi không biết module.** Module chỉ include `Core/Sdk/` và chính nó. Giao tiếp giữa module qua **EventBus**, không gọi chéo.
2. **Mỗi module tự quản lý schema.** Migration theo từng module, chạy khi khởi động, có sao lưu trước.
3. **Một connection SQLite trên UI thread.** WAL, `foreign_keys=ON`. Luồng nền (ví dụ bot Telegram) gửi thông điệp về luồng chính trước khi chạm dữ liệu.
4. **Lỗi là exception + RAII**, bắt ở ranh giới UI để một module hỏng không kéo sập ứng dụng.
5. **Tiền là số nguyên đơn vị đồng; ngày là ISO `YYYY-MM-DD`** kèm độ chính xác (`day/month/quarter/year`).

Ví dụ nguyên tắc 1: Bot Telegram nằm ở lõi và chỉ phát/nhận sự kiện chung (`telegram.message.received`, `telegram.send`). Module Thu-Chi tự đăng ký xử lý các sự kiện đó mà không biết Telegram tồn tại.

Tài liệu đầy đủ: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Viết module mới

1. Tạo `Modules/<Tên>/` gồm các file `.cpp/.h`, `<Tên>.rc` và `<Tên>Res.h` dùng dải ID riêng (xem `ARCHITECTURE.md`, mục 8.2).
2. Kế thừa `IModule` (`Core/Sdk/IModule.h`), cài `GetId()`, `GetDisplayName()`, tạo view...
3. Thêm một dòng vào file `.cpp` của module:

   ```cpp
   ONE_REGISTER_MODULE(TênModule)
   ```

4. Thêm các file vào `OneSelf.vcxproj`, trong một `ItemGroup` riêng ở phần "Modules".
5. Chạy `tools\check_deps.ps1` để chắc chắn không phá quy tắc phụ thuộc.

Module mẫu để tham khảo: `Modules/Planner/`.

## Cấu trúc thư mục

```
OneSelf/
├── Core/            Lõi: SDK (Core/Sdk), dịch vụ, UI dùng chung
├── Modules/         Các module (Planner, Finance, Budget, ...)
├── seed/            Dữ liệu mẫu nhập qua Tệp > Nhập JSON
├── docs/            BUILD.md, ARCHITECTURE.md, file import mẫu
├── tools/           check_deps.ps1, make_icon.py
├── third_party/     SQLite, nlohmann/json
├── res/             Icon, tài nguyên chung
└── OneSelf.sln
```

## Đóng góp

Mọi đóng góp đều được hoan nghênh: báo lỗi, ý tưởng, tài liệu, module mới.

1. **Mở issue** mô tả vấn đề hoặc đề xuất trước khi làm việc lớn. Bug nên có: phiên bản Windows, các bước tái hiện, nội dung log (xem [mục Dữ liệu](#dữ-liệu-sao-lưu-và-quyền-riêng-tư)).
2. **Fork** repo và tạo nhánh riêng: `feature/ten-tinh-nang` hoặc `fix/ten-loi`.
3. **Viết code** theo quy ước:
   - C++17, namespace `one::` cho lõi; mỗi module một namespace riêng.
   - Nguồn mã hóa **UTF-8** (`/utf-8`); chuỗi giao diện bằng tiếng Việt.
   - Không phá quy tắc phụ thuộc: chạy `tools\check_deps.ps1`.
   - Build sạch cả **Debug** và **Release**, không thêm cảnh báo mới.
4. **Commit** rõ ràng, một thay đổi một mục đích.
5. **Mở Pull Request** về nhánh `master`, nêu cái gì đổi, vì sao, và cách kiểm tra.

> ⚠️ **Không bao giờ commit** token, mật khẩu, chuỗi kết nối MongoDB, file `.env` hay `oneself.db` của bạn.

## Lộ trình

- [ ] Lệnh tra số dư qua bot Telegram (`/sodu`)
- [ ] Plugin DLL cho module bên thứ ba (SDK `Core/Sdk` đã tách sẵn)
- [ ] Gói cài đặt và bản phát hành dựng sẵn
- [ ] Giao diện đa ngôn ngữ

Ý tưởng khác? Mở một issue.

## Giấy phép

Dự án **chưa khai báo giấy phép**. Mặc định, mọi quyền thuộc về tác giả; người khác chưa được phép sao chép, sửa đổi hay phân phối lại.

Nếu bạn là chủ dự án và muốn mở nguồn cho cộng đồng, hãy chọn một giấy phép (gợi ý: [MIT](https://choosealicense.com/licenses/mit/) hoặc [GPL-3.0](https://choosealicense.com/licenses/gpl-3.0/)), thêm file `LICENSE` ở thư mục gốc rồi sửa mục này cho khớp.

---

<div align="center">

Làm bằng C++, cà phê và nhu cầu quản lý bản thân. ⭐ Nếu thấy hữu ích, hãy cho dự án một sao.

</div>
