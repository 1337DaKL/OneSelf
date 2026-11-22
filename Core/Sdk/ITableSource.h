#pragma once
// Nguồn dữ liệu cho lệnh "Xuất danh sách hiện tại ra CSV" (Ctrl+Shift+E).
// View trả ITableSource* qua IModuleView::GetExportTable(); lõi ghi file CSV UTF-8 có BOM.

#include <functional>
#include <string>
#include <vector>

namespace one {

struct TableData {
    std::wstring                           name;      // gợi ý tên file, ví dụ L"giao-dich"
    std::vector<std::wstring>              headers;
    std::vector<std::vector<std::wstring>> rows;
};

class ITableSource {
public:
    virtual ~ITableSource() = default;
    virtual TableData GetTable() = 0;
};

// Adapter sẵn cho CListCtrl kiểu report: lấy tiêu đề cột + toàn bộ dòng đang hiển thị.
class ListCtrlTable final : public ITableSource {
public:
    ListCtrlTable() = default;
    ListCtrlTable(CListCtrl* list, std::wstring name) : list_(list), name_(std::move(name)) {}
    void Set(CListCtrl* list, std::wstring name)
    {
        list_ = list;
        name_ = std::move(name);
    }
    bool IsValid() const { return list_ && list_->GetSafeHwnd(); }

    // Gọi ngay trước khi đọc (ví dụ đổ dữ liệu vào list đang ẩn).
    std::function<void()> prepare;

    TableData GetTable() override
    {
        if (prepare)
            prepare();
        TableData t;
        t.name = name_;
        if (!IsValid())
            return t;
        CHeaderCtrl* header = list_->GetHeaderCtrl();
        const int cols = header ? header->GetItemCount() : 0;
        for (int c = 0; c < cols; ++c) {
            wchar_t buf[256] = {};
            HDITEMW hd{};
            hd.mask = HDI_TEXT;
            hd.pszText = buf;
            hd.cchTextMax = _countof(buf);
            header->GetItem(c, &hd);
            t.headers.push_back(buf);
        }
        for (int r = 0; r < list_->GetItemCount(); ++r) {
            std::vector<std::wstring> row;
            for (int c = 0; c < cols; ++c)
                row.push_back(list_->GetItemText(r, c).GetString());
            t.rows.push_back(std::move(row));
        }
        return t;
    }

private:
    CListCtrl*   list_ = nullptr;
    std::wstring name_;
};

} // namespace one
