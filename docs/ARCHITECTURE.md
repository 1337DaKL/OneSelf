# OneSelf — Thiết kế kiến trúc (Mục 1)

> OneSelf là ứng dụng quản lý cá nhân dạng **nền tảng module** (ý tưởng "LifeHub"), viết bằng C++17/MFC trên Windows.
> Tài liệu này là **bản thiết kế**, chưa có code triển khai. Các khối code dưới đây chỉ là *khai báo interface* để chốt hợp đồng giữa lõi và module.

---

## 0. Các quyết định chính

| Chủ đề | Quyết định | Lý do |
|---|---|---|
| Tên sản phẩm / project | `OneSelf` (giữ project wizard có sẵn trong thư mục này, chuyển từ dialog-based sang MDI) | Theo yêu cầu |
| Namespace C++ | `one::` | Ngắn, không trùng `std`/`os` |
| Khung UI | `CWinAppEx` + `CMDIFrameWndEx`, MDI tabbed groups, **menu + toolbar** (chưa dùng ribbon) | Ribbon cần XML/resource riêng và khó cho module tự góp nút; menu + dải nút trong từng view đơn giản hơn. Có thể đổi sang ribbon sau mà không ảnh hưởng module |
| Điều hướng | `CDockablePane` chứa `CTreeCtrl` (không dùng OutlookBar) | Cây cho phép module có nút con (mỗi kế hoạch, mỗi quỹ…) |
| Tab module | **Không dùng Doc/View**. Một lớp `CModuleChildFrame : CMDIChildWndEx` dùng chung, chứa `CWnd` do module tạo | Module không phải khai báo `CDocTemplate`; lõi không biết lớp view cụ thể |
| Ranh giới lõi ↔ module | Module **chỉ** `#include` các header trong `Core/Sdk/` (interface thuần ảo + kiểu giá trị header-only) | Đúng nguyên tắc 3; đồng thời là "SDK" cho plugin DLL sau này, không cần export class từ exe |
| Đăng ký module | Macro `ONE_REGISTER_MODULE(PlannerModule)` – **một dòng** trong file của chính module | Không sửa lõi, không sửa module khác |
| CSDL | Một file SQLite, một connection, chạy trên UI thread. WAL, `foreign_keys=ON` | App đơn người dùng, dữ liệu nhỏ; tránh phức tạp đa luồng |
| Lỗi | Exception (`one::DbError`, `one::ImportError`…) + RAII; bắt ở ranh giới UI (`Ui().RunGuarded`), ở EventBus và khi khởi tạo module | Code nghiệp vụ gọn; một module lỗi không kéo sập app |
| Tiền | `INTEGER` đơn vị **đồng** (không dùng số thực) | Chính xác tuyệt đối |
| Ngày | `TEXT` ISO `YYYY-MM-DD` + cột `*_precision` (`day/month/quarter/year`) | Hỗ trợ "12/2026–3/2027" mà vẫn sắp xếp/so sánh được |
| Định danh | Mỗi bản ghi chính có `id INTEGER PK` (nội bộ) + `uid TEXT UNIQUE` (ổn định, dùng trong JSON và liên kết chéo module) | Nhập/xuất JSON idempotent, liên kết không phụ thuộc id tự tăng |
| Liên kết chéo module | Chuỗi tham chiếu `"<module>:<loại>:<uid>"`, ví dụ `planner:item:ms-ram`, phân giải qua `IEntityResolver` | Không phụ thuộc cứng; module đích tắt thì chỉ hiện "(không khả dụng)" |
| Mã hóa | Nguồn biên dịch `/utf-8`; `.rc` lưu UTF-8 với `#pragma code_page(65001)`; DB & JSON UTF-8; CSV UTF-8 có BOM | Tiếng Việt hiển thị đúng ở mọi chỗ |

---

## 1. Kiến trúc tổng thể

```
┌───────────────────────────────── App (vỏ MFC) ──────────────────────────────────────┐
│ COneSelfApp : CWinAppEx            CMainFrame : CMDIFrameWndEx                       │
│                                      ├─ CNavPane : CDockablePane (CTreeCtrl)          │
│                                      ├─ CMFCMenuBar, CMFCToolBar, CMFCStatusBar       │
│                                      ├─ CTrayIcon (Shell_NotifyIcon)                  │
│                                      └─ CModuleChildFrame : CMDIChildWndEx ──sở hữu──▶ IModuleView
│ Các view/dialog của lõi: CDashboardView, CSettingsSheet, CImportExportDlg,           │
│                          CFirstRunDlg, CHistoryDlg, CLookupEditorDlg                 │
└──────────────────────────────────────┬──────────────────────────────────────────────┘
                                       │ dùng
┌────────────────────────────────── Core ▼────────────────────────────────────────────┐
│ CoreHost  (sở hữu mọi service, điều phối vòng đời)                                    │
│  ├─ SqliteDatabase : IDatabase      ├─ MigrationRunner      ├─ BackupService          │
│  ├─ EventBus : IEventBus            ├─ SettingsStore        ├─ ReminderService        │
│  ├─ ChangeLog                       ├─ Logger               ├─ TrayNotifier           │
│  ├─ JsonPortService (nhập/xuất)     ├─ EntityResolver       ├─ UiServices             │
│  ├─ ModuleRegistry ──tạo──▶ IModule  (factory tĩnh; sau này thêm PluginLoader)        │
│  └─ ModuleContext : ICoreServices   (mỗi module một instance, đã gắn moduleId)        │
│ UI dùng chung: ChartRenderer (GDI+), CChartCtrl : IChartView, WidgetRenderer,         │
│                CsvExporter, CLookupEditorDlg (sửa danh mục), CHistoryDlg              │
└──────────────────────────────────────▲──────────────────────────────────────────────┘
                                       │ CHỈ qua Core/Sdk/*.h
┌──────────────────────────────── Modules ────────────────────────────────────────────┐
│ PlannerModule   FinanceModule   StudyModule   NotesModule   (… module tương lai)     │
│ Bên trong mỗi module (quy ước, không bắt buộc):                                       │
│   Repository (SQL thuần)  →  Service (luật nghiệp vụ, ghi lịch sử, phát event)        │
│   →  Views (MFC)  +  Widgets (IDashboardWidget)  +  Json (import/export)              │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

**Quy tắc phụ thuộc (bất biến):**

1. `Modules/X` → chỉ được include `Core/Sdk/*` và file trong chính `Modules/X`.
2. `Modules/X` **không bao giờ** include `Modules/Y`. Giao tiếp với Y chỉ qua EventBus hoặc chuỗi tham chiếu + `IEntityResolver`.
3. `Core` không include bất kỳ file nào trong `Modules/`.
4. App shell chỉ biết `IModule`/`IModuleView`, không biết `PlannerModule`.

(Bước 1 sẽ kèm một script nhỏ `tools/check_deps.ps1` grep các `#include` sai quy tắc, chạy được như pre-build event.)

**Tách lớp trong module** để logic test được mà không cần MFC: `Repository` và `Service` chỉ dùng STL + SDK; chỉ `Views/` mới dùng MFC. Các phép tính như % hoàn thành, streak, làm tròn IELTS, chia lương nằm trong class thuần C++.

---

## 2. Cấu trúc thư mục

### 2.1 Mã nguồn

Giữ các file vỏ app ở gốc (như wizard tạo ra, để Resource Editor của VS dùng thoải mái), thêm thư mục con:

```
OneSelf/
├─ OneSelf.sln, OneSelf.vcxproj(.filters)
├─ OneSelf.h/.cpp          COneSelfApp : CWinAppEx   (thay cho bản dialog hiện tại)
├─ MainFrm.h/.cpp          CMainFrame
├─ ModuleChildFrm.h/.cpp   CModuleChildFrame
├─ NavPane.h/.cpp          CNavPane
├─ TrayIcon.h/.cpp
├─ pch.h/.cpp, framework.h, targetver.h
├─ OneSelf.rc, Resource.h, res/            ← resource của LÕI (dải ID 1000–1999)
│
├─ Core/
│  ├─ Sdk/                 ← "public API" duy nhất module được thấy
│  │   ├─ SdkVersion.h        #define ONE_SDK_API_VERSION 1
│  │   ├─ IModule.h  IModuleView.h  ICoreServices.h
│  │   ├─ IDatabase.h  Transaction.h  Migration.h
│  │   ├─ IEventBus.h  Event.h
│  │   ├─ ISettings.h  INotifier.h  IReminderService.h  ILogger.h  IChangeLog.h
│  │   ├─ IUiServices.h  IEntityResolver.h  ITableSource.h
│  │   ├─ Dashboard.h      (IDashboardWidget + StatCard/ShortList/MiniChart)
│  │   ├─ ChartModel.h     (kiểu dữ liệu biểu đồ, header-only)
│  │   ├─ ModuleRegistration.h  (macro ONE_REGISTER_MODULE)
│  │   ├─ Json.h           (alias nlohmann::json + helper đọc/ghi wstring, Date, màu)
│  │   ├─ Text.h           (ToUtf8/FromUtf8, NewUid)
│  │   ├─ Date.h           (one::Date: parse/format, AddMonths, precision)
│  │   └─ Errors.h         (DbError, ImportError, ModuleError)
│  ├─ Data/       SqliteDatabase.*, SqliteStatement.*, MigrationRunner.*, BackupService.*
│  ├─ Services/   CoreHost.*, ModuleContext.*, EventBus.*, SettingsStore.*, ReminderService.*,
│  │              ChangeLog.*, Logger.*, TrayNotifier.*, JsonPortService.*, EntityResolver.*, UiServices.*
│  ├─ Registry/   ModuleRegistry.*, PluginLoader.* (giai đoạn sau)
│  └─ UI/         ChartRenderer.*, ChartCtrl.*, WidgetRenderer.*, DashboardView.*, CsvExporter.*,
│                 LookupEditorDlg.*, HistoryDlg.*, SettingsSheet.*, ImportExportDlg.*, FirstRunDlg.*
│
├─ Modules/
│  ├─ Planner/
│  │   ├─ PlannerModule.h/.cpp      (IModule + ONE_REGISTER_MODULE)
│  │   ├─ PlannerMigrations.cpp
│  │   ├─ Model/PlannerTypes.h      (struct Plan, PlanItem, Status…)
│  │   ├─ Repo/PlannerRepository.*
│  │   ├─ Service/PlannerService.*, ProgressCalculator.*
│  │   ├─ Json/PlannerJson.*
│  │   ├─ Views/PlannerView.*, PlanTreePane.*, PlanListPane.*, TimelineCtrl.*,
│  │   │        ItemEditDlg.*, ShiftDatesDlg.*, PlannerSettingsPage.*
│  │   ├─ Widgets/PlannerWidgets.*
│  │   └─ Planner.rc + PlannerRes.h (dải ID 2000–2999)
│  ├─ Finance/   (cấu trúc tương tự, dải 3000–3999)
│  ├─ Study/     (dải 4000–4999)
│  └─ Notes/     (dải 5000–5999)
│
├─ third_party/
│  ├─ sqlite/   sqlite3.c, sqlite3.h      (amalgamation, biên dịch dạng C, không PCH)
│  └─ nlohmann/ json.hpp
├─ seed/        plan_2026_2029.json, finance.json, study.json
├─ plugins/     (trống – dành cho DLL sau này)
├─ tests/       OneSelf.Tests (tùy chọn: test logic thuần – migration, streak, chia lương…)
├─ tools/       check_deps.ps1
└─ docs/        ARCHITECTURE.md
```

Mỗi module có **file `.rc` riêng** (`Planner.rc` + `PlannerRes.h`). VS cho phép nhiều `.rc` trong một project, linker gộp lại; vì mỗi module dùng dải ID riêng nên không đụng nhau. Nhờ vậy thêm module **không phải sửa `OneSelf.rc`**.

> **Lưu ý icon của module:** không khai báo `ICON` trong `.rc` của module. Mỗi `.rc` đánh số các ảnh con của ICON từ 1, nên hai file cùng có ICON sẽ trùng resource khi link (lỗi CVT1100). Module nhúng file `.ico` dạng `RCDATA` rồi tải bằng `one::LoadIcoResource()` (`Core/Sdk/ResourceIcon.h`).

### 2.2 Khi chạy

```
<thư mục exe>\OneSelf.exe
<thư mục exe>\seed\*.json          (post-build copy)
<thư mục exe>\plugins\*.dll        (sau này)

%APPDATA%\OneSelf\oneself.db       (CSDL)
%APPDATA%\OneSelf\backups\         (sao lưu tự động/thủ công, giữ N bản)
%APPDATA%\OneSelf\logs\oneself-YYYYMMDD.log
```

Chế độ portable: nếu cạnh exe có file `portable.flag` thì dữ liệu nằm ở `<thư mục exe>\data\`.

---

## 3. Interface của lõi (Core/Sdk)

> Chỉ là khai báo để chốt hợp đồng; triển khai ở Bước 1.

### 3.1 IModule

```cpp
namespace one {

struct NavNode {                       // nút con trên cây điều hướng
    std::wstring key;                  // vd L"plan:plan-2026-2029"
    std::wstring text;
    int          iconIndex = -1;       // -1 = dùng icon module
    std::vector<NavNode> children;
};

struct ViewRequest {                   // yêu cầu mở view
    std::wstring navKey;               // rỗng = view mặc định của module
    Json         args;                 // tham số tùy ý (vd chọn sẵn 1 item)
};

class IModule {
public:
    virtual ~IModule() = default;

    // ---- Nhận diện
    virtual std::wstring GetId() const = 0;            // "planner": bất biến, = tiền tố bảng = khóa JSON
    virtual std::wstring GetDisplayName() const = 0;   // L"Kế hoạch"
    virtual HICON        GetIcon(int cxIcon) const = 0;
    virtual int          GetDefaultOrder() const { return 100; }
    virtual int          GetResourceBase() const = 0;  // 2000 cho Planner… (để lõi kiểm tra trùng dải)

    // ---- Vòng đời (lõi gọi theo đúng thứ tự này)
    virtual std::vector<Migration> GetMigrations() const = 0;   // 1. lõi chạy migration
    virtual void Initialize(ICoreServices* core) = 0;           // 2. module lưu con trỏ, đăng ký reminder…
    virtual void Shutdown() {}                                  // 3. trước khi đóng DB

    // ---- Giao diện
    virtual std::vector<NavNode> GetNavNodes() { return {}; }
    virtual std::unique_ptr<IModuleView> CreateView(CWnd* parent, const ViewRequest& req) = 0;
    virtual std::vector<std::unique_ptr<IDashboardWidget>> GetDashboardWidgets() { return {}; }
    virtual std::unique_ptr<CPropertyPage> GetSettingsPage() { return nullptr; }

    // ---- Dữ liệu
    virtual void ImportJson(const Json& data, const ImportOptions& opt, ImportReport& report) = 0;
    virtual Json ExportJson(const ExportOptions& opt) = 0;
    virtual IEntityProvider* GetEntityProvider() { return nullptr; }   // cho liên kết chéo module

    // ---- Sự kiện & nhắc nhở
    virtual std::vector<std::string> GetSubscribedTopics() const { return {}; } // vd {"planner.item.*"}
    virtual void OnEvent(const Event& e) {}
    // Lõi hỏi ngay trước khi bắn nhắc nhở; trả false để bỏ qua (vd đã học hôm nay rồi)
    virtual bool OnReminderDue(const ReminderInfo& r, std::wstring& messageInOut) { return true; }
};
}
```

### 3.2 IModuleView

```cpp
class IModuleView {
public:
    virtual ~IModuleView() = default;
    virtual CWnd*         GetWnd() = 0;                 // cửa sổ con, CModuleChildFrame đặt nó lấp đầy client
    virtual std::wstring  GetTitle() const = 0;         // tiêu đề tab
    virtual void          OnActivated() {}              // tab được chọn
    virtual bool          CanClose() { return true; }   // đang sửa dở → hỏi
    virtual void          Reload() {}                   // sau nhập JSON / khôi phục
    virtual ITableSource* GetExportTable() { return nullptr; }   // cho lệnh "Xuất CSV"
};
```

`CModuleChildFrame` sở hữu `IModuleView` (unique_ptr), override `OnCmdMsg` để chuyển lệnh menu/phím tắt cho `GetWnd()` → module xử lý lệnh của mình bằng message map bình thường. Định danh tab = `moduleId + navKey`; mở lại cùng khóa thì kích hoạt tab cũ.

### 3.3 ICoreServices (mỗi module nhận một instance riêng, đã gắn moduleId)

```cpp
class ICoreServices {
public:
    virtual ~ICoreServices() = default;
    virtual int                ApiVersion() const = 0;
    virtual const std::wstring& ModuleId() const = 0;
    virtual IDatabase&         Db() = 0;
    virtual IEventBus&         Events() = 0;
    virtual ISettings&         Settings() = 0;     // key-value đã scope theo module
    virtual INotifier&         Notifier() = 0;
    virtual IReminderService&  Reminders() = 0;    // đã scope theo module
    virtual IChangeLog&        History() = 0;      // đã scope theo module
    virtual ILogger&           Log() = 0;
    virtual IUiServices&       Ui() = 0;
    virtual IEntityResolver&   Entities() = 0;
};
```

### 3.4 Database

```cpp
class IStatement {                                   // RAII: hủy = sqlite3_finalize
public:
    virtual ~IStatement() = default;
    virtual IStatement& Bind(int idx, std::nullptr_t) = 0;
    virtual IStatement& Bind(int idx, int64_t v) = 0;
    virtual IStatement& Bind(int idx, double v) = 0;
    virtual IStatement& Bind(int idx, std::wstring_view v) = 0;    // tự chuyển UTF-8
    virtual IStatement& BindUtf8(int idx, std::string_view v) = 0;
    virtual bool         Step() = 0;          // true: có dòng; false: xong; lỗi: throw DbError
    virtual void         Reset() = 0;         // reset + clear bindings để chạy lại
    virtual bool         IsNull(int col) const = 0;
    virtual int64_t      GetInt64(int col) const = 0;
    virtual double       GetDouble(int col) const = 0;
    virtual std::wstring GetText(int col) const = 0;               // từ UTF-8
    virtual std::string  GetUtf8(int col) const = 0;
};

class IDatabase {
public:
    virtual ~IDatabase() = default;
    virtual std::unique_ptr<IStatement> Prepare(std::string_view sqlUtf8) = 0;
    virtual void    Exec(std::string_view sqlUtf8) = 0;       // script nhiều câu, không tham số
    virtual int64_t LastInsertId() const = 0;
    virtual int     Changes() const = 0;
    virtual void    Begin() = 0;       // lồng nhau → SAVEPOINT tự động
    virtual void    Commit() = 0;
    virtual void    Rollback() = 0;
    virtual bool    InTransaction() const = 0;
};

class Transaction {                    // header-only
public:
    explicit Transaction(IDatabase& db) : db_(db) { db_.Begin(); }
    void Commit() { db_.Commit(); done_ = true; }
    ~Transaction() { if (!done_) try { db_.Rollback(); } catch (...) {} }
private:
    IDatabase& db_; bool done_ = false;
};
```

Header-only có thêm helper template `Bind(idx, std::optional<T>)`, `BindDate`, `GetOptional<T>` để code module ngắn gọn. Tất cả giá trị luôn đi qua `sqlite3_bind_*`, **không bao giờ** ghép chuỗi SQL.

### 3.5 Migration

```cpp
struct Migration {
    int          version;          // 1, 2, 3… tăng dần. KHÔNG sửa migration đã phát hành, chỉ thêm mới
    std::wstring description;
    std::string  sql;              // UTF-8, có thể nhiều câu
    std::function<void(IDatabase&)> code;   // tùy chọn: biến đổi dữ liệu phức tạp sau phần sql
};
```

### 3.6 EventBus

```cpp
struct Event {
    std::string  topic;            // "<module>.<thực thể>.<động từ>", vd "planner.item.completed"
    std::wstring source;           // module phát
    Json         payload;          // dữ liệu tùy ý, luôn có "uid" nếu nói về một thực thể
};

class Subscription { /* RAII: hủy = tự hủy đăng ký (header-only, giữ std::function unsubscribe) */ };

