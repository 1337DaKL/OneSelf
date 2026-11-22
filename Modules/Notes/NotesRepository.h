#pragma once
// Module Ghi chú (ví dụ mở rộng ở docs/ARCHITECTURE.md mục 10): SQL + ghi lịch sử + phát event.

#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/ICoreServices.h"

namespace notes {

inline constexpr wchar_t kModuleId[] = L"notes";

struct Note {
    int64_t                id = 0;
    std::wstring           uid, title, body;
    bool                   pinned = false;
    std::optional<int64_t> color;      // 0xRRGGBB (migration v2), không có = mặc định
    std::wstring           createdAt, updatedAt;
};

// Bảng màu gợi ý cho ghi chú (người dùng chọn trong combo; lưu số 0xRRGGBB nên JSON có thể dùng màu bất kỳ).
struct NoteColor {
    const wchar_t* name;
    int64_t        rgb;
};
inline constexpr NoteColor kNoteColors[] = {
    { L"Vàng", 0xFFF4C2 }, { L"Xanh lá", 0xDDF3D8 }, { L"Xanh dương", 0xD7E8FC },
    { L"Hồng", 0xFADCE4 }, { L"Tím", 0xE8DDF8 },      { L"Xám", 0xE8EAED },
};

class NotesRepository {
public:
    explicit NotesRepository(one::ICoreServices& core) : core_(core) {}
    one::ICoreServices& Core() { return core_; }

    std::vector<Note>   List(const std::wstring& filter = {});   // ghim trước, sửa gần nhất trước
    std::optional<Note> Get(int64_t id);
    std::optional<Note> FindByUid(const std::wstring& uid);
    int64_t Save(Note n);          // id == 0 -> thêm mới
    void    Delete(int64_t id);

    // Nhập JSON: giữ nguyên thời điểm tạo/sửa trong file.
    void Upsert(const Note& n, bool& created);
    void ClearAll();

private:
    one::ICoreServices& core_;
};

} // namespace notes
