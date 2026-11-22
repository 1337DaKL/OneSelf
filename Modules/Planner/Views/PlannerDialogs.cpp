#include "pch.h"
#include "Modules/Planner/Views/PlannerDialogs.h"
#include "Core/Sdk/Errors.h"

namespace planner {

namespace {

const DatePrecision kPrecisions[] = { DatePrecision::Day, DatePrecision::Month, DatePrecision::Quarter,
                                      DatePrecision::Year };

std::wstring GetText(CWnd* dlg, UINT id)
{
    CString s;
    dlg->GetDlgItemTextW(id, s);
    s.Trim();
    return s.GetString();
}

// "a, b , c" -> {"a","b","c"}
std::vector<std::wstring> SplitCsv(const std::wstring& s)
{
    std::vector<std::wstring> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t comma = s.find(L',', pos);
        if (comma == std::wstring::npos)
            comma = s.size();
        std::wstring part = s.substr(pos, comma - pos);
        const size_t a = part.find_first_not_of(L" \t");
        const size_t b = part.find_last_not_of(L" \t");
        if (a != std::wstring::npos)
            out.push_back(part.substr(a, b - a + 1));
        pos = comma + 1;
    }
    return out;
}

} // namespace

// ===========================================================================
// DateField
// ===========================================================================

void DateField::Attach(CWnd* dlg, UINT checkId, UINT pickerId, UINT precisionId)
{
    m_check = static_cast<CButton*>(dlg->GetDlgItem(checkId));
    m_picker = static_cast<CDateTimeCtrl*>(dlg->GetDlgItem(pickerId));
    m_prec = static_cast<CComboBox*>(dlg->GetDlgItem(precisionId));
    for (DatePrecision p : kPrecisions)
        m_prec->AddString(PrecisionLabel(p).c_str());
    m_prec->SetCurSel(0);
}

void DateField::Load(const DateValue& v)
{
    m_check->SetCheck(v.date ? BST_CHECKED : BST_UNCHECKED);
    const Date d = v.date ? *v.date : Date::Today();
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    m_picker->SetTime(&st);
    m_prec->SetCurSel(static_cast<int>(v.precision));
    UpdateState();
}

DateValue DateField::Read() const
{
    DateValue v;
    if (!m_enabled || m_check->GetCheck() != BST_CHECKED)
        return v;
    SYSTEMTIME st{};
    m_picker->GetTime(&st);
    v.date = Date(st.wYear, st.wMonth, st.wDay);
    const int sel = m_prec->GetCurSel();
    v.precision = sel >= 0 && sel < 4 ? kPrecisions[sel] : DatePrecision::Day;
    return v;
}

void DateField::UpdateState()
{
    const bool on = m_enabled && m_check->GetCheck() == BST_CHECKED;
    m_check->EnableWindow(m_enabled);
    m_picker->EnableWindow(on);
    m_prec->EnableWindow(on);
    switch (m_prec->GetCurSel()) {
    case 1:
    case 2:  m_picker->SetFormat(L"MM/yyyy"); break;
    case 3:  m_picker->SetFormat(L"yyyy"); break;
    default: m_picker->SetFormat(L"dd/MM/yyyy"); break;
    }
}

void DateField::Enable(bool enable)
{
    m_enabled = enable;
    UpdateState();
}

// ===========================================================================
// CItemEditDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CItemEditDlg, CDialogEx)
    ON_BN_CLICKED(IDC_PI_HAS_START, &CItemEditDlg::OnDateToggle)
    ON_BN_CLICKED(IDC_PI_HAS_DUE, &CItemEditDlg::OnDateToggle)
    ON_CBN_SELCHANGE(IDC_PI_START_PREC, &CItemEditDlg::OnDateToggle)
    ON_CBN_SELCHANGE(IDC_PI_DUE_PREC, &CItemEditDlg::OnDateToggle)
    ON_CBN_SELCHANGE(IDC_PI_KIND, &CItemEditDlg::OnKindChange)
    ON_BN_CLICKED(IDC_PI_HAS_PROGRESS, &CItemEditDlg::OnProgressToggle)
END_MESSAGE_MAP()

CItemEditDlg::CItemEditDlg(const Catalog& catalog, PlanItem& item, const std::wstring& parentInfo, CWnd* parent)
    : CDialogEx(IDD_PLANNER_ITEM, parent), m_cat(catalog), m_item(item), m_parentInfo(parentInfo)
{
}