class IEventBus {
public:
    virtual ~IEventBus() = default;
    // pattern hỗ trợ "*" ở cuối: "planner.*", "*"
    virtual Subscription Subscribe(std::string pattern, std::function<void(const Event&)> handler) = 0;
    virtual void Publish(Event e) = 0;   // đồng bộ trên UI thread
    virtual void Post(Event e) = 0;      // bất đồng bộ: xếp hàng, xử lý ở vòng message kế tiếp
};
```

Luật của bus:
- **Phát sau commit**: nếu `Publish` được gọi khi DB đang trong transaction, bus giữ event lại; commit ngoài cùng thì phát, rollback thì bỏ. Module không cần tự nhớ thứ tự.
- Mỗi handler được bọc try/catch; lỗi chỉ ghi log + đánh dấu module, không làm hỏng handler khác.
- Chống đệ quy vô hạn: độ sâu publish lồng nhau tối đa 8.
- Module nhận event qua `OnEvent` (lõi tự đăng ký theo `GetSubscribedTopics()`), hoặc tự `Subscribe` (ví dụ view muốn tự làm mới).

Topic của lõi: `core.app.started`, `core.app.closing`, `core.day.changed` (qua nửa đêm), `core.data.imported`, `core.db.restored`, `core.module.enabled`, `core.module.disabled`, `core.reminder.fired`.

### 3.7 Các service còn lại

```cpp
class ISettings {                      // bảng core_settings, đã scope moduleId
    virtual std::wstring GetString(std::string_view key, std::wstring_view def) = 0;
    virtual int64_t      GetInt   (std::string_view key, int64_t def) = 0;
    virtual bool         GetBool  (std::string_view key, bool def) = 0;
    virtual Json         GetJson  (std::string_view key, const Json& def) = 0;
    virtual void Set(std::string_view key, std::wstring_view v) = 0;   // + các overload int/bool/Json
};

class INotifier {
    virtual void Notify(std::wstring_view title, std::wstring_view text,
                        NotifyLevel level = NotifyLevel::Info,
                        const std::optional<OpenTarget>& onClick = std::nullopt) = 0;
};

struct ReminderSpec {
    std::wstring refKey;           // duy nhất trong module, vd L"item:ms-ram:due-3d"
    std::wstring title, message;
    enum class Kind { Once, Daily, Weekly, Monthly, BeforeDue } kind;
    Date         date;             // Once / BeforeDue: ngày đích; Monthly: lấy ngày trong tháng
    int          minuteOfDay = 9 * 60;
    uint8_t      weekdays = 0;     // Weekly: bitmask T2..CN
    int          leadDays = 0;     // BeforeDue: nhắc trước N ngày
    OpenTarget   onClick;          // {moduleId, ViewRequest}
    bool         enabled = true;
};
class IReminderService {
    virtual void Upsert(const ReminderSpec&) = 0;      // idempotent theo (moduleId, refKey)
    virtual void Remove(std::wstring_view refKey) = 0;
    virtual void RemoveByPrefix(std::wstring_view prefix) = 0;
};

class IChangeLog {
    virtual BatchScope BeginBatch(std::wstring_view description) = 0;   // RAII, gom nhiều thay đổi
    virtual void Record(std::wstring_view entityType, std::wstring_view entityUid, ChangeAction action,
                        std::wstring_view field = {}, std::wstring_view oldValue = {},
                        std::wstring_view newValue = {}) = 0;
    virtual std::vector<ChangeEntry> Query(const ChangeQuery&) = 0;
};

