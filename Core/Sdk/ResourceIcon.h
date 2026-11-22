#pragma once
// Tải icon của MODULE từ file .ico nhúng dạng RCDATA.
//
// Vì sao không dùng ICON trong .rc của module: mỗi file .rc đánh số các ảnh con của ICON từ 1,
// nên hai file .rc cùng có ICON sẽ trùng resource (CVT1100) khi link chung một exe.
// Module khai báo:   IDI_X  RCDATA  "res\\X.ico"
// và tải:            HICON h = one::LoadIcoResource(AfxGetResourceHandle(), IDI_X, 16);   // gọi DestroyIcon khi xong

#include <cstdint>
#include <windows.h>

namespace one {

inline HICON LoadIcoResource(HINSTANCE module, UINT id, int cx)
{
#pragma pack(push, 1)
    struct IconDir { WORD reserved, type, count; };
    struct IconDirEntry {
        BYTE  width, height, colorCount, reserved;
        WORD  planes, bitCount;
        DWORD bytesInRes, imageOffset;
    };
#pragma pack(pop)

    HRSRC res = ::FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!res)
        return nullptr;
    HGLOBAL mem = ::LoadResource(module, res);
    const DWORD size = ::SizeofResource(module, res);
    const auto* data = static_cast<const BYTE*>(mem ? ::LockResource(mem) : nullptr);
    if (!data || size < sizeof(IconDir))
        return nullptr;
    const auto* dir = reinterpret_cast<const IconDir*>(data);
    if (dir->type != 1 || dir->count == 0 || size < sizeof(IconDir) + dir->count * sizeof(IconDirEntry))
        return nullptr;
    const auto* entries = reinterpret_cast<const IconDirEntry*>(data + sizeof(IconDir));

    // Chọn ảnh đúng kích thước; nếu không có thì ảnh nhỏ nhất lớn hơn cx; cuối cùng là ảnh lớn nhất.
    int best = -1, bestW = 0;
    for (int i = 0; i < dir->count; ++i) {
        const int w = entries[i].width ? entries[i].width : 256;
        const bool better = best < 0 ||
                            (w == cx) ||
                            (bestW != cx && ((w >= cx && (bestW < cx || w < bestW)) || (bestW < cx && w > bestW)));
        if (better) {
            best = i;
            bestW = w;
        }
        if (w == cx)
            break;
    }
    const IconDirEntry& e = entries[best];
    if (static_cast<uint64_t>(e.imageOffset) + e.bytesInRes > size)
        return nullptr;
    return ::CreateIconFromResourceEx(const_cast<BYTE*>(data + e.imageOffset), e.bytesInRes, TRUE, 0x00030000, cx, cx,
                                      LR_DEFAULTCOLOR);
}

} // namespace one
