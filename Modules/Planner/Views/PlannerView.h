#pragma once
// Tab của một kế hoạch: cây (kéo thả) + panel chi tiết, hoặc danh sách lọc theo tháng/loại/trạng thái/nhãn.

#include <memory>
#include <set>
#include <vector>
#include "Core/Sdk/IModuleView.h"
#include "Core/Sdk/IEventBus.h"
#include "Core/Sdk/ITableSource.h"
#include "Modules/Planner/Service/PlannerService.h"
#include "Modules/Planner/Views/PlannerControls.h"

namespace planner {

class CPlannerView : public CWnd, public one::IModuleView {
public:
    CPlannerView(PlannerService& service, int64_t planId);
    ~CPlannerView() override;

    BOOL CreateView(CWnd* parent, const one::ViewRequest& request);

    // IModuleView
    CWnd*        GetWnd() override { return this; }
    std::wstring GetTitle() const override;
    void         Reload() override;
    void         Navigate(const one::ViewRequest& request) override;
    one::ITableSource* GetExportTable() override;

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    afx_msg void OnProgressCommand(UINT id);

    afx_msg void OnAddRoot();
    afx_msg void OnAddChild();
    afx_msg void OnAddSibling();
    afx_msg void OnEdit();
    afx_msg void OnDelete();
    afx_msg void OnMoveUp();
    afx_msg void OnMoveDown();
    afx_msg void OnShift();
    afx_msg void OnHistory();
    afx_msg void OnEditPlan();
    afx_msg void OnExpandAll();
    afx_msg void OnCollapseAll();
    afx_msg void OnStatusCommand(UINT id);
    afx_msg void OnModeTree();
    afx_msg void OnModeList();
    afx_msg void OnModeTimeline();
    afx_msg void OnScaleChange();
    afx_msg void OnFilterChange();
    afx_msg void OnDetailDblClk();
    afx_msg void OnToggleDone();
    afx_msg void OnSearchChange();
    afx_msg void OnHideDoneClick();

    afx_msg void OnTreeSelChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnTreeDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnTreeRClick(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnTreeKeyDown(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnTreeClick(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListItemChanged(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListDblClk(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListRClick(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListColumnClick(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListKeyDown(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnListClick(NMHDR* pNMHDR, LRESULT* pResult);
    DECLARE_MESSAGE_MAP()

private:
    // ---- dựng giao diện
    void CreateChildren();
    CButton* AddButton(UINT id, const wchar_t* text, DWORD extraStyle = BS_PUSHBUTTON);
    void Layout();
    enum Mode { ModeTree, ModeList, ModeTimeline };
    void SetMode(Mode mode);
    void FillTimeline();

    // ---- dữ liệu
    void LoadData();
    void FillTree();
    void FillList();
    void FillFilters();
    void UpdateDetail();
    void UpdateButtons();
    void UpdateFrameTitle();
    bool PassFilter(const PlanItem& it) const;
    bool PassSearch(const PlanItem& it) const;      // ô tìm kiếm + ẩn mục đã xong
    std::set<int64_t> VisibleTreeIds() const;       // mục khớp + tổ tiên của chúng
    struct RowColumns {
        int status = 0, priority = 0, due = 0, progress = 0;   // độ rộng; 0 = ẩn
        int Total() const { return status + priority + due + progress; }
    };
    RowColumns ColumnsFor(int clientWidth) const;
    void PaintTreeRow(CDC& dc, const CRect& row, int64_t id, bool selected);
    void ShowStatusMenu(CPoint screen);
    void QuickAdd(bool asChild);
    HTREEITEM TreeHandle(int64_t id) const;
    int64_t ChildKindFor(const PlanItem& parent, bool& ok) const;
    std::wstring TreeText(const PlanItem& it) const;
    std::wstring PathOf(const PlanItem& it) const;
    COLORREF ItemColor(int64_t id) const;
    void SelectId(int64_t id);
    const PlanItem* Selected() const;
    bool ReadOnly() const { return m_data.plan.archived; }
    void ShowContextMenu(CPoint screen);
    void HandleDrop(int64_t dragId, int64_t targetId, CPlanTreeCtrl::DropPos pos);
    void CreateItem(std::optional<int64_t> parentId, int64_t kindId);
    bool Guard(const wchar_t* action, const std::function<void()>& fn);

    PlannerService&   m_svc;
    int64_t           m_planId;
    PlanData          m_data;
    bool              m_loaded = false;
    bool              m_listMode = false;
    bool              m_timelineMode = false;
    bool              m_filling = false;
    int64_t           m_selected = 0;
    std::set<int64_t> m_collapsed;      // mục người dùng đã thu gọn (mặc định mở hết)

    CPlanTreeCtrl     m_tree;
    CListCtrl         m_list;
    one::ListCtrlTable m_exportTable;
    CItemDetailPanel  m_detail;
    std::vector<std::unique_ptr<CButton>> m_buttons;
    CButton*          m_modeTree = nullptr;
    CButton*          m_modeList = nullptr;
    CButton*          m_modeTimeline = nullptr;
    CTimelineCtrl     m_timeline;
    CComboBox         m_tlScale;
    CComboBox         m_fMonth, m_fKind, m_fStatus, m_fTag;
    CStatic           m_fLabel, m_monthInfo;
    CEdit             m_quick, m_search;
    CButton           m_hideDone;
    std::wstring      m_searchText;
    bool              m_hideDoneOn = false;
    bool              m_treeWasSearching = false;
    int               m_quickH = 0;
    CRect             m_warnRect;       // huy hiệu cảnh báo quá hạn ở phần đầu (bấm để lọc)

    // bộ lọc danh sách
    int               m_filterMonth = 0;    // y*100+m, 0 = mọi tháng
    int64_t           m_filterKind = 0;
    int64_t           m_filterStatus = 0;   // 0 tất cả, -1 chưa xong, -2 quá hạn, >0 id trạng thái
    int64_t           m_filterTag = 0;
    std::vector<int>  m_monthValues;
    int               m_sortCol = 4;        // mặc định: sắp theo hạn (cột Hạn)
    bool              m_sortAsc = true;

    int               m_headerH = 0, m_toolbarH = 0, m_filterH = 0;
    one::Subscription m_sub;
};

} // namespace planner