class IUiServices {   // Bước 1 có: OpenView, RefreshNav, SetStatusText, RunGuarded, ShowError, MainWindow.
                      // Các hàm còn lại được thêm ở bước dùng đến chúng.
    virtual void OpenView(std::wstring_view moduleId, const ViewRequest&) = 0;
    virtual void RefreshNav() = 0;                                       // module có nút con thay đổi
    virtual void SetStatusText(std::wstring_view) = 0;
    virtual bool RunGuarded(std::wstring_view actionName, const std::function<void()>&) = 0;
    virtual IChartView* CreateChart(CWnd* parent, UINT ctrlId, const CRect& rc) = 0;
    virtual void ExportCsv(ITableSource&, std::wstring_view suggestedName) = 0;
    virtual bool EditLookup(const LookupDescriptor&) = 0;   // dialog sửa danh mục dùng chung
    virtual void ShowHistory(const ChangeQuery&) = 0;       // dialog lịch sử dùng chung
    virtual std::optional<Date> PickDate(CWnd* owner, std::optional<Date> initial) = 0;
};

struct EntityInfo { std::wstring title, subtitle, statusText; bool done = false; bool archived = false; };
class IEntityProvider {                 // module tự cài nếu cho phép module khác liên kết tới
    virtual std::optional<EntityInfo> Describe(std::wstring_view type, std::wstring_view uid) = 0;
    virtual std::optional<std::wstring> PickEntity(CWnd* owner, std::wstring_view type) = 0; // trả uid
    virtual void Open(std::wstring_view type, std::wstring_view uid) = 0;
};
class IEntityResolver {                 // lõi điều phối tới provider của module đích
    virtual std::optional<EntityInfo>   Describe(std::wstring_view ref) = 0;  // "planner:item:ms-ram"
    virtual std::optional<std::wstring> Pick(CWnd* owner, std::wstring_view moduleId, std::wstring_view type) = 0;
    virtual void Open(std::wstring_view ref) = 0;
    virtual std::vector<std::wstring> AvailableTargets() = 0;   // module nào đang có provider
};

class ITableSource {                    // nguồn dữ liệu cho "Xuất CSV"
    virtual std::vector<std::wstring> Columns() = 0;
    virtual size_t RowCount() = 0;
    virtual std::wstring Cell(size_t row, size_t col) = 0;
};
// Có sẵn adapter: one::ListCtrlTableSource(CListCtrl&) → module chỉ cần trả về adapter.
```

### 3.8 Dashboard widget (khai báo, lõi vẽ)

Module **không tự vẽ** widget; module chỉ trả dữ liệu, lõi vẽ thống nhất:

```cpp
struct StatCard  { std::wstring value, caption, delta; COLORREF accent; double progress = -1; /*0..1*/ };
struct ListRow   { std::wstring text, detail; COLORREF marker; std::wstring key; bool warn = false; };
struct ShortList { std::vector<ListRow> rows; std::wstring emptyText; };
struct MiniChart { ChartModel model; };
using WidgetContent = std::variant<StatCard, ShortList, MiniChart>;

enum class WidgetSize { Small /*1x1*/, Wide /*2x1*/, Large /*2x2*/ };

class IDashboardWidget {
public:
    virtual ~IDashboardWidget() = default;
    virtual std::wstring Id() const = 0;                       // duy nhất trong module
    virtual std::wstring Title() const = 0;
    virtual WidgetSize   Size() const { return WidgetSize::Small; }
    virtual std::vector<std::string> RefreshTopics() const = 0;  // event nào làm widget cần tải lại
    virtual WidgetContent Build() = 0;                         // truy vấn DB, trả dữ liệu
    virtual void OnClick(const std::wstring& rowKey) {}        // thường: Ui().OpenView(...)
};
```

### 3.9 ChartModel (dùng chung cho CChartCtrl và widget)

```cpp
enum class SeriesKind { Line, Bar, Step, Area };
enum class AxisKind   { Date, Category, Number };
enum class ValueFmt   { Number, MoneyVnd /* hiển thị 6,5tr */, Score, Minutes, Percent, Seconds /* 1h30p05s */ };

struct ChartPoint  { double x; double y; std::wstring label; };   // x = Date::ToSerial() với trục ngày
struct ChartSeries { std::wstring name; COLORREF color; SeriesKind kind; std::vector<ChartPoint> pts;
                     bool dashed = false; bool markers = true; };
struct TargetLine  { double y; std::wstring label; COLORREF color; };     // đường mục tiêu ngang
struct XMarker     { double x; std::wstring label; COLORREF color; };     // mốc thời gian dọc
struct ChartModel  { std::wstring title; AxisKind xAxis = AxisKind::Date; ValueFmt yFmt = ValueFmt::Number;
                     std::optional<double> yMin, yMax; std::vector<ChartSeries> series;
                     std::vector<TargetLine> targets; std::vector<XMarker> markers; };
```

`ChartRenderer::Draw(Gdiplus::Graphics&, const CRect&, const ChartModel&)` là hàm vẽ thuần (không trạng thái). `CChartCtrl` là `CWnd` bọc renderer: double-buffer, tooltip điểm gần chuột, tự co giãn. Widget `MiniChart` dùng cùng renderer ở chế độ thu gọn.

---

## 4. Vòng đời ứng dụng

### 4.1 Khởi động

```
 1. Mutex đơn instance "Local\OneSelf.SingleInstance" → nếu đã chạy: gửi lệnh "hiện cửa sổ" rồi thoát
 2. GdiplusStartup, CWinAppEx init, visual manager
 3. Xác định thư mục dữ liệu; nếu có oneself.db.restore (khôi phục đang chờ) → hoán đổi file
 4. Mở DB, PRAGMA (WAL, foreign_keys, busy_timeout); chạy migration của LÕI (module "core")
 5. ModuleRegistry: tạo instance từ mọi factory đã đăng ký (tĩnh; sau này + plugin)
    - kiểm tra trùng GetId() và trùng dải resource → báo lỗi, bỏ module vi phạm
 6. Đọc core_modules: module mới → thêm dòng enabled=1 (plugin: enabled=0 cho đến khi bật tay)
 7. Với mỗi module ĐANG BẬT, theo thứ tự:
       a. có migration chờ? → sao lưu DB (backups/pre-migrate-…) một lần → chạy migration
       b. Initialize(context)
       c. lỗi ở a/b → ghi log, đánh dấu module "lỗi", app tiếp tục chạy không có module đó
 8. Tạo CMainFrame, CNavPane (nút "Tổng quan" + nút từng module + GetNavNodes())
 9. Mở lại các tab của phiên trước (core.session.openTabs), mặc định mở "Tổng quan"
10. Lần chạy đầu (DB mới, có thư mục seed) → CFirstRunDlg: "Nạp dữ liệu mẫu?" kèm checkbox từng file
11. ReminderService chạy (timer 30 giây); gom các nhắc nhở bị lỡ khi app tắt thành 1 balloon
12. Publish "core.app.started"; nếu có tham số /tray → không hiện cửa sổ, chỉ hiện biểu tượng tròn nhỏ ở góc dưới phải màn hình (CCornerBadge, ShowCornerBadge); bấm vào mới mở ứng dụng
```

### 4.2 Tắt

`core.app.closing` → hỏi `CanClose()` từng tab → lưu danh sách tab mở → `Shutdown()` các module theo thứ tự ngược → sao lưu tự động nếu bản gần nhất > 24h → đóng DB → GdiplusShutdown.

### 4.3 Bật/tắt module trong Cài đặt

- **Tắt**: đóng các tab của module, hủy đăng ký event, `Shutdown()`, ẩn khỏi cây và dashboard, nhắc nhở của module tạm dừng. **Dữ liệu giữ nguyên.**
- **Bật**: chạy migration còn thiếu → `Initialize()` → hiện lại.

---

## 5. Luồng sự kiện — ví dụ

### 5.1 Đánh dấu task "Xong"

```
PlannerView ──(người dùng chọn trạng thái "Xong")──▶ PlannerService::SetStatus(uid, "done")
   ├─ Transaction tx(db)
   ├─ Repository.UpdateStatus(...)  + completed_at = now
   ├─ History.Record("item", uid, Update, "status", "Đang làm", "Xong")
   ├─ Events.Publish("planner.item.completed", {uid, planUid, kind, title})   ← bị GIỮ vì đang trong tx
   ├─ Reminders.RemoveByPrefix(L"item:" + uid)
   └─ tx.Commit()  ──▶ bus phát event đang giữ:
         ├─ DashboardView     : widget có RefreshTopics "planner.*" → tải lại (gộp trong 300 ms)
         ├─ PlannerView khác  : (tab timeline đang mở) Reload phần liên quan
         └─ FinanceModule::OnEvent (đăng ký "planner.item.completed")
               → có khoản chi lớn dự kiến linked_ref = "planner:item:<uid>"?
               → có: balloon "Mốc 'Mua RAM' đã xong — ghi nhận giao dịch chi 6.500.000đ?"
                     (click → mở Finance, form giao dịch điền sẵn)
```

Planner **không biết** Finance tồn tại; Finance chỉ biết tên topic và định dạng chuỗi tham chiếu.

### 5.2 Ghi nhật ký học

```
StudyService::LogSession → tx → insert study_sessions → Publish("study.session.logged",
      {uid, subjectUid, date, seconds, todaySeconds, streak}) → commit
   ├─ Dashboard: widget "Chuỗi ngày học", "Thời gian học 14 ngày" làm mới
   └─ (nhắc học 21:00 hôm nay) → khi đến giờ, lõi gọi StudyModule::OnReminderDue → đã học → trả false → không nhắc
```

### 5.3 Nhập JSON

```
Menu Tệp → Nhập dữ liệu từ JSON → CImportExportDlg (chọn file, chế độ Gộp/Thay thế, "Xem trước")
JsonPortService:
   1. Đọc + parse file (UTF-8, chấp nhận BOM); kiểm tra "format"/"formatVersion"
   2. Sao lưu DB tự động
   3. Transaction toàn cục (mọi module trong file — nguyên tử: lỗi 1 chỗ là rollback hết)
   4. Với mỗi khóa trong "modules": tìm module theo id
        - không có / đang tắt → cảnh báo, bỏ qua
        - "settings" (nếu có) → lõi tự ghi vào core_settings của module
        - module->ImportJson(data, opt, report)
   5. Xem trước (dryRun) → rollback và hiện báo cáo: "Thêm 24, cập nhật 3, xóa 0, 0 lỗi"
      Thật → commit → Publish("core.data.imported", {modules:[...]})
   6. Mọi view đang mở → Reload(); cây điều hướng → RefreshNav()
```

---

## 6. Database & migration

### 6.1 Quy ước chung

- Tên bảng: `<tiền tố module>_<tên>`: `core_*`, `plan_*`, `fin_*`, `study_*`, `notes_*`. Bảng hệ thống bắt đầu bằng `_`.
- Mọi bảng chính: `id INTEGER PRIMARY KEY`, `uid TEXT NOT NULL UNIQUE`, `created_at`, `updated_at` (ISO local time).
- Ngày: `TEXT 'YYYY-MM-DD'`; thời điểm: `TEXT 'YYYY-MM-DDTHH:MM:SS'`.
- Tiền: `INTEGER` (đồng). Điểm thi: `REAL`. Màu: `INTEGER` (0xRRGGBB).
- Thứ tự sắp xếp: `sort_order INTEGER` cách nhau 1024 để kéo thả chỉ cập nhật 1 dòng; hết khe thì đánh số lại cả nhóm.
- Khóa ngoại khai báo đầy đủ; xóa cha → `ON DELETE CASCADE` hoặc `RESTRICT` tùy ngữ nghĩa (ghi rõ ở từng bảng).
- PRAGMA: `journal_mode=WAL`, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=3000`.
- Biên dịch sqlite3.c với `SQLITE_DQS=0`, `SQLITE_DEFAULT_FOREIGN_KEYS=1`, `SQLITE_OMIT_DEPRECATED`.

### 6.2 MigrationRunner

```sql
CREATE TABLE _schema_versions (
    module_id   TEXT PRIMARY KEY,
    version     INTEGER NOT NULL,
    updated_at  TEXT NOT NULL
);
CREATE TABLE _migration_log (
    id          INTEGER PRIMARY KEY,
    module_id   TEXT NOT NULL,
    version     INTEGER NOT NULL,
    description TEXT,
    applied_at  TEXT NOT NULL
);
```

Thuật toán cho mỗi module:

```
current = SELECT version FROM _schema_versions WHERE module_id=? (không có → 0)
maxCode = max(version trong GetMigrations())
if current > maxCode:  → DB mới hơn code (đã dùng bản app mới hơn) → KHÔNG đụng, tắt module, báo người dùng
kiểm tra danh sách version liên tục 1..maxCode, không trùng (sai → lỗi lập trình, assert)
for m in migrations where m.version > current (tăng dần):
    Transaction tx
    db.Exec(m.sql); if (m.code) m.code(db)
    UPSERT _schema_versions(module_id, m.version); INSERT _migration_log
    tx.Commit()
```

Migration **chỉ thêm** (CREATE TABLE / ALTER TABLE ADD COLUMN / tạo bảng mới rồi chép dữ liệu). Không bao giờ sửa một migration đã phát hành → nâng cấp app không mất dữ liệu. Trước khi chạy bất kỳ migration nào trên DB đã có dữ liệu, lõi sao lưu file DB.

### 6.3 Bảng của lõi (module id `core`)

```sql
CREATE TABLE core_modules (
    module_id   TEXT PRIMARY KEY,
    enabled     INTEGER NOT NULL DEFAULT 1,
    sort_order  INTEGER NOT NULL,
    source      TEXT NOT NULL DEFAULT 'builtin'      -- 'builtin' | 'plugin:<tên file>'
);

CREATE TABLE core_settings (
    module_id   TEXT NOT NULL,                       -- 'core' cho cài đặt chung
    key         TEXT NOT NULL,
    value       TEXT,
    PRIMARY KEY (module_id, key)
);

CREATE TABLE core_reminders (
    id            INTEGER PRIMARY KEY,
    module_id     TEXT NOT NULL,
    ref_key       TEXT NOT NULL,
    title         TEXT NOT NULL,
    message       TEXT,
    kind          TEXT NOT NULL CHECK (kind IN ('once','daily','weekly','monthly','before_due')),
    target_date   TEXT,
    minute_of_day INTEGER NOT NULL DEFAULT 540,
    weekdays      INTEGER NOT NULL DEFAULT 0,
    lead_days     INTEGER NOT NULL DEFAULT 0,
    open_target   TEXT,                              -- JSON {module, navKey, args}
    enabled       INTEGER NOT NULL DEFAULT 1,
    next_fire_at  TEXT,                              -- lõi tự tính lại sau mỗi lần bắn / sửa
    last_fired_at TEXT,
    UNIQUE (module_id, ref_key)
);
CREATE INDEX ix_core_reminders_next ON core_reminders(enabled, next_fire_at);

CREATE TABLE core_change_log (
    id           INTEGER PRIMARY KEY,
    batch_id     TEXT,                               -- gom các thay đổi cùng một thao tác
    batch_desc   TEXT,                               -- "Dời giai đoạn 2 thêm 2 tháng"
    module_id    TEXT NOT NULL,
    entity_type  TEXT NOT NULL,                      -- 'item', 'plan', 'fund'…
    entity_uid   TEXT NOT NULL,
    action       TEXT NOT NULL CHECK (action IN ('create','update','delete','archive','restore','import','move')),
    field        TEXT,
    old_value    TEXT,
    new_value    TEXT,
    changed_at   TEXT NOT NULL,
    changed_by   TEXT NOT NULL                       -- tên user Windows, hoặc 'import' / 'system'
);
CREATE INDEX ix_core_change_entity ON core_change_log(module_id, entity_type, entity_uid, changed_at);
```

### 6.4 Module Kế hoạch (`plan_*`)

```sql
-- Danh mục tự định nghĩa
CREATE TABLE plan_statuses (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, color INTEGER,
    category TEXT NOT NULL CHECK (category IN ('todo','doing','done','deferred','cancelled')),
    is_default INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
);
-- category là "ngữ nghĩa" để tính % và quá hạn; tên hiển thị thì người dùng đặt tùy ý.

CREATE TABLE plan_priorities (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, level INTEGER NOT NULL, color INTEGER
);

CREATE TABLE plan_tags (                                       -- "mảng": Học, Tiền…
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, color INTEGER, sort_order INTEGER NOT NULL
);

CREATE TABLE plan_item_kinds (                                 -- loại mục: phase/goal/task/milestone/track/career_stage
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, icon INTEGER,
    allow_children  INTEGER NOT NULL DEFAULT 1,
    is_point        INTEGER NOT NULL DEFAULT 0,                -- mốc: chỉ có 1 ngày (due)
    counts_progress INTEGER NOT NULL DEFAULT 1,                -- có tính vào % không
    sort_order INTEGER NOT NULL
);

-- Kế hoạch & phiên bản
CREATE TABLE plan_plans (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    title TEXT NOT NULL, description TEXT,
    start_date TEXT, start_precision TEXT NOT NULL DEFAULT 'day',
    end_date   TEXT, end_precision   TEXT NOT NULL DEFAULT 'day',
    state TEXT NOT NULL DEFAULT 'active' CHECK (state IN ('active','archived')),
    version_no INTEGER NOT NULL DEFAULT 1,
    previous_plan_id INTEGER REFERENCES plan_plans(id) ON DELETE SET NULL,
    archived_at TEXT, archive_note TEXT,
    sort_order INTEGER NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);

-- Cây mục (một bảng cho mọi cấp: giai đoạn, mục tiêu, task, mốc…)
CREATE TABLE plan_items (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    plan_id   INTEGER NOT NULL REFERENCES plan_plans(id) ON DELETE CASCADE,
    parent_id INTEGER REFERENCES plan_items(id) ON DELETE CASCADE,
    kind_id   INTEGER NOT NULL REFERENCES plan_item_kinds(id),
    title TEXT NOT NULL, description TEXT, criteria TEXT,     -- criteria: "chỉ mua nếu ≤ 6,5tr"
    start_date TEXT, start_precision TEXT NOT NULL DEFAULT 'day',
    due_date   TEXT, due_precision   TEXT NOT NULL DEFAULT 'day',
    status_id   INTEGER NOT NULL REFERENCES plan_statuses(id),
    priority_id INTEGER REFERENCES plan_priorities(id),
    weight REAL NOT NULL DEFAULT 1,                            -- trọng số khi tính % của cha
    progress_manual INTEGER,                                   -- 0..100, tùy chọn cho mục đang làm
    origin_uid TEXT,                                           -- uid của mục ở phiên bản kế hoạch trước
    sort_order INTEGER NOT NULL,
    completed_at TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);
CREATE INDEX ix_plan_items_tree   ON plan_items(plan_id, parent_id, sort_order);
CREATE INDEX ix_plan_items_due    ON plan_items(due_date);
CREATE INDEX ix_plan_items_origin ON plan_items(origin_uid);

CREATE TABLE plan_item_tags (
    item_id INTEGER NOT NULL REFERENCES plan_items(id) ON DELETE CASCADE,
    tag_id  INTEGER NOT NULL REFERENCES plan_tags(id)  ON DELETE CASCADE,
    PRIMARY KEY (item_id, tag_id)
);

CREATE TABLE plan_item_links (                                 -- liên kết sang module khác (không FK)
    id INTEGER PRIMARY KEY,
    item_id INTEGER NOT NULL REFERENCES plan_items(id) ON DELETE CASCADE,
    ref TEXT NOT NULL,                                         -- "study:exam:toeic"
    relation TEXT NOT NULL DEFAULT 'related'                   -- 'target' | 'related' | 'funds'
);
```

**Quy tắc nghiệp vụ (trong `PlannerService`/`ProgressCalculator`):**

- *% của mục lá*: category `done` → 100; `cancelled` → loại khỏi phép tính; còn lại → `progress_manual` hoặc 0.
- *% của mục cha* = trung bình có trọng số (`weight`) các con không bị loại và có `counts_progress=1`.
- *% theo tháng* = số mục có hạn trong tháng đã `done` / tổng mục có hạn trong tháng (trừ `cancelled`).
- *Quá hạn*: `due_date < hôm nay` và category ∉ {done, cancelled}. Hạn có độ chính xác tháng được hiểu là ngày cuối tháng.
- *Kéo thả*: đổi `parent_id` + `sort_order` (kiểm tra không kéo vào chính con cháu mình, kiểm tra `allow_children`), ghi lịch sử action `move`.
- *Dời hàng loạt N tháng*: chọn một mục (vd giai đoạn) → dời mục đó và toàn bộ con cháu; `Date::AddMonths` kẹp cuối tháng (31/1 + 1 tháng = 28/29/2); một batch lịch sử duy nhất "Dời … thêm N tháng"; có xem trước.
- *Lưu trữ & tạo phiên bản mới*: trong một transaction: tạo `plan_plans` mới (`version_no+1`, `previous_plan_id` = cũ), sao chép sâu cây mục với uid mới và `origin_uid` = uid cũ, kế hoạch cũ `state='archived'` (chỉ đọc trong UI). Tham chiếu chéo cũ (`planner:item:<uid cũ>`) được `IEntityProvider` tự chuyển hướng tới mục mới nhất theo chuỗi `origin_uid`.
- *Nhắc nhở*: mỗi mục có hạn và chưa xong → reminder `before_due` (số ngày nhắc trước cấu hình được, mặc định 7 và 1 ngày).

### 6.5 Module Tài chính (`fin_*`)

Mô hình: **quỹ** là các "túi tiền" (gồm cả ví chi tiêu chính). Lương vào ví chính; "Chia lương" tạo các giao dịch chuyển từ ví chính sang quỹ tiết kiệm theo các khoản ngân sách có phân bổ. Khoản ngân sách không có phân bổ = khoản chi tiêu (tiền ở lại ví chính, theo dõi chi thực tế so với ngân sách).