BOOL CItemEditDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_item.id ? L"Sửa mục" : L"Thêm mục");
    SetDlgItemTextW(IDC_PI_PARENT_INFO, m_parentInfo.c_str());
    SetDlgItemTextW(IDC_PI_TITLE, m_item.title.c_str());

    auto* kind = static_cast<CComboBox*>(GetDlgItem(IDC_PI_KIND));
    for (size_t i = 0; i < m_cat.kinds.size(); ++i) {
        kind->AddString(m_cat.kinds[i].name.c_str());
        if (m_cat.kinds[i].id == m_item.kindId)
            kind->SetCurSel(static_cast<int>(i));
    }
    if (kind->GetCurSel() < 0)
        kind->SetCurSel(0);

    auto* status = static_cast<CComboBox*>(GetDlgItem(IDC_PI_STATUS));
    const int64_t statusId = m_item.statusId ? m_item.statusId : (m_cat.DefaultStatus() ? m_cat.DefaultStatus()->id : 0);
    for (size_t i = 0; i < m_cat.statuses.size(); ++i) {
        status->AddString(m_cat.statuses[i].name.c_str());
        if (m_cat.statuses[i].id == statusId)
            status->SetCurSel(static_cast<int>(i));
    }
    if (status->GetCurSel() < 0)
        status->SetCurSel(0);

    auto* priority = static_cast<CComboBox*>(GetDlgItem(IDC_PI_PRIORITY));
    priority->AddString(L"(không)");
    priority->SetCurSel(0);
    for (size_t i = 0; i < m_cat.priorities.size(); ++i) {
        priority->AddString(m_cat.priorities[i].name.c_str());
        if (m_item.priorityId == m_cat.priorities[i].id)
            priority->SetCurSel(static_cast<int>(i) + 1);
    }

    wchar_t w[32];
    swprintf_s(w, L"%g", m_item.weight);
    SetDlgItemTextW(IDC_PI_WEIGHT, w);

    m_start.Attach(this, IDC_PI_HAS_START, IDC_PI_START, IDC_PI_START_PREC);
    m_due.Attach(this, IDC_PI_HAS_DUE, IDC_PI_DUE, IDC_PI_DUE_PREC);
    m_start.Load(m_item.start);
    m_due.Load(m_item.due);

    auto* spin = static_cast<CSpinButtonCtrl*>(GetDlgItem(IDC_PI_PROGRESS_SPIN));
    spin->SetRange(0, 100);
    CheckDlgButton(IDC_PI_HAS_PROGRESS, m_item.progressManual ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemInt(IDC_PI_PROGRESS, static_cast<UINT>(m_item.progressManual.value_or(0)));

    m_tags.SubclassDlgItem(IDC_PI_TAGS, this);
    for (size_t i = 0; i < m_cat.tags.size(); ++i) {
        m_tags.AddString(m_cat.tags[i].name.c_str());
        const bool on = std::find(m_item.tagIds.begin(), m_item.tagIds.end(), m_cat.tags[i].id) != m_item.tagIds.end();
        m_tags.SetCheck(static_cast<int>(i), on ? BST_CHECKED : BST_UNCHECKED);
    }
    if (m_cat.tags.empty()) {
        m_tags.AddString(L"(chưa có nhãn — thêm ở màn hình Kế hoạch → Nhãn)");
        m_tags.Enable(0, FALSE);
    }

    SetDlgItemTextW(IDC_PI_CRITERIA, m_item.criteria.c_str());
    // Ô nhiều dòng cần \r\n.
    CString desc(m_item.description.c_str());
    desc.Replace(L"\r\n", L"\n");
    desc.Replace(L"\n", L"\r\n");
    SetDlgItemTextW(IDC_PI_DESC, desc);

    std::wstring links;
    for (const auto& l : m_item.links) {
        if (!links.empty()) links += L", ";
        links += l.ref;
    }
    SetDlgItemTextW(IDC_PI_LINKS, links.c_str());

    OnKindChange();
    OnProgressToggle();
    GetDlgItem(IDC_PI_TITLE)->SetFocus();
    return FALSE;
}

void CItemEditDlg::OnDateToggle()
{
    m_start.UpdateState();
    m_due.UpdateState();
}

void CItemEditDlg::OnKindChange()
{
    const int sel = static_cast<CComboBox*>(GetDlgItem(IDC_PI_KIND))->GetCurSel();
    const bool isPoint = sel >= 0 && sel < static_cast<int>(m_cat.kinds.size()) && m_cat.kinds[static_cast<size_t>(sel)].isPoint;
    m_start.Enable(!isPoint);   // mốc chỉ có ngày hạn
}

