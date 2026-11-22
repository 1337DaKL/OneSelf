#pragma once
// Giao diện một tab của module.
//
// Hợp đồng:
//  - GetWnd() trả cửa sổ con đã tạo (cha = CWnd* được truyền vào IModule::CreateView).
//    Lõi đặt ID của nó thành AFX_IDW_PANE_FIRST và tự co giãn theo khung tab.
//  - Lõi sở hữu IModuleView (unique_ptr). CWnd của view KHÔNG được "delete this" trong PostNcDestroy.
//  - Lệnh menu/phím tắt được chuyển tới GetWnd() trước, nên view xử lý lệnh của mình bằng message map.

#include <string>
#include "ViewTypes.h"

class CWnd;

namespace one {

class ITableSource;   // nguồn dữ liệu cho "Xuất CSV" (Bước 6)

class IModuleView {
public:
    virtual ~IModuleView() = default;
    virtual CWnd*         GetWnd() = 0;
    virtual std::wstring  GetTitle() const = 0;
    virtual void          OnActivated() {}
    virtual bool          CanClose() { return true; }    // đang sửa dở -> hỏi người dùng
    virtual void          Reload() {}                    // sau nhập JSON / khôi phục CSDL
    // Tab đã mở được yêu cầu mở lại với args (ví dụ chọn một mục cụ thể).
    virtual void          Navigate(const ViewRequest& request) { (void)request; }
    virtual ITableSource* GetExportTable() { return nullptr; }
};

} // namespace one