```sql
CREATE TABLE fin_funds (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('wallet','saving')),
    color INTEGER, target_amount INTEGER,                      -- mục tiêu số dư (có thể NULL)
    opening_balance INTEGER NOT NULL DEFAULT 0, opening_date TEXT NOT NULL,
    archived INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL,
    created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);

CREATE TABLE fin_income_sources (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('salary','bonus','freelance','other')),
    default_fund_id INTEGER NOT NULL REFERENCES fin_funds(id),
    active INTEGER NOT NULL DEFAULT 1
);
CREATE TABLE fin_income_rates (                                -- lịch sử mức lương
    id INTEGER PRIMARY KEY,
    source_id INTEGER NOT NULL REFERENCES fin_income_sources(id) ON DELETE CASCADE,
    amount INTEGER NOT NULL, effective_from TEXT NOT NULL, note TEXT,
    UNIQUE (source_id, effective_from)
);   -- mức áp dụng tại ngày D = bản ghi có effective_from lớn nhất ≤ D

CREATE TABLE fin_budget_items (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, color INTEGER,
    active INTEGER NOT NULL DEFAULT 1, sort_order INTEGER NOT NULL
);
CREATE TABLE fin_budget_amounts (                              -- lịch sử số tiền/tháng
    id INTEGER PRIMARY KEY,
    budget_item_id INTEGER NOT NULL REFERENCES fin_budget_items(id) ON DELETE CASCADE,
    amount INTEGER NOT NULL, effective_from TEXT NOT NULL,
    UNIQUE (budget_item_id, effective_from)
);
CREATE TABLE fin_budget_allocations (                          -- khoản này chuyển vào quỹ nào
    id INTEGER PRIMARY KEY,
    budget_item_id INTEGER NOT NULL REFERENCES fin_budget_items(id) ON DELETE CASCADE,
    fund_id INTEGER NOT NULL REFERENCES fin_funds(id),
    mode TEXT NOT NULL CHECK (mode IN ('fixed','percent','remainder')),
    value INTEGER NOT NULL DEFAULT 0,                          -- fixed: đồng; percent: 0..100; remainder: bỏ qua
    sort_order INTEGER NOT NULL
);

CREATE TABLE fin_transactions (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    txn_date TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('income','expense','transfer')),
    amount INTEGER NOT NULL CHECK (amount > 0),
    from_fund_id INTEGER REFERENCES fin_funds(id),
    to_fund_id   INTEGER REFERENCES fin_funds(id),
    budget_item_id   INTEGER REFERENCES fin_budget_items(id),
    income_source_id INTEGER REFERENCES fin_income_sources(id),
    description TEXT, batch_uid TEXT,                          -- batch_uid: nhóm giao dịch của 1 lần chia lương
    created_at TEXT NOT NULL, updated_at TEXT NOT NULL,
    CHECK ( (kind='income'   AND to_fund_id IS NOT NULL AND from_fund_id IS NULL)
         OR (kind='expense'  AND from_fund_id IS NOT NULL AND to_fund_id IS NULL)
         OR (kind='transfer' AND from_fund_id IS NOT NULL AND to_fund_id IS NOT NULL AND from_fund_id <> to_fund_id) )
);
CREATE INDEX ix_fin_txn_date ON fin_transactions(txn_date);

CREATE TABLE fin_salary_splits (                               -- chống chia lương 2 lần trong 1 tháng
    id INTEGER PRIMARY KEY,
    period TEXT NOT NULL,                                      -- 'YYYY-MM'
    income_source_id INTEGER NOT NULL REFERENCES fin_income_sources(id),
    income_amount INTEGER NOT NULL, batch_uid TEXT NOT NULL, executed_at TEXT NOT NULL,
    UNIQUE (period, income_source_id)
);

CREATE TABLE fin_savings_plans (                               -- đường kế hoạch tích lũy
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, color INTEGER,
    scope TEXT NOT NULL CHECK (scope IN ('fund','all_saving','all')),
    fund_id INTEGER REFERENCES fin_funds(id)                   -- khi scope='fund'
);
CREATE TABLE fin_savings_plan_points (
    id INTEGER PRIMARY KEY,
    plan_id INTEGER NOT NULL REFERENCES fin_savings_plans(id) ON DELETE CASCADE,
    point_date TEXT NOT NULL, target_amount INTEGER NOT NULL,
    UNIQUE (plan_id, point_date)
);

CREATE TABLE fin_planned_expenses (                            -- khoản chi lớn dự kiến
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    title TEXT NOT NULL,
    estimated_amount INTEGER, max_amount INTEGER,
    due_date TEXT, due_precision TEXT NOT NULL DEFAULT 'day',
    fund_id INTEGER REFERENCES fin_funds(id),
    status TEXT NOT NULL DEFAULT 'planned' CHECK (status IN ('planned','done','cancelled')),
    linked_ref TEXT,                                           -- "planner:item:ms-ram" (không FK)
    transaction_id INTEGER REFERENCES fin_transactions(id) ON DELETE SET NULL,
    note TEXT, sort_order INTEGER NOT NULL
);

CREATE VIEW fin_v_fund_balances AS
SELECT f.id, f.uid, f.name, f.kind, f.target_amount,
       f.opening_balance
     + COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.to_fund_id   = f.id), 0)
     - COALESCE((SELECT SUM(amount) FROM fin_transactions t WHERE t.from_fund_id = f.id), 0) AS balance
FROM fin_funds f;
```

**"Chia lương tháng này"**: kỳ = tháng hiện tại; nếu đã có `fin_salary_splits` cho kỳ → báo và dừng. Thu nhập = mức lương hiệu lực. Dialog xem trước liệt kê: (1) giao dịch thu vào ví chính; (2) với mỗi khoản ngân sách có phân bổ: số tiền khoản đó (theo `fin_budget_amounts` hiệu lực) chia cho các quỹ theo `fixed` → `percent` → `remainder`; (3) phần chi tiêu ở lại ví; (4) "chưa phân bổ" nếu tổng ngân sách ≠ thu nhập (cảnh báo nếu vượt). Xác nhận → 1 transaction, 1 `batch_uid`, publish `finance.salary.split`.

**Biểu đồ tích lũy**: series 1 = đường kế hoạch (nối các điểm `fin_savings_plan_points`, nét đứt); series 2 = số dư thực tế cuối mỗi tháng của phạm vi tương ứng; `TargetLine` = mục tiêu quỹ nếu xem 1 quỹ.

### 6.6 Module Học tập (`study_*`)

```sql
CREATE TABLE study_subjects (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL, color INTEGER,
    daily_goal_minutes INTEGER,
    archived INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
);

CREATE TABLE study_sessions (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    session_date TEXT NOT NULL,
    subject_id INTEGER NOT NULL REFERENCES study_subjects(id),
    seconds INTEGER NOT NULL CHECK (seconds > 0),   -- migration v2: đổi từ minutes (nhân 60); học 1 giây cũng là học
    note TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);
CREATE INDEX ix_study_sessions_date ON study_sessions(session_date);

CREATE TABLE study_exams (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    subject_id INTEGER REFERENCES study_subjects(id),
    total_mode TEXT NOT NULL CHECK (total_mode IN ('sum','average','ielts_band','manual')),
    total_min REAL NOT NULL, total_max REAL NOT NULL, total_step REAL NOT NULL,
    target_total REAL, target_date TEXT,
    description TEXT, archived INTEGER NOT NULL DEFAULT 0, sort_order INTEGER NOT NULL
);
CREATE TABLE study_exam_skills (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    exam_id INTEGER NOT NULL REFERENCES study_exams(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    score_min REAL NOT NULL, score_max REAL NOT NULL, score_step REAL NOT NULL,
    target_score REAL, sort_order INTEGER NOT NULL
);
CREATE TABLE study_attempts (
    id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
    exam_id INTEGER NOT NULL REFERENCES study_exams(id) ON DELETE CASCADE,
    attempt_date TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('mock','official')),
    total_override REAL,                                       -- khi chỉ biết điểm tổng
    source TEXT, note TEXT, created_at TEXT NOT NULL
);
CREATE TABLE study_attempt_scores (
    attempt_id INTEGER NOT NULL REFERENCES study_attempts(id) ON DELETE CASCADE,
    skill_id   INTEGER NOT NULL REFERENCES study_exam_skills(id) ON DELETE CASCADE,
    score REAL NOT NULL,
    PRIMARY KEY (attempt_id, skill_id)
);
```

- `total_mode`: `sum` (TOEIC), `average`, `ielts_band` (trung bình 4 kỹ năng, làm tròn theo luật IELTS: phần lẻ .25 → .5, .75 → lên 1), `manual` (chỉ nhập tổng).
- **Streak** (cài đặt module, không hard-code): `streak.maxMissedDays` = 1, `streak.minSeconds` = 1 (cài đặt cũ `streak.minMinutes` vẫn được hiểu nếu chưa có minSeconds).
  ```
  active(d) = tổng giây ngày d ≥ minSeconds
  bắt đầu từ hôm nay; nếu hôm nay chưa học thì bắt đầu từ hôm qua (ngày chưa kết thúc không tính là bỏ)
  streak = 0; gap = 0
  lùi từng ngày: active → streak++, gap = 0
                 không  → gap++; nếu gap > maxMissedDays → dừng
  ```
  Kết quả: số ngày có học trong chuỗi hiện tại (và chuỗi dài nhất). Mặc định: bỏ 1 ngày vẫn giữ, bỏ 2 ngày liên tiếp về 0.
- **Nhắc học**: `reminder.enabled`, `reminder.time` = "21:00", `reminder.skipIfStudied` = true → reminder `daily`; `OnReminderDue` trả false nếu đã học đủ.
- **Biểu đồ điểm**: mỗi kỹ năng một series + series tổng; `TargetLine` = `target_total` (và từng kỹ năng nếu có); điểm thi thật vẽ marker đặc, thi thử marker rỗng.

### 6.7 Module Ghi chú (`notes_*`) — xem mục 10.

### 6.9 Tài chính — bổ sung (migration v2)

- **Thống kê**: trang "Thống kê" gom thu/chi theo ngày / tuần (T2–CN) / tháng / năm (`Core/Sdk/Period.h`), biểu đồ cột thu–chi + đường chênh lệch, bảng theo kỳ và chi theo khoản ngân sách của kỳ được chọn.
- **Chia lương sửa được từng lần**: hộp thoại chia lương cho sửa thu nhập kỳ này, số tiền/nơi chuyển từng dòng, thêm/xóa dòng; "Như tháng trước" (lưu ở cài đặt `split.last.<nguồn>`), "Theo ngân sách". Chỉ áp dụng cho lần chia đó.
- **Sổ tiết kiệm** (`fin_deposits`): chỉ ghi chép & thống kê — nơi gửi, có/không kỳ hạn, gốc, lãi suất %/năm, kỳ hạn, ngày gửi, cách lĩnh lãi, tự tái tục, quỹ, tất toán (lãi thực nhận, tùy chọn ghi giao dịch thu). Lãi ước tính = gốc × lãi suất × số ngày / 365. Nhắc trước đáo hạn 7 ngày, 1 ngày, đúng ngày. JSON: `data.deposits[]`.

### 6.10 Kho mật khẩu (`vault_*`)

- Khóa = PBKDF2-HMAC-SHA256(mật khẩu chủ, salt 16 B, 600.000 vòng); mỗi mục = base64(nonce 12 B | AES-256-GCM | tag 16 B), AAD = `vault:item:<uid>`; `vault_meta` giữ salt, số vòng, verifier. Không lưu mật khẩu chủ; quên = mất dữ liệu.
- Tự khóa sau 5 phút không thao tác (cài đặt `autoLockMinutes`), khi đóng tab/thoát app; chép mật khẩu → clipboard tự xóa sau 30 s và không vào lịch sử clipboard; sai mật khẩu ≥ 3 lần → chờ tăng dần.
- Xuất/nhập JSON và đồng bộ đám mây chỉ chứa dữ liệu đã mã hóa; không cho xuất CSV.

### 6.11 Ăn uống (`meals_*`)

- `meals_dishes` (món, bữa phù hợp, giá ước tính, lưu ý) sửa qua hộp thoại danh mục chung; `meals_plan` (ngày, bữa, món, giá, đã ăn).
- Ngân sách/ngày (mặc định 100.000 đ) chia sáng 25% / trưa 40% / tối 35%; sinh thực đơn cho khoảng ngày + bữa + thứ được chọn, ưu tiên món trong ngân sách bữa và không lặp trong 2 ngày.
- Seed `seed/meals.json`: món gợi ý cho người có một thận (nêm nhạt, đạm vừa phải, không đồ chế biến sẵn, tránh khế) — kèm lưu ý không thay thế tư vấn bác sĩ.

### 6.12 Lịch (`cal_events`)

- Ngày đặc biệt một lần / hằng năm dương lịch / hằng năm âm lịch (âm lịch Việt Nam, thuật toán Hồ Ngọc Đức, `LunarCalendar.cpp`). Lưới tháng hiển thị ngày âm; nhắc trước N ngày, hôm trước và đúng ngày; đồng bộ lại nhắc khi sang ngày mới. Seed `seed/calendar.json`: các ngày lễ.

### 6.13 Nhật ký & cảm xúc (`journal_entries`)

- Mỗi ngày: tâm trạng 1–5, 3 điều biết ơn, bài học, nhật ký tự do; biểu đồ tâm trạng 30 ngày, chuỗi ngày viết; nhắc 22:00 (bỏ qua nếu đã viết).

### 6.8 Module Checklist (`checklist_*`)

Checklist theo ngày (thói quen / việc lặp lại), có nhắc buổi sáng và cảnh báo buổi tối.

```sql
CREATE TABLE checklist_items (
    id, uid UNIQUE, title, note,
    repeat     TEXT CHECK (repeat IN ('daily','weekly','once')),
    weekdays   INTEGER DEFAULT 127,     -- bit0 = Thứ Hai ... bit6 = Chủ nhật (repeat = 'weekly')
    once_date  TEXT,                    -- repeat = 'once'
    due_minute INTEGER,                 -- hạn trong ngày (phút từ 0h), NULL = cả ngày
    active, start_date,                 -- start_date: không tính thống kê trước ngày này
    sort_order, created_at, updated_at);
CREATE TABLE checklist_checks (item_id → checklist_items ON DELETE CASCADE, check_date, checked_at,
    PRIMARY KEY (item_id, check_date));
```

