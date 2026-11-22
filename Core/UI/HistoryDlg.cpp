#include "pch.h"
#include "Core/UI/HistoryDlg.h"

BEGIN_MESSAGE_MAP(CHistoryDlg, CDialogEx)
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
END_MESSAGE_MAP()

CHistoryDlg::CHistoryDlg(std::wstring title, std::vector<one::ChangeEntry> entries,
                         std::function<std::wstring(const one::ChangeEntry&)> describe, CWnd* parent)
    : CDialogEx(IDD_HISTORY, parent),
      m_title(std::move(title)),
      m_entries(std::move(entries)),
      m_describe(std::move(describe))
{
}

std::wstring CHistoryDlg::ActionLabel(one::ChangeAction a)
{
    switch (a) {
    case one::ChangeAction::Create:  return L"Tạo";
    case one::ChangeAction::Update:  return L"Sửa";
    case one::ChangeAction::Delete:  return L"Xóa";
    case one::ChangeAction::Archive: return L"Lưu trữ";
    case one::ChangeAction::Restore: return L"Khôi phục";
    case one::ChangeAction::Import:  return L"Nhập";
    case one::ChangeAction::Move:    return L"Di chuyển";
    }
    return L"";
}

// "2026-11-20T14:01:05" -> "20/11/2026 14:01"
std::wstring CHistoryDlg::FormatTime(const std::wstring& iso)
{
    if (iso.size() < 16)
        return iso;
    return iso.substr(8, 2) + L"/" + iso.substr(5, 2) + L"/" + iso.substr(0, 4) + L" " + iso.substr(11, 5);
}

BOOL CHistoryDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_title.c_str());

    CRect rc;
    GetWindowRect(&rc);
    m_minSize = rc.Size();

    m_list.SubclassDlgItem(IDC_HISTORY_LIST, this);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES | LVS_EX_LABELTIP);
    const struct { const wchar_t* name; int width; } cols[] = {
        { L"Thời điểm", 110 }, { L"Người sửa", 80 }, { L"Thao tác", 70 }, { L"Đối tượng", 180 },
        { L"Trường", 90 }, { L"Giá trị cũ", 140 }, { L"Giá trị mới", 140 }, { L"Nhóm thao tác", 180 },
    };
    for (int i = 0; i < _countof(cols); ++i)
        m_list.InsertColumn(i, cols[i].name, LVCFMT_LEFT, cols[i].width);

    int row = 0;
    for (const auto& e : m_entries) {
        m_list.InsertItem(row, FormatTime(e.changedAt).c_str());
        m_list.SetItemText(row, 1, e.changedBy.c_str());
        m_list.SetItemText(row, 2, ActionLabel(e.action).c_str());
        std::wstring entity = m_describe ? m_describe(e) : std::wstring();
        if (entity.empty())
            entity = e.entityType + L" " + e.entityUid;
        m_list.SetItemText(row, 3, entity.c_str());
        m_list.SetItemText(row, 4, e.field.c_str());
        m_list.SetItemText(row, 5, e.oldValue.c_str());
        m_list.SetItemText(row, 6, e.newValue.c_str());
        m_list.SetItemText(row, 7, e.batchDesc.c_str());
        ++row;
    }
    if (m_entries.empty())
        SetDlgItemTextW(IDC_HISTORY_INFO, L"Chưa có thay đổi nào được ghi lại.");
    else
        SetDlgItemTextW(IDC_HISTORY_INFO, (std::to_wstring(m_entries.size()) + L" thay đổi, mới nhất ở trên.").c_str());
    Layout();
    return TRUE;
}

void CHistoryDlg::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect client;
    GetClientRect(&client);
    CRect unit(7, 7, 50, 14);
    MapDialogRect(&unit);
    const int margin = unit.left, btnW = unit.right, btnH = unit.bottom;
    CWnd* info = GetDlgItem(IDC_HISTORY_INFO);
    CWnd* close = GetDlgItem(IDCANCEL);
    const int bottom = client.bottom - margin - btnH;
    m_list.MoveWindow(margin, margin, client.Width() - 2 * margin, bottom - 2 * margin);
    if (info)
        info->MoveWindow(margin, bottom + 3, client.Width() - 3 * margin - btnW, btnH);
    if (close)
        close->MoveWindow(client.right - margin - btnW, bottom, btnW, btnH);
    Invalidate();
}

void CHistoryDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialogEx::OnSize(nType, cx, cy);
    Layout();
}

void CHistoryDlg::OnGetMinMaxInfo(MINMAXINFO* mmi)
{
    if (m_minSize.cx > 0) {
        mmi->ptMinTrackSize.x = m_minSize.cx / 2;
        mmi->ptMinTrackSize.y = m_minSize.cy / 2;
    }
    CDialogEx::OnGetMinMaxInfo(mmi);
}
