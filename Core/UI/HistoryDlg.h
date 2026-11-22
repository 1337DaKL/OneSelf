#pragma once
// Hộp thoại xem lịch sử thay đổi (IUiServices::ShowHistory).

#include <functional>
#include <string>
#include <vector>
#include "Resource.h"
#include "Core/Sdk/IChangeLog.h"

class CHistoryDlg : public CDialogEx {
public:
    CHistoryDlg(std::wstring title, std::vector<one::ChangeEntry> entries,
                std::function<std::wstring(const one::ChangeEntry&)> describe, CWnd* parent);
    enum { IDD = IDD_HISTORY };

    static std::wstring ActionLabel(one::ChangeAction a);
    static std::wstring FormatTime(const std::wstring& iso);

protected:
    BOOL OnInitDialog() override;
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* mmi);
    DECLARE_MESSAGE_MAP()

private:
    void Layout();

    std::wstring                                          m_title;
    std::vector<one::ChangeEntry>                         m_entries;
    std::function<std::wstring(const one::ChangeEntry&)>  m_describe;
    CListCtrl                                             m_list;
    CSize                                                 m_minSize;
};