void CItemEditDlg::OnProgressToggle()
{
    const bool on = IsDlgButtonChecked(IDC_PI_HAS_PROGRESS) == BST_CHECKED;
    GetDlgItem(IDC_PI_PROGRESS)->EnableWindow(on);
    GetDlgItem(IDC_PI_PROGRESS_SPIN)->EnableWindow(on);
}

void CItemEditDlg::OnOK()
{
    PlanItem r = m_item;
    r.title = GetText(this, IDC_PI_TITLE);
    if (r.title.empty()) {
        AfxMessageBox(L"Vui lòng nhập tiêu đề.", MB_ICONWARNING);
        GetDlgItem(IDC_PI_TITLE)->SetFocus();
        return;
    }
    const int kind = static_cast<CComboBox*>(GetDlgItem(IDC_PI_KIND))->GetCurSel();
    const int status = static_cast<CComboBox*>(GetDlgItem(IDC_PI_STATUS))->GetCurSel();
    const int priority = static_cast<CComboBox*>(GetDlgItem(IDC_PI_PRIORITY))->GetCurSel();
    if (kind < 0 || status < 0) {
        AfxMessageBox(L"Vui lòng chọn loại và trạng thái.", MB_ICONWARNING);
        return;
    }
    r.kindId = m_cat.kinds[static_cast<size_t>(kind)].id;
    r.statusId = m_cat.statuses[static_cast<size_t>(status)].id;
    r.priorityId = priority > 0 ? std::optional<int64_t>(m_cat.priorities[static_cast<size_t>(priority - 1)].id)
                                : std::nullopt;

    const std::wstring weightText = GetText(this, IDC_PI_WEIGHT);
    wchar_t* end = nullptr;
    const double weight = std::wcstod(weightText.c_str(), &end);
    if (weightText.empty() || !end || *end != L'\0' || weight < 0) {
        AfxMessageBox(L"Trọng số phải là số không âm (ví dụ 1 hoặc 2.5).", MB_ICONWARNING);
        GetDlgItem(IDC_PI_WEIGHT)->SetFocus();
        return;
    }
    r.weight = weight;

    r.start = m_start.Read();
    r.due = m_due.Read();
    const DateValue ns = NormalizeStart(r.start), nd = NormalizeDue(r.due);
    if (ns.date && nd.date && *nd.date < *ns.date) {
        AfxMessageBox(L"Hạn phải sau (hoặc bằng) ngày bắt đầu.", MB_ICONWARNING);
        return;
    }

    if (IsDlgButtonChecked(IDC_PI_HAS_PROGRESS) == BST_CHECKED) {
        BOOL ok = FALSE;
        const UINT p = GetDlgItemInt(IDC_PI_PROGRESS, &ok, FALSE);
        if (!ok || p > 100) {
            AfxMessageBox(L"Tiến độ phải từ 0 đến 100.", MB_ICONWARNING);
            return;
        }
        r.progressManual = static_cast<int>(p);
    } else {
        r.progressManual.reset();
    }

    r.tagIds.clear();
    for (size_t i = 0; i < m_cat.tags.size(); ++i)
        if (m_tags.GetCheck(static_cast<int>(i)) == BST_CHECKED)
            r.tagIds.push_back(m_cat.tags[i].id);

    r.criteria = GetText(this, IDC_PI_CRITERIA);
    CString desc;
    GetDlgItemTextW(IDC_PI_DESC, desc);
    desc.Replace(L"\r\n", L"\n");
    desc.TrimRight();
    r.description = desc.GetString();

    // Giữ quan hệ cũ của liên kết không đổi; liên kết mới mặc định "related".
    std::vector<ItemLink> links;
    for (const auto& ref : SplitCsv(GetText(this, IDC_PI_LINKS))) {
        if (!one::EntityRef::Parse(ref)) {
            AfxMessageBox((L"Liên kết không hợp lệ: '" + ref + L"'. Dạng đúng: module:loại:mã").c_str(), MB_ICONWARNING);
            GetDlgItem(IDC_PI_LINKS)->SetFocus();
            return;
        }
        std::wstring relation = L"related";
        for (const auto& old : m_item.links)
            if (old.ref == ref)
                relation = old.relation;
        links.push_back({ ref, relation });
    }
    r.links = std::move(links);

    m_item = std::move(r);
    CDialogEx::OnOK();
}