- **Đánh dấu**: một dòng `checklist_checks` = việc đã xong trong ngày đó; không cho đánh dấu ngày tương lai.
- **Thống kê**: % hoàn thành theo ngày (30 ngày), chuỗi ngày xong 100% (ngày không có việc không làm đứt chuỗi; hôm nay chưa xong thì đếm từ hôm qua).
- **Nhắc nhở** (cài đặt `remind.*`): `morning` (mặc định 07:30, báo hôm nay có việc gì), `evening` (mặc định 21:00, cảnh báo việc còn dở — xong hết thì không báo), `item:<uid>` cho việc có giờ hạn (chỉ báo nếu chưa tích). Nội dung tính lúc bắn trong `OnReminderDue`.
- **Event**: `checklist.item.created/updated/deleted/moved`, `checklist.check.changed`, `checklist.settings.changed`, `checklist.imported`.
- **JSON** (`seed/checklist.json`): `items[]` (`id`, `title`, `note`, `repeat`, `days` ["T2".."CN"], `date`, `due` "HH:MM", `active`, `start`) và `checks[]` (`item`, `date`, `at`).

---

## 7. Định dạng JSON

### 7.1 Vỏ chung (mọi file nhập/xuất/seed)

```json
{
  "format": "oneself-data",
  "formatVersion": 1,
  "exportedAt": "2026-11-20T21:05:00",
  "app": "OneSelf 0.1",
  "modules": {
    "planner": { "dataVersion": 1, "settings": { }, "data": { } },
    "finance": { "dataVersion": 1, "settings": { }, "data": { } }
  }
}
```

- `modules.<id>` khớp `IModule::GetId()`. File có thể chứa một hoặc nhiều module (seed tách 3 file; "Xuất ra JSON" mặc định xuất tất cả vào 1 file, có thể chọn module).
- `dataVersion`: phiên bản định dạng *dữ liệu của module* (độc lập với schema DB). Module tự nâng cấp JSON cũ khi nhập.
- `settings`: lõi tự nhập/xuất (key-value), module không phải làm gì. Khóa bắt đầu bằng `state.` là trạng thái nội bộ (ví dụ "đã báo quá hạn hôm nay"), không được xuất.
- Thứ tự trường được giữ nguyên khi đọc/ghi (`one::Json` = `nlohmann::ordered_json`), nên file xuất ra dễ sửa bằng tay.
- `data`: chỉ module hiểu.

**Quy ước trong `data`:**

| Quy ước | Ý nghĩa |
|---|---|
| `"id"` | = `uid` trong DB. Seed dùng id dễ đọc (`"ms-ram"`); id tạo trong app là UUID |
| Ngày | `"2027-03-31"` (ngày), `"2027-03"` (tháng), `"2027-Q1"` (quý), `"2029"` (năm). Ở trường *bắt đầu* hiểu là ngày đầu kỳ, ở trường *hạn* là ngày cuối kỳ; độ chính xác được lưu để hiển thị lại đúng |
| Tiền | số nguyên đồng: `19000000` |
| Màu | `"#RRGGBB"` |
| Tham chiếu trong cùng module | bằng `id` (vd `"status": "doing"`, `"tags": ["hoc"]`) |
| Tham chiếu chéo module | `"<module>:<loại>:<id>"` (vd `"planner:item:ms-ram"`) |
| Trường không biết | bỏ qua + cảnh báo (cho phép file mới hơn nạp vào app cũ ở mức tối thiểu) |

**Chế độ nhập:**
- **Gộp (mặc định)**: upsert theo `id`; mục có trong DB nhưng không có trong file → giữ nguyên. Dùng cho vòng "xuất → sửa file → nạp lại".
- **Thay thế**: xóa toàn bộ dữ liệu của module rồi nạp (có sao lưu tự động + hỏi xác nhận).
- **Xem trước**: chạy toàn bộ trong transaction rồi rollback, chỉ hiện báo cáo.
- Kiểm tra chặt: tham chiếu không tồn tại, ngày sai, giá trị ngoài thang → **lỗi** kèm đường dẫn JSON, ví dụ `planner.data.plans[0].items[2].children[1].due: ngày không hợp lệ "2027-13-01"`. Có lỗi → không ghi gì.
- Mọi thay đổi do nhập được ghi vào `core_change_log` với `changed_by='import'`.

### 7.2 Planner — `seed/plan_2026_2029.json` (trích, file đầy đủ ở Bước 3)

```json
{
  "format": "oneself-data",
  "formatVersion": 1,
  "modules": {
    "planner": {
      "dataVersion": 1,
      "settings": { "reminder.leadDays": [7, 1] },
      "data": {
        "catalogs": {
          "statuses": [
            { "id": "todo",      "name": "Chưa làm", "category": "todo",      "color": "#9AA0A6", "default": true },
            { "id": "doing",     "name": "Đang làm", "category": "doing",     "color": "#1A73E8" },
            { "id": "done",      "name": "Xong",     "category": "done",      "color": "#188038" },
            { "id": "deferred",  "name": "Hoãn",     "category": "deferred",  "color": "#F9AB00" },
            { "id": "cancelled", "name": "Hủy",      "category": "cancelled", "color": "#D93025" }
          ],
          "priorities": [
            { "id": "high",   "name": "Cao",        "level": 3, "color": "#D93025" },
            { "id": "normal", "name": "Bình thường", "level": 2, "color": "#1A73E8" },
            { "id": "low",    "name": "Thấp",       "level": 1, "color": "#9AA0A6" }
          ],
          "tags": [
            { "id": "hoc",      "name": "Học",                 "color": "#1A73E8" },
            { "id": "viec",     "name": "Việc & kỹ năng",      "color": "#9334E6" },
            { "id": "tien",     "name": "Tiền",                "color": "#188038" },
            { "id": "gia-dinh", "name": "Người yêu & gia đình", "color": "#E52592" }
          ],
          "kinds": [
            { "id": "phase",        "name": "Giai đoạn",        "allowChildren": true },
            { "id": "goal",         "name": "Mục tiêu",         "allowChildren": true },
            { "id": "task",         "name": "Task",             "allowChildren": true },
            { "id": "milestone",    "name": "Mốc",              "allowChildren": false, "isPoint": true },
            { "id": "track",        "name": "Lộ trình",         "allowChildren": true,  "countsProgress": false },
            { "id": "career_stage", "name": "Chặng sự nghiệp",  "allowChildren": true,  "countsProgress": false }
          ]
        },
        "plans": [
          {
            "id": "plan-2026-2029",
            "title": "Kế hoạch 2026–2029",
            "start": "2026-11", "end": "2029-12",
            "state": "active", "version": 1,
            "items": [
              {
                "id": "ms-ram", "kind": "milestone", "title": "Mua RAM",
                "due": "2026-11-27", "criteria": "Chỉ mua nếu giá ≤ 6.500.000đ",
                "status": "todo", "priority": "normal", "tags": ["tien"]
              },
              {
                "id": "ph1", "kind": "phase", "title": "Giai đoạn 1 — Lấy điều kiện ra trường",
                "start": "2026-12", "due": "2027-03", "status": "todo", "tags": ["hoc"],
                "children": [
                  {
                    "id": "g-toeic-450", "kind": "goal", "title": "Đạt TOEIC ≥ 450",
                    "due": "2027-03-31", "status": "todo", "priority": "high", "tags": ["hoc"],
                    "links": [ { "ref": "study:exam:toeic", "relation": "target" } ]
                  },
                  {
                    "id": "ms-toeic", "kind": "milestone", "title": "Có chứng chỉ TOEIC ≥ 450",
                    "due": "2027-03-31", "status": "todo", "tags": ["hoc"]
                  }
                ]
              },
              {
                "id": "ph2", "kind": "phase", "title": "Giai đoạn 2 — Tốt nghiệp, chuẩn bị nền",
                "start": "2027-04", "due": "2027-09",
                "children": [
                  {
                    "id": "ms-2027-09", "kind": "milestone",
                    "title": "Tốt nghiệp + nộp hồ sơ thạc sĩ + build xong PC",
                    "due": "2027-09-30", "tags": ["hoc", "tien"],
                    "links": [ { "ref": "finance:planned:pc-build", "relation": "funds" } ]
                  }
                ]
              },
              { "id": "ph3", "kind": "phase", "title": "Giai đoạn 3 — Thạc sĩ năm 1, IELTS, chuyển việc",
                "start": "2027-10", "due": "2028-12", "children": [ "…" ] },
              { "id": "ph4", "kind": "phase", "title": "Giai đoạn 4 — Hoàn thiện",
                "start": "2029-01", "due": "2029-12", "children": [ "…" ] },
              {
                "id": "career", "kind": "track", "title": "Lộ trình sự nghiệp", "tags": ["viec"],
                "children": [
                  { "id": "cs-bkav",  "kind": "career_stage", "title": "Bkav",                         "status": "doing" },
                  { "id": "cs-mssp",  "kind": "career_stage", "title": "MSSP / doanh nghiệp có SOC",   "status": "todo",
                    "description": "Quyết định chuyển ở mốc 30/6/2028" },
                  { "id": "cs-bank",  "kind": "career_stage", "title": "Ngân hàng",                    "status": "todo",
                    "description": "Dài hạn, chưa đặt mốc" }
                ]
              }
            ]
          }
        ]
      }
    }
  }
}
```

Mặc định khi thiếu trường: `status` = trạng thái `default`, `priority` = không có, `tags` = []. Thứ tự trong mảng = `sort_order`. Kế hoạch đã lưu trữ khi xuất có thêm `"previousPlan": "<id>"`, `"archivedAt"`, và mỗi mục có `"origin"`.

### 7.3 Finance — `seed/finance.json` (trích)

```json
"finance": {
  "dataVersion": 1,
  "data": {
    "currency": "VND",
    "funds": [
      { "id": "vi-chinh", "name": "Ví chính", "kind": "wallet", "color": "#5F6368", "openingBalance": 0,        "openingDate": "2026-12-01" },
      { "id": "du-phong", "name": "Dự phòng", "kind": "saving", "color": "#D93025", "openingBalance": 10000000, "openingDate": "2026-12-01", "target": 30000000 },
      { "id": "hoc",      "name": "Học",      "kind": "saving", "color": "#1A73E8", "openingBalance": 0,        "openingDate": "2026-12-01" },
      { "id": "pc",       "name": "PC",       "kind": "saving", "color": "#9334E6", "openingBalance": 0,        "openingDate": "2026-12-01" },
      { "id": "tich-luy", "name": "Tích lũy", "kind": "saving", "color": "#188038", "openingBalance": 0,        "openingDate": "2026-12-01" }
    ],
    "incomeSources": [
      { "id": "luong", "name": "Lương", "kind": "salary", "fund": "vi-chinh",
        "rates": [ { "from": "2026-12-01", "amount": 19000000 } ] }
    ],
    "budgetItems": [
      { "id": "sinh-hoat", "name": "Sinh hoạt", "amounts": [ { "from": "2026-12-01", "amount": 5000000 } ] },
      { "id": "nguoi-yeu", "name": "Người yêu", "amounts": [ { "from": "2026-12-01", "amount": 2000000 } ] },
      { "id": "bo-me",     "name": "Bố mẹ",     "amounts": [ { "from": "2026-12-01", "amount": 1000000 } ] },
      { "id": "ca-nhan",   "name": "Cá nhân",   "amounts": [ { "from": "2026-12-01", "amount": 1000000 } ] },
      { "id": "de-danh",   "name": "Để dành",   "amounts": [ { "from": "2026-12-01", "amount": 10000000 } ],
        "allocations": [ { "fund": "tich-luy", "mode": "remainder" } ] }
    ],
    "savingsPlans": [
      { "id": "tl-tong", "name": "Kế hoạch tích lũy", "scope": "all_saving",
        "points": [ { "date": "2026-12-01", "amount": 10000000 } ] }
    ],
    "plannedExpenses": [
      { "id": "ram",      "title": "RAM",      "estimated": 6500000, "max": 6500000, "due": "2026-11-27",
        "fund": "pc", "link": "planner:item:ms-ram" },
      { "id": "pc-build", "title": "Build PC", "due": "2027-09", "fund": "pc", "link": "planner:item:ms-2027-09" }
    ],
    "transactions": []
  }
}
```