// ===========================================================================
// CPlanEditDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CPlanEditDlg, CDialogEx)
    ON_BN_CLICKED(IDC_PP_HAS_START, &CPlanEditDlg::OnDateToggle)
    ON_BN_CLICKED(IDC_PP_HAS_END, &CPlanEditDlg::OnDateToggle)
    ON_CBN_SELCHANGE(IDC_PP_START_PREC, &CPlanEditDlg::OnDateToggle)
    ON_CBN_SELCHANGE(IDC_PP_END_PREC, &CPlanEditDlg::OnDateToggle)
END_MESSAGE_MAP()

CPlanEditDlg::CPlanEditDlg(Plan& plan, CWnd* parent) : CDialogEx(IDD_PLANNER_PLAN, parent), m_plan(plan)
{
}

BOOL CPlanEditDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_plan.id ? L"Sửa kế hoạch" : L"Tạo kế hoạch");
    SetDlgItemTextW(IDC_PP_TITLE, m_plan.title.c_str());
    CString desc(m_plan.description.c_str());
    desc.Replace(L"\n", L"\r\n");
    SetDlgItemTextW(IDC_PP_DESC, desc);
    m_start.Attach(this, IDC_PP_HAS_START, IDC_PP_START, IDC_PP_START_PREC);
    m_end.Attach(this, IDC_PP_HAS_END, IDC_PP_END, IDC_PP_END_PREC);
    m_start.Load(m_plan.start);
    m_end.Load(m_plan.end);
    GetDlgItem(IDC_PP_TITLE)->SetFocus();
    return FALSE;
}

void CPlanEditDlg::OnDateToggle()
{
    m_start.UpdateState();
    m_end.UpdateState();
}

void CPlanEditDlg::OnOK()
{
    const std::wstring title = GetText(this, IDC_PP_TITLE);
    if (title.empty()) {
        AfxMessageBox(L"Vui lòng nhập tiêu đề kế hoạch.", MB_ICONWARNING);
        GetDlgItem(IDC_PP_TITLE)->SetFocus();
        return;
    }
    const DateValue s = m_start.Read(), e = m_end.Read();
    const DateValue ns = NormalizeStart(s), ne = NormalizeDue(e);
    if (ns.date && ne.date && *ne.date < *ns.date) {
        AfxMessageBox(L"Ngày kết thúc phải sau ngày bắt đầu.", MB_ICONWARNING);
        return;
    }
    m_plan.title = title;
    CString desc;
    GetDlgItemTextW(IDC_PP_DESC, desc);
    desc.Replace(L"\r\n", L"\n");
    desc.TrimRight();
    m_plan.description = desc.GetString();
    m_plan.start = s;
    m_plan.end = e;
    CDialogEx::OnOK();
}

// ===========================================================================
// CArchivePlanDlg
// ===========================================================================

CArchivePlanDlg::CArchivePlanDlg(const Plan& plan, CWnd* parent)
    : CDialogEx(IDD_PLANNER_ARCHIVE, parent), m_plan(plan)
{
}

BOOL CArchivePlanDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    const std::wstring info = L"Kế hoạch \"" + m_plan.title + L"\" (phiên bản " + std::to_wstring(m_plan.version) +
                              L") sẽ được lưu trữ ở chế độ chỉ xem. Một bản sao đầy đủ (giữ nguyên trạng thái, "
                              L"hạn, nhãn) được tạo làm phiên bản " + std::to_wstring(m_plan.version + 1) +
                              L" để bạn tiếp tục chỉnh sửa.";
    SetDlgItemTextW(IDC_PA_INFO, info.c_str());
    SetDlgItemTextW(IDC_PA_TITLE, m_plan.title.c_str());
    GetDlgItem(IDC_PA_NOTE)->SetFocus();
    return FALSE;
}

void CArchivePlanDlg::OnOK()
{
    newTitle = GetText(this, IDC_PA_TITLE);
    if (newTitle.empty()) {
        AfxMessageBox(L"Vui lòng nhập tiêu đề cho phiên bản mới.", MB_ICONWARNING);
        return;
    }
    CString s;
    GetDlgItemTextW(IDC_PA_NOTE, s);
    s.Replace(L"\r\n", L"\n");
    s.Trim();
    note = s.GetString();
    CDialogEx::OnOK();
}

// ===========================================================================
// CShiftDatesDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CShiftDatesDlg, CDialogEx)
    ON_EN_CHANGE(IDC_PS_MONTHS, &CShiftDatesDlg::OnChange)
    ON_BN_CLICKED(IDC_PS_SHIFT_START, &CShiftDatesDlg::OnChange)
END_MESSAGE_MAP()

CShiftDatesDlg::CShiftDatesDlg(PlannerService& service, const PlanItem& root, CWnd* parent)
    : CDialogEx(IDD_PLANNER_SHIFT, parent), m_service(service), m_root(root)
{
}

BOOL CShiftDatesDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetDlgItemTextW(IDC_PS_INFO, (L"Dời ngày của \"" + m_root.title + L"\" và toàn bộ mục con. "
                                  L"Hạn theo tháng/quý vẫn giữ là cuối kỳ.").c_str());
    auto* spin = static_cast<CSpinButtonCtrl*>(GetDlgItem(IDC_PS_SPIN));
    spin->SetRange(-120, 120);
    SetDlgItemInt(IDC_PS_MONTHS, months, TRUE);
    CheckDlgButton(IDC_PS_SHIFT_START, shiftStart ? BST_CHECKED : BST_UNCHECKED);

    m_preview.SubclassDlgItem(IDC_PS_PREVIEW, this);
    m_preview.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
    m_preview.InsertColumn(0, L"Mục", LVCFMT_LEFT, 170);
    m_preview.InsertColumn(1, L"Bắt đầu", LVCFMT_LEFT, 110);
    m_preview.InsertColumn(2, L"Hạn", LVCFMT_LEFT, 150);
    m_ready = true;
    RefreshPreview();
    return TRUE;
}

bool CShiftDatesDlg::ReadInputs(bool quiet)
{
    BOOL ok = FALSE;
    const int m = static_cast<int>(GetDlgItemInt(IDC_PS_MONTHS, &ok, TRUE));
    if (!ok || m == 0 || m < -120 || m > 120) {
        if (!quiet)
            AfxMessageBox(L"Số tháng phải khác 0, trong khoảng -120 đến 120.", MB_ICONWARNING);
        return false;
    }
    months = m;
    shiftStart = IsDlgButtonChecked(IDC_PS_SHIFT_START) == BST_CHECKED;
    return true;
}

void CShiftDatesDlg::RefreshPreview()
{
    if (!m_ready)
        return;
    m_preview.DeleteAllItems();
    if (!ReadInputs(true))
        return;
    try {
        int row = 0;
        for (const auto& r : m_service.PreviewShift(m_root.id, months, shiftStart)) {
            m_preview.InsertItem(row, r.title.c_str());
            auto change = [](const DateValue& a, const DateValue& b) {
                if (a == b)
                    return FormatDate(a);
                return FormatDate(a) + L" → " + FormatDate(b);
            };
            m_preview.SetItemText(row, 1, change(r.oldStart, r.newStart).c_str());
            m_preview.SetItemText(row, 2, change(r.oldDue, r.newDue).c_str());
            ++row;
        }
        if (row == 0)
            m_preview.InsertItem(0, L"(không có mục nào có ngày để dời)");
    } catch (const std::exception& e) {
        m_preview.InsertItem(0, one::WhatW(e).c_str());
    }
}

void CShiftDatesDlg::OnChange()
{
    RefreshPreview();
}

void CShiftDatesDlg::OnOK()
{
    if (!ReadInputs(false))
        return;
    CDialogEx::OnOK();
}

// ===========================================================================
// CItemPickerDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CItemPickerDlg, CDialogEx)
    ON_EN_CHANGE(IDC_PK_FILTER, &CItemPickerDlg::OnFilter)
    ON_NOTIFY(NM_DBLCLK, IDC_PK_LIST, &CItemPickerDlg::OnDblClk)
END_MESSAGE_MAP()

CItemPickerDlg::CItemPickerDlg(PlannerService& service, CWnd* parent)
    : CDialogEx(IDD_PLANNER_PICK, parent), m_service(service)
{
}