### 7.4 Study — `seed/study.json` (trích)

```json
"study": {
  "dataVersion": 1,
  "settings": { "streak.maxMissedDays": 1, "streak.minSeconds": 1,
                "reminder.enabled": true, "reminder.time": "21:00", "reminder.skipIfStudied": true },
  "data": {
    "subjects": [
      { "id": "toeic",     "name": "TOEIC",     "color": "#1A73E8" },
      { "id": "ielts",     "name": "IELTS",     "color": "#E37400" },
      { "id": "blue-team", "name": "Blue team", "color": "#188038" },
      { "id": "thac-si",   "name": "Thạc sĩ",   "color": "#9334E6" }
    ],
    "exams": [
      { "id": "toeic", "name": "TOEIC Listening & Reading", "subject": "toeic",
        "totalMode": "sum", "total": { "min": 10, "max": 990, "step": 5 },
        "target": 450, "targetDate": "2027-03-31",
        "skills": [
          { "id": "listening", "name": "Listening", "min": 5, "max": 495, "step": 5 },
          { "id": "reading",   "name": "Reading",   "min": 5, "max": 495, "step": 5 }
        ] },
      { "id": "ielts", "name": "IELTS Academic", "subject": "ielts",
        "totalMode": "ielts_band", "total": { "min": 0, "max": 9, "step": 0.5 },
        "target": 6.5, "targetDate": "2028-06-30",
        "skills": [
          { "id": "listening", "name": "Listening", "min": 0, "max": 9, "step": 0.5 },
          { "id": "reading",   "name": "Reading",   "min": 0, "max": 9, "step": 0.5 },
          { "id": "writing",   "name": "Writing",   "min": 0, "max": 9, "step": 0.5 },
          { "id": "speaking",  "name": "Speaking",  "min": 0, "max": 9, "step": 0.5 }
        ] }
    ],
    "sessions": [],
    "attempts": []
  }
}
```

(Id kỹ năng chỉ cần duy nhất trong một kỳ thi; khi lưu DB, uid thực = `<exam>.<skill>`, vd `ielts.listening`.)

---

## 8. Vỏ giao diện

### 8.1 Khung

- `CMainFrame : CMDIFrameWndEx`, `EnableMDITabbedGroups` (tab có nút đóng, kéo tab để chia nhóm dọc/ngang), visual manager Office 2007/Windows 7.
- Trái: `CNavPane` (dockable, ẩn/hiện được). Nút gốc: **Tổng quan**, sau đó từng module đang bật theo `sort_order`, nút con từ `GetNavNodes()`. Double-click/Enter → `OpenView`. Chuột phải → "Mở", "Mở trong tab mới", "Cài đặt module".
- **Menu chính** (của lõi):
  - *Tệp*: Nhập dữ liệu từ JSON…, Xuất ra JSON…, ─, Sao lưu CSDL…, Khôi phục CSDL…, ─, Thoát
  - *Xem*: Tổng quan, Thanh điều hướng, Thanh trạng thái
  - *Công cụ*: Xuất danh sách hiện tại ra CSV… (Ctrl+Shift+E), Lịch sử thay đổi…, Cài đặt…
  - *Cửa sổ*: Đóng tab, Đóng tất cả, các tab đang mở
  - *Trợ giúp*: Mở thư mục dữ liệu, Mở log, Giới thiệu
- Lệnh riêng của module nằm **trong view của module** (dải nút ở đầu view + menu chuột phải + phím tắt) — module không phải sửa menu lõi.
- **Status bar**: [thông điệp] [tab hiện tại] [nhắc nhở hôm nay: N] [vị trí DB].
- Đóng cửa sổ → thu vào khay (tùy chọn trong Cài đặt).

### 8.2 Dải ID (resource và lệnh)

| Thành phần | Resource (dialog, control, icon, string) | Command ID |
|---|---|---|
| Lõi | 1000–1999 | 33000–33999 |
| Planner | 2000–2999 | 34000–34999 |
| Finance | 3000–3999 | 35000–35999 |
| Study | 4000–4999 | 36000–36999 |
| Notes | 5000–5999 | 37000–37999 |
| Checklist | 6000–6999 | 38000–38999 |
| Kho mật khẩu (vault) | 7000–7999 | 39000–39999 |
| Lịch (calendar) | 9000–9999 | 41000–41999 |
| Nhật ký (journal) | 10000–10999 | 42000–42999 |
| Thư gửi chính mình (letters) | 11000–11999 | 43000–43999 |
| Câu hỏi mỗi ngày (dailyq) | 12000–12999 | 44000–44999 |
| Tổng kết (summary) | 15000–15999 | 47000–47999 |
| Công nợ (debts) | 16000–16999 | 48000–48999 |
| Ngân sách (budget) | 17000–17999 | 49000–49999 |
| Tiết kiệm (savings) | 18000–18999 | 50000–50999 |
| Module tích hợp tương lai | 19000+ (mỗi module 1000) | 51000+ (mỗi module 1000, tối đa 0xDFFF) |
| Plugin DLL | 20000+ (khai báo trong plugin) | dải lệnh dành cho plugin cần dời sau 51000 khi làm plugin |

Lõi kiểm tra `GetResourceBase()` không trùng khi đăng ký.

**Phân vai Tài chính / Ngân sách (từ 11/2026):** Tài chính chỉ ghi thu (nhiều nguồn) và chi (mỗi khoản chi thuộc một khoản ngân sách); các trang Quỹ, Chuyển quỹ, Chi lớn dự kiến, Tích lũy, Sổ tiết kiệm đã bị ẩn khỏi giao diện (dữ liệu vẫn giữ trong DB, dành cho module Tiết kiệm sau này).
Chia tiêu dùng (module `budget`) chia theo THÁNG: `bud_items` (các khoản quỹ), `bud_limits(month, item_uid, amount)`, `bud_periods`. Mọi khoản thu ghi vào quỹ "Chờ chia" của Thu-Chi; "Ví chính" = tổng còn lại của các khoản quỹ; Chờ chia = tổng tiền đang có − Ví chính (dư tháng trước tự nằm trong Chờ chia, vượt thì bị trừ). Khoản quỹ do Chia tiêu dùng quản lý, Thu-Chi giữ bản sao `fin_budget_items` cập nhật qua event `budget.items.changed`. Chia tiêu dùng chỉ ĐỌC bảng `fin_*`; Thu-Chi chỉ ĐỌC `bud_*` để hiện các quỹ. Hai module không include nhau.


### 8.3 Cài đặt

`CSettingsSheet : CMFCPropertySheet` gồm: **Chung** (khởi động cùng Windows, thu vào khay khi đóng, thư mục sao lưu, số bản giữ lại, giờ bắt đầu ngày), **Module** (danh sách có checkbox bật/tắt, kéo đổi thứ tự, trạng thái "lỗi" nếu có), **Dashboard** (bật/tắt và thứ tự widget), rồi các trang `GetSettingsPage()` của từng module.

### 8.4 Danh mục dùng chung

Các danh mục tự định nghĩa (trạng thái, ưu tiên, nhãn, loại mục, môn học, quỹ…) đều chỉnh bằng một dialog chung `CLookupEditorDlg`, module chỉ mô tả:

```cpp
struct LookupDescriptor {
    std::wstring title;               // L"Trạng thái"
    std::string  table;               // "plan_statuses"
    std::vector<LookupColumn> columns; // name(text), color(color), category(enum: todo/doing/…), …
    std::string  inUseQuery;          // SQL đếm số chỗ đang dùng → chặn xóa / đề nghị gộp
};
```

### 8.5 Các view của module đầu tiên

- **Planner**: `CPlannerView` gồm dải nút + bộ lọc (kế hoạch, tháng, nhãn, trạng thái, "chỉ quá hạn") + 3 chế độ chuyển bằng tab con:
  - *Cây*: `CTreeCtrl` (kéo thả native) bên trái + panel chi tiết bên phải (sửa trực tiếp, % hoàn thành, liên kết, nút "Lịch sử").
  - *Danh sách*: `CMFCListCtrl` sắp xếp theo cột, tô đỏ mục quá hạn, xuất CSV.
  - *Timeline*: `CTimelineCtrl` tự vẽ (GDI+), thanh theo tháng/quý, mốc hình thoi, kéo thanh để đổi hạn.
  - Dialog: `CItemEditDlg`, `CShiftDatesDlg` (dời N tháng, xem trước), `CArchivePlanDlg`.
- **Finance**: tab con Tổng quan quỹ (thẻ số dư + thanh tiến độ mục tiêu) · Giao dịch (danh sách + lọc tháng) · Ngân sách (kế hoạch vs thực chi theo tháng) · Tích lũy (CChartCtrl) · Chi lớn dự kiến.
- **Study**: tab con Nhật ký (nhập nhanh: môn, phút, ghi chú; lịch nhiệt theo ngày) · Kỳ thi & điểm (bảng + CChartCtrl với đường mục tiêu) · Môn học.

### 8.6 Dashboard

`CDashboardView` (một `IModuleView` của lõi) xếp widget theo lưới dòng chảy (Small 1×1, Wide 2×1, Large 2×2), vẽ bằng `WidgetRenderer`. Widget gợi ý cho các module đầu tiên:

| Module | Widget | Loại |
|---|---|---|
| Planner | Mốc sắp tới (30 ngày) · Mục quá hạn · % giai đoạn hiện tại | ShortList · ShortList · StatCard |
| Finance | Tổng tích lũy vs kế hoạch · Số dư các quỹ · Chi tháng này vs ngân sách | MiniChart · ShortList · StatCard |
| Study | Chuỗi ngày học · Phút học 7 ngày · Điểm gần nhất vs mục tiêu | StatCard · MiniChart · StatCard |

Bố cục và bật/tắt lưu ở `core_settings('core','dashboard.layout')` dạng JSON.

---

## 9. Dịch vụ tiện ích

| Tính năng | Thiết kế |
|---|---|
| **Nhắc nhở** ✅ | `ReminderScheduler` (Core/Services): timer 30 s trên main frame (+ 1 lần 2 s sau khi mở) gọi `CoreHost::Tick()`; `next_fire_at` NULL (vừa Upsert) → tính lần kế tiếp từ lần bắn trước; tới giờ → hỏi `OnReminderDue` của module (module có thể đổi nội dung hoặc bỏ qua) → balloon ở khay (bấm mở đúng view) → tính `next_fire_at` mới. Nhắc lỡ khi app tắt/máy ngủ được bắn bù nếu chưa quá 18 giờ. Qua nửa đêm → publish `core.day.changed`. |
| **Tray / chạy ngầm** ✅ | `Shell_NotifyIcon` (NOTIFYICON_VERSION_4) + menu chuột phải: Mở OneSelf, Thoát OneSelf; nhấp/nhấp đúp mở lại cửa sổ; tạo lại icon khi nhận `TaskbarCreated`. Đóng cửa sổ (X) = thu xuống khay nếu bật `general.closeToTray` (mặc định bật); thoát hẳn bằng Tệp > Thoát hoặc menu khay; Windows tắt máy thì thoát thật. Chạy exe lần nữa khi đang ẩn → hiện lại cửa sổ. |
| **Khởi động cùng Windows** ✅ | Tùy chọn trong Cài đặt > Chung (mặc định tắt); ghi/xóa giá trị `OneSelf` ở `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` = `"<exe>" /tray`. |
| **Sao lưu** ✅ | `sqlite3_backup_*` (online, an toàn khi đang mở). Thủ công: Tệp > Sao lưu CSDL. Tự động: `backups/auto-YYYYMMDD.db` mỗi ngày (giữ N bản, mặc định 7, chỉnh ở Cài đặt > Chung) + `pre-migrate-*` + `pre-import-*`. |
| **Khôi phục** ✅ | Tệp > Khôi phục CSDL → kiểm tra file là CSDL OneSelf (có `_schema_versions`, `core_settings`) → hỏi xác nhận → chép thành `oneself.db.restore` → app tự khởi động lại; lúc khởi động DB hiện tại được giữ ở `backups/before-restore-*.db` rồi hoán đổi file và chạy migration bình thường (bản sao lưu cũ cũng được nâng cấp schema). |
| **Đồng bộ đám mây** ✅ | `CloudSync` + client MongoDB tự viết (`Core/Services/Cloud`: DNS SRV, TLS Schannel, HTTP CONNECT proxy, SCRAM-SHA-256, OP_MSG/BSON). Mỗi ngày tự đẩy 1 bản (lần đầu có mạng) lên `<db>.backups` với `_id` = ngày và `latest`; Tệp > Đồng bộ ngay / Tải dữ liệu từ đám mây (qua hộp thoại nhập JSON). Chuỗi kết nối mã hóa DPAPI ở `state.sync.uri`. |
| **Ghi sự cố** ✅ | `CrashHandler`: lỗi nghiêm trọng → `logs\crash-*.txt` (call stack) + `crash-*.dmp`. |
| **Xuất CSV** ✅ | Công cụ > Xuất danh sách hiện tại ra CSV (Ctrl+Shift+E). Lệnh của lõi; lấy `ITableSource` từ view đang hoạt động (`GetExportTable()`), ghi UTF-8 có BOM, dấu phẩy, bao chuỗi trong `"` (Excel mở đúng tiếng Việt). Adapter sẵn cho `CListCtrl`. |
| **Lịch sử thay đổi** | `CHistoryDlg` chung, lọc theo module/thực thể/khoảng ngày; module gọi `Ui().ShowHistory({...})`. |
| **Log** | File theo ngày + `OutputDebugString`; mức Debug/Info/Warn/Error; mỗi dòng có moduleId. |