BOOL CItemPickerDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_list.SubclassDlgItem(IDC_PK_LIST, this);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    m_list.InsertColumn(0, L"Mục", LVCFMT_LEFT, 300);
    m_list.InsertColumn(1, L"Hạn", LVCFMT_LEFT, 90);
    m_list.InsertColumn(2, L"Kế hoạch", LVCFMT_LEFT, 150);
    for (const auto& p : m_service.ListPlans()) {
        if (p.archived)
            continue;
        const PlanData d = m_service.LoadPlan(p.id);
        for (const auto& it : d.items) {
            int depth = 0;
            for (auto cur = it.parentId; cur && depth < 20; ++depth) {
                const PlanItem* parent = d.Find(*cur);
                cur = parent ? parent->parentId : std::nullopt;
            }
            const ItemKind* kind = d.catalog.KindById(it.kindId);
            m_rows.push_back({ it.uid, std::wstring(static_cast<size_t>(depth) * 4, L' ') +
                                           (kind && kind->isPoint ? L"◆ " : L"") + it.title,
                               p.title, FormatDate(it.due) });
        }
    }
    Fill();
    GetDlgItem(IDC_PK_FILTER)->SetFocus();
    return FALSE;
}

void CItemPickerDlg::Fill()
{
    CString f;
    GetDlgItemTextW(IDC_PK_FILTER, f);
    f.Trim();
    f.MakeLower();
    m_list.DeleteAllItems();
    int row = 0;
    for (size_t i = 0; i < m_rows.size(); ++i) {
        CString t(m_rows[i].text.c_str());
        t.MakeLower();
        if (!f.IsEmpty() && t.Find(f) < 0)
            continue;
        m_list.InsertItem(row, m_rows[i].text.c_str());
        m_list.SetItemText(row, 1, m_rows[i].due.c_str());
        m_list.SetItemText(row, 2, m_rows[i].plan.c_str());
        m_list.SetItemData(row, i);
        ++row;
    }
    if (row > 0)
        m_list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

void CItemPickerDlg::OnFilter()
{
    Fill();
}

void CItemPickerDlg::OnDblClk(NMHDR*, LRESULT* pResult)
{
    OnOK();
    *pResult = 0;
}

void CItemPickerDlg::OnOK()
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    if (sel < 0)
        return;
    selectedUid = m_rows[static_cast<size_t>(m_list.GetItemData(sel))].uid;
    CDialogEx::OnOK();
}

// ===========================================================================
// CPlannerSettingsPage
// ===========================================================================

BEGIN_MESSAGE_MAP(CPlannerSettingsPage, CMFCPropertyPage)
    ON_EN_CHANGE(IDC_PSET_LEAD, &CPlannerSettingsPage::OnChange)
    ON_BN_CLICKED(IDC_PSET_NOTIFY_OVERDUE, &CPlannerSettingsPage::OnChange)
END_MESSAGE_MAP()

CPlannerSettingsPage::CPlannerSettingsPage(PlannerService& service)
    : CMFCPropertyPage(IDD_PLANNER_SETTINGS), m_service(service)
{
}

BOOL CPlannerSettingsPage::OnInitDialog()
{
    CMFCPropertyPage::OnInitDialog();
    auto& s = m_service.Core().Settings();
    SetDlgItemTextW(IDC_PSET_LEAD, s.GetString("reminder.leadDays", L"7,1").c_str());
    CheckDlgButton(IDC_PSET_NOTIFY_OVERDUE, s.GetBool("notify.overdueOnStart", true) ? BST_CHECKED : BST_UNCHECKED);
    return TRUE;
}

void CPlannerSettingsPage::OnChange()
{
    SetModified(TRUE);
}

BOOL CPlannerSettingsPage::OnApply()
{
    const std::wstring lead = GetText(this, IDC_PSET_LEAD);
    for (const auto& part : SplitCsv(lead)) {
        wchar_t* end = nullptr;
        const long v = std::wcstol(part.c_str(), &end, 10);
        if (!end || *end != L'\0' || v < 0 || v > 365) {
            AfxMessageBox((L"Giá trị '" + part + L"' không hợp lệ: cần số ngày từ 0 đến 365.").c_str(), MB_ICONWARNING);
            return FALSE;
        }
    }
    m_service.Core().Ui().RunGuarded(L"lưu cài đặt Kế hoạch", [&] {
        auto& s = m_service.Core().Settings();
        const bool leadChanged = s.GetString("reminder.leadDays", L"7,1") != lead;
        s.SetString("reminder.leadDays", lead);
        s.SetBool("notify.overdueOnStart", IsDlgButtonChecked(IDC_PSET_NOTIFY_OVERDUE) == BST_CHECKED);
        if (leadChanged)
            m_service.SyncAllReminders();
    });
    return CMFCPropertyPage::OnApply();
}

} // namespace planner