---

## 10. Ví dụ: thêm module "Ghi chú"

Mục tiêu: chứng minh thêm module = thêm một thư mục, không sửa lõi hay module khác.

**Bước 1 — tạo thư mục** `Modules/Notes/`:

```
Modules/Notes/
├─ NotesModule.h/.cpp     IModule + dòng đăng ký
├─ NotesRepository.h/.cpp SQL
├─ NotesView.h/.cpp       CWnd: danh sách bên trái, ô soạn thảo bên phải
├─ Notes.rc, NotesRes.h   dải ID 5000–5999 / lệnh 37000–37999
```

**Bước 2 — migration** (chỉ thêm, có phiên bản):

```cpp
std::vector<Migration> NotesModule::GetMigrations() const {
    return {
        { 1, L"Tạo bảng ghi chú", R"(
            CREATE TABLE notes_notes (
                id INTEGER PRIMARY KEY, uid TEXT NOT NULL UNIQUE,
                title TEXT NOT NULL, body TEXT NOT NULL DEFAULT '',
                pinned INTEGER NOT NULL DEFAULT 0,
                created_at TEXT NOT NULL, updated_at TEXT NOT NULL);
        )" },
        { 2, L"Thêm màu cho ghi chú", "ALTER TABLE notes_notes ADD COLUMN color INTEGER;" },
    };
}
```

Người đã chạy bản có v1 → khi nâng cấp chỉ chạy v2; dữ liệu cũ giữ nguyên.

**Bước 3 — cài IModule** (khung):

```cpp
class NotesModule final : public one::IModule {
public:
    std::wstring GetId() const override          { return L"notes"; }
    std::wstring GetDisplayName() const override { return L"Ghi chú"; }
    HICON GetIcon(int cx) const override         { return LoadIconRes(IDI_NOTES, cx); }
    int   GetResourceBase() const override       { return 5000; }
    std::vector<Migration> GetMigrations() const override;
    void Initialize(ICoreServices* core) override { core_ = core; }
    std::unique_ptr<IModuleView> CreateView(CWnd* parent, const ViewRequest&) override
        { return std::make_unique<NotesView>(*core_, parent); }
    std::vector<std::unique_ptr<IDashboardWidget>> GetDashboardWidgets() override;  // "Ghi chú ghim"
    void ImportJson(const Json& d, const ImportOptions& o, ImportReport& r) override; // upsert theo "id"
    Json ExportJson(const ExportOptions&) override;
private:
    ICoreServices* core_ = nullptr;
};

ONE_REGISTER_MODULE(NotesModule)      // ← dòng đăng ký duy nhất
```

`ONE_REGISTER_MODULE` tạo một object tĩnh gọi `ModuleRegistry::AddFactory(...)` (registry dùng biến static cục bộ trong hàm để tránh lỗi thứ tự khởi tạo static). Vì module được biên dịch thẳng vào exe nên linker không loại bỏ object này. *(Nếu sau này gom module vào static .lib thì cần `/INCLUDE` symbol hoặc chuyển sang plugin DLL.)*

**Bước 4 — service ghi + event**:

```
NotesService::Save(note):
    Transaction tx(db); upsert notes_notes; History().Record("note", uid, create|update, ...);
    Events().Publish({"notes.note.saved", L"notes", {{"uid", ...}, {"title", ...}}});
    tx.Commit();
```

**Bước 5 — thêm file vào project** (`OneSelf.vcxproj`: các `.cpp`, `.h`, `Notes.rc`). Xong. Khởi động app: lõi thấy factory mới → thêm `core_modules('notes', enabled=1)` → chạy migration v1, v2 → `Initialize` → cây điều hướng có "Ghi chú", dashboard có widget "Ghi chú ghim", menu Xuất JSON có thêm `"notes"`.

Không có file nào của lõi, Planner, Finance hay Study bị sửa.

---

## 11. Plugin DLL (thiết kế sẵn, làm sau)

- Thư mục `<exe>\plugins\*.dll`. Mỗi DLL export:
  ```cpp
  extern "C" __declspec(dllexport) int          OneSelf_PluginApiVersion();   // == ONE_SDK_API_VERSION
  extern "C" __declspec(dllexport) one::IModule* OneSelf_CreateModule();
  extern "C" __declspec(dllexport) void          OneSelf_DestroyModule(one::IModule*);
  ```
- Plugin chỉ cần `Core/Sdk/*.h` — vì mọi dịch vụ đều qua interface thuần ảo nên **không cần exe export class nào**.
- Điều kiện ABI (vì interface dùng `std::wstring`, `std::vector`, MFC): plugin là **MFC Extension DLL**, cùng toolset v143, `/MD` (hoặc `/MDd` khớp cấu hình), Unicode, x64. `PluginLoader` kiểm tra `OneSelf_PluginApiVersion()` trước khi tạo module; sai phiên bản → bỏ qua + log.
- An toàn: chỉ nạp từ đúng thư mục plugins bằng `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)`; plugin mới mặc định **tắt** cho tới khi người dùng bật trong Cài đặt; không `FreeLibrary` khi app đang chạy (chỉ lúc thoát, sau khi module đã bị hủy).
- Resource trong Extension DLL được tìm theo chuỗi resource của MFC (exe trước) → plugin bắt buộc dùng dải ID ≥ 20000 khác nhau, khai báo qua `GetResourceBase()`.

---

## 12. Kế hoạch triển khai

Project hiện tại là MFC **dialog-based** do wizard tạo (`OneSelfDlg.*`, `IDD_ONESELF_DIALOG`). Bước 1 sẽ chuyển nó sang MDI.

| Bước | Nội dung | Kết quả chạy được |
|---|---|---|
| **1. Lõi** ✅ | Bỏ `OneSelfDlg.*`; `COneSelfApp : CWinAppEx`; `CMainFrame`, `CModuleChildFrame`, `CNavPane`; Core/Sdk; `SqliteDatabase`, `MigrationRunner`, `EventBus`, `SettingsStore`, `ChangeLog`, `Logger`, `ModuleRegistry`, `UiServices` (RunGuarded); `CSettingsSheet` (Chung + Module); Dashboard trống. Cấu hình project: bỏ Win32 (chỉ x64), `/utf-8`, `/std:c++17`, include `third_party`, `sqlite3.c` không PCH, link `gdiplus.lib`, Culture 0x042A, post-build copy `seed\` | App mở cửa sổ MDI có thanh điều hướng, tạo `oneself.db` với bảng lõi |
| **2. Planner** ✅ | Migration, Repository, Service (%/quá hạn/kéo thả/dời hạn/lưu trữ phiên bản), CRUD, chế độ cây + danh sách lọc, lịch sử, danh mục qua `CLookupEditorDlg` | Quản lý kế hoạch đầy đủ (timeline làm cuối bước 2 hoặc đầu bước 5 cùng GDI+) |
| **3. JSON** ✅ | `JsonPortService`, `CImportExportDlg` (Gộp/Thay thế/Xem trước), `CFirstRunDlg`, `PlannerJson`, 3 file seed đầy đủ | Lần chạy đầu hỏi nạp seed; xuất → sửa → nạp lại |
| **4. Finance** ✅ | Quỹ, thu nhập + lịch sử lương, ngân sách + phân bổ, giao dịch, chia lương, khoản chi lớn + liên kết `planner:item:*`, Json | Ghi chép tài chính, chia lương |
| **5. Study + Chart** ✅ | `ChartRenderer`, `CChartCtrl`, môn học, nhật ký, streak, kỳ thi/điểm + biểu đồ; biểu đồ tích lũy cho Finance; timeline Planner | Biểu đồ điểm & tích lũy |
| **6. Tiện ích** ✅ | Dashboard + widget, ReminderService, tray, khởi động cùng Windows, sao lưu/khôi phục, xuất CSV | App dùng hằng ngày được |
| **6b. Checklist** ✅ | Module checklist theo ngày: mục lặp (hằng ngày / thứ trong tuần), tích theo ngày, nhắc sáng + cảnh báo tối qua ReminderService + tray | Thói quen hằng ngày có nhắc |
| **7. Notes** ✅ | Module mẫu theo mục 10 | Chứng minh mở rộng không sửa lõi |

Thư viện ngoài cần tải về ở Bước 1 (sẽ hỏi trước khi tải): SQLite amalgamation (sqlite.org) và `json.hpp` của nlohmann/json (GitHub release).

---

## 13. Điểm cần bạn xác nhận

> **Đã chốt (20/11/2026, áp dụng trong `seed/finance.json`):** Để dành → 100% quỹ Tích lũy; số dư đầu Học/PC/Tích lũy = 0; RAM chi từ quỹ PC; đường kế hoạch tích lũy tự tính +10tr/tháng, điểm mốc theo quý (chưa trừ chi phí build PC vì chưa có số tiền). Các điểm 4, 6, 7 giữ mặc định.

1. **Khoản "Để dành" 10tr** chia vào quỹ nào? Seed tạm để 100% vào *Tích lũy*; có thể chia cố định/phần trăm cho Dự phòng, Học, PC.
2. **Số dư đầu** của Học, PC, Tích lũy: tạm để 0 (Dự phòng 10tr theo đề bài).
3. **Đường kế hoạch tích lũy**: seed hiện chỉ có điểm đầu (10tr, 12/2026). Bạn muốn các điểm mốc nào?
4. **IELTS**: mốc kế hoạch ghi "≥ 6.0 trước 30/6/2028", mục tiêu kỳ thi ghi 6.5. Thiết kế giữ cả hai (mốc = ngưỡng tối thiểu, kỳ thi = mục tiêu). Đúng ý bạn không?
5. **Mua RAM 27/11/2026** (còn 7 ngày): chi từ quỹ nào? Seed tạm gắn quỹ PC.
6. **Nơi lưu dữ liệu**: `%APPDATA%\OneSelf` (mặc định) hay portable cạnh exe?
7. **Menu + toolbar thay vì ribbon**: đồng ý không? (Đổi sang ribbon sau vẫn được, không ảnh hưởng module.)


### Thanh điều hướng: nhóm module

`NavPane.cpp` đặt "Tổng quan" và "Tổng kết" lên đầu, rồi gom các module vào nhóm thu gọn mặc định (Kế hoạch & công việc, Tài chính & tiêu dùng, Học tập & tập trung, Ghi chép & nội tâm; module chưa liệt kê vào nhóm "Khác"). Muốn xếp module mới vào nhóm có sẵn, thêm id của nó vào bảng `kGroups`. Các tab đang mở không còn được khôi phục khi chạy lại (chỉ mở "Tổng quan").
