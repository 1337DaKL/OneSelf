#include "pch.h"
#include "Core/UI/LookupEditorDlg.h"
#include "Core/Services/CoreHost.h"
#include "Core/Sdk/Color.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"
#include "Core/Sdk/Date.h"

using one::LookupColumnType;

namespace {

void CheckIdentifier(const std::string& s)
{
    if (s.empty())
        throw one::Error(L"Danh mục: tên bảng/cột rỗng");
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            throw one::Error(L"Danh mục: tên bảng/cột không hợp lệ: " + one::FromUtf8(s));
}

int64_t ToInt(const std::wstring& s, int64_t def = 0)
{
    if (s.empty())
        return def;
    wchar_t* end = nullptr;
    const long long v = std::wcstoll(s.c_str(), &end, 10);
    return (end && *end == L'\0') ? v : def;
}

// Giá trị mặc định dạng chuỗi -> dạng lưu nội bộ (màu: số thập phân).
std::wstring NormalizeDefault(const one::LookupColumn& c)
{
    if (c.type == LookupColumnType::Color) {
        if (auto v = one::ParseHexColor(c.defaultValue))
            return std::to_wstring(*v);
        return std::to_wstring(0x5F6368);
    }
    if (c.type == LookupColumnType::Bool)
        return (c.defaultValue == L"1" || c.defaultValue == L"true") ? L"1" : L"0";
    if (c.type == LookupColumnType::Choice && c.defaultValue.empty() && !c.choices.empty())
        return one::FromUtf8(c.choices.front().value);
    return c.defaultValue;
}

constexpr UINT kFirstInputId = 1500;

} // namespace

// ===========================================================================
// CLookupItemDlg
// ===========================================================================

CLookupItemDlg::CLookupItemDlg(const one::LookupDescriptor& d, std::vector<std::wstring>& values, bool isNew,
                               CWnd* parent)
    : CDialogEx(IDD_LOOKUP_ITEM, parent), m_desc(d), m_values(values), m_isNew(isNew)
{
}

BOOL CLookupItemDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(((m_isNew ? L"Thêm " : L"Sửa ") + m_desc.title).c_str());

    CRect unit(4, 8, 0, 0);
    MapDialogRect(&unit);
    const int dluX = unit.left, dluY = unit.top;   // pixel cho 4 DLU ngang, 8 DLU dọc
    auto px = [&](int dlu) { return dlu * dluX / 4; };
    auto py = [&](int dlu) { return dlu * dluY / 8; };

    CFont* font = GetFont();
    const int left = px(7), labelW = px(70), inputX = px(80), inputW = px(150), rowH = py(18), ctrlH = py(12);
    int y = py(8);

    for (size_t i = 0; i < m_desc.columns.size(); ++i) {
        const auto& col = m_desc.columns[i];
        const UINT id = kFirstInputId + static_cast<UINT>(i);
        const std::wstring value = i < m_values.size() ? m_values[i] : L"";

        auto label = std::make_unique<CStatic>();
        std::wstring text = col.label + (col.required ? L" *" : L"");
        label->Create(text.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT, CRect(left, y + py(2), left + labelW, y + ctrlH),
                      this);
        label->SetFont(font);
        m_labels.push_back(std::move(label));

        CRect rc(inputX, y, inputX + inputW, y + ctrlH);
        switch (col.type) {
        case LookupColumnType::Text:
        case LookupColumnType::Integer: {
            auto edit = std::make_unique<CEdit>();
            DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL;
            if (col.type == LookupColumnType::Integer)
                style |= ES_NUMBER;
            edit->CreateEx(WS_EX_CLIENTEDGE, L"EDIT", value.c_str(), style, rc, this, id);
            edit->SetFont(font);
            m_inputs.push_back(std::move(edit));
            break;
        }
        case LookupColumnType::Bool: {
            auto check = std::make_unique<CButton>();
            check->Create(L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, rc, this, id);
            check->SetFont(font);
            check->SetCheck(value == L"1" ? BST_CHECKED : BST_UNCHECKED);
            m_inputs.push_back(std::move(check));
            break;
        }
        case LookupColumnType::Color: {
            auto btn = std::make_unique<CMFCColorButton>();
            btn->Create(L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, CRect(inputX, y, inputX + px(80), y + py(14)),
                        this, id);
            btn->SetFont(font);
            btn->EnableOtherButton(L"Màu khác...");
            btn->SetColor(one::RgbIntToColorRef(ToInt(value, 0x5F6368)));
            m_inputs.push_back(std::move(btn));
            break;
        }
        case LookupColumnType::Money: {
            auto edit = std::make_unique<CEdit>();
            std::wstring shown = value.empty() ? L"" : one::FormatMoney(ToInt(value), false);
            edit->CreateEx(WS_EX_CLIENTEDGE, L"EDIT", shown.c_str(),
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, rc, this, id);
            edit->SetFont(font);
            m_inputs.push_back(std::move(edit));
            break;
        }
        case LookupColumnType::Date: {
            auto dtp = std::make_unique<CDateTimeCtrl>();
            DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT;
            if (!col.required)
                style |= DTS_SHOWNONE;
            dtp->Create(style, CRect(inputX, y, inputX + px(90), y + ctrlH), this, id);
            dtp->SetFont(font);
            dtp->SetFormat(L"dd/MM/yyyy");
            const auto d = one::Date::Parse(value);
            SYSTEMTIME st{};
            const one::Date shownDate = d ? *d : one::Date::Today();
            st.wYear = static_cast<WORD>(shownDate.y);
            st.wMonth = static_cast<WORD>(shownDate.m);
            st.wDay = static_cast<WORD>(shownDate.d);
            dtp->SetTime(&st);
            if (!d && !col.required)
                dtp->SendMessage(DTM_SETSYSTEMTIME, GDT_NONE, 0);
            m_inputs.push_back(std::move(dtp));
            break;
        }
        case LookupColumnType::Choice: {
            auto combo = std::make_unique<CComboBox>();
            combo->Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                          CRect(inputX, y, inputX + inputW, y + py(100)), this, id);
            combo->SetFont(font);
            int sel = 0;
            for (size_t k = 0; k < col.choices.size(); ++k) {
                combo->AddString(col.choices[k].label.c_str());
                if (one::FromUtf8(col.choices[k].value) == value)
                    sel = static_cast<int>(k);
            }
            combo->SetCurSel(sel);
            m_inputs.push_back(std::move(combo));
            break;
        }
        }
        y += rowH;
    }

    // Đặt lại kích thước hộp thoại và vị trí nút OK/Hủy.
    const int buttonsY = y + py(6);
    CRect client;
    GetClientRect(&client);
    const int btnW = px(50), btnH = py(14);
    const int clientW = inputX + inputW + px(7);
    if (CWnd* ok = GetDlgItem(IDOK))
        ok->MoveWindow(clientW - px(7) - 2 * btnW - px(4), buttonsY, btnW, btnH);
    if (CWnd* cancel = GetDlgItem(IDCANCEL))
        cancel->MoveWindow(clientW - px(7) - btnW, buttonsY, btnW, btnH);
    CRect want(0, 0, clientW, buttonsY + btnH + py(7));
    ::AdjustWindowRectEx(&want, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, want.Width(), want.Height(), SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow();

    if (!m_inputs.empty())
        m_inputs.front()->SetFocus();
    return FALSE;
}

void CLookupItemDlg::OnOK()
{
    std::vector<std::wstring> out(m_desc.columns.size());
    for (size_t i = 0; i < m_desc.columns.size(); ++i) {
        const auto& col = m_desc.columns[i];
        CWnd* w = m_inputs[i].get();
        switch (col.type) {
        case LookupColumnType::Text:
        case LookupColumnType::Integer: {
            CString s;
            w->GetWindowTextW(s);
            s.Trim();
            out[i] = s.GetString();
            if (col.type == LookupColumnType::Integer && !out[i].empty()) {
                const int64_t v = ToInt(out[i], INT64_MIN);
                if (v == INT64_MIN || v < col.minValue || v > col.maxValue) {
                    AfxMessageBox((col.label + L": cần số nguyên từ " + std::to_wstring(col.minValue) + L" đến " +
                                   std::to_wstring(col.maxValue)).c_str(), MB_ICONWARNING);
                    w->SetFocus();
                    return;
                }
            }
            break;
        }
        case LookupColumnType::Bool:
            out[i] = static_cast<CButton*>(w)->GetCheck() == BST_CHECKED ? L"1" : L"0";
            break;
        case LookupColumnType::Money: {
            CString s;
            w->GetWindowTextW(s);
            s.Trim();
            if (!s.IsEmpty()) {
                auto v = one::ParseMoney(s.GetString());
                if (!v || *v < col.minValue || *v > col.maxValue) {
                    AfxMessageBox((col.label + L": số tiền không hợp lệ (ví dụ 6500000, 6.500.000 hoặc 6,5tr).").c_str(),
                                  MB_ICONWARNING);
                    w->SetFocus();
                    return;
                }
                out[i] = std::to_wstring(*v);
            }
            break;
        }
        case LookupColumnType::Date: {
            SYSTEMTIME st{};
            if (static_cast<CDateTimeCtrl*>(w)->GetTime(&st) == GDT_VALID)
                out[i] = one::Date(st.wYear, st.wMonth, st.wDay).ToIsoW();
            break;
        }
        case LookupColumnType::Color:
            out[i] = std::to_wstring(one::ColorRefToRgbInt(static_cast<CMFCColorButton*>(w)->GetColor()));
            break;
        case LookupColumnType::Choice: {
            const int sel = static_cast<CComboBox*>(w)->GetCurSel();
            if (sel >= 0 && sel < static_cast<int>(col.choices.size()))
                out[i] = one::FromUtf8(col.choices[static_cast<size_t>(sel)].value);
            break;
        }
        }
        if (col.required && out[i].empty()) {
            AfxMessageBox((L"Vui lòng nhập " + col.label + L".").c_str(), MB_ICONWARNING);
            w->SetFocus();
            return;
        }
    }
    m_values = std::move(out);
    CDialogEx::OnOK();
}

// ===========================================================================
// CLookupEditorDlg
// ===========================================================================

BEGIN_MESSAGE_MAP(CLookupEditorDlg, CDialogEx)
    ON_BN_CLICKED(IDC_LOOKUP_ADD, &CLookupEditorDlg::OnAdd)
    ON_BN_CLICKED(IDC_LOOKUP_EDIT, &CLookupEditorDlg::OnEdit)
    ON_BN_CLICKED(IDC_LOOKUP_DELETE, &CLookupEditorDlg::OnDelete)
    ON_BN_CLICKED(IDC_LOOKUP_UP, &CLookupEditorDlg::OnUp)
    ON_BN_CLICKED(IDC_LOOKUP_DOWN, &CLookupEditorDlg::OnDown)
    ON_NOTIFY(NM_DBLCLK, IDC_LOOKUP_LIST, &CLookupEditorDlg::OnDblClk)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_LOOKUP_LIST, &CLookupEditorDlg::OnItemChanged)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_LOOKUP_LIST, &CLookupEditorDlg::OnCustomDraw)
END_MESSAGE_MAP()

CLookupEditorDlg::CLookupEditorDlg(one::CoreHost& core, const one::LookupDescriptor& d, CWnd* parent)
    : CDialogEx(IDD_LOOKUP_EDITOR, parent), m_core(core), m_desc(d)
{
    CheckIdentifier(d.table);
    CheckIdentifier(d.sortColumn);
    if (d.columns.empty())
        throw one::Error(L"Danh mục không có cột nào");
    for (const auto& c : d.columns)
        CheckIdentifier(c.column);
}

void CLookupEditorDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LOOKUP_LIST, m_list);
}

BOOL CLookupEditorDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    SetWindowTextW(m_desc.title.c_str());
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);

    CRect rc;
    m_list.GetClientRect(&rc);
    for (size_t i = 0; i < m_desc.columns.size(); ++i)
        if (m_desc.columns[i].showInList)
            m_listCols.push_back(i);
    const int w = rc.Width() - ::GetSystemMetrics(SM_CXVSCROLL);
    for (size_t k = 0; k < m_listCols.size(); ++k) {
        const int cw = k == 0 ? w * 2 / (static_cast<int>(m_listCols.size()) + 1)
                              : w / (static_cast<int>(m_listCols.size()) + 1);
        m_list.InsertColumn(static_cast<int>(k), m_desc.columns[m_listCols[k]].label.c_str(), LVCFMT_LEFT, cw);
    }

    m_core.Ui().RunGuarded(L"đọc danh mục", [&] { Load(); });
    Fill(m_rows.empty() ? -1 : 0);
    return TRUE;
}

void CLookupEditorDlg::Load()
{
    std::string sql = "SELECT id, uid";
    for (const auto& c : m_desc.columns)
        sql += ", " + c.column;
    sql += " FROM " + m_desc.table + " ORDER BY " + m_desc.sortColumn + ", id";

    m_rows.clear();
    auto st = m_core.Db().Prepare(sql);
    while (st->Step()) {
        Row r;
        r.id = st->GetInt64(0);
        r.uid = st->GetText(1);
        for (size_t i = 0; i < m_desc.columns.size(); ++i)
            r.values.push_back(st->GetText(static_cast<int>(i) + 2));
        m_rows.push_back(std::move(r));
    }
}

std::wstring CLookupEditorDlg::Display(size_t col, const std::wstring& value) const
{
    const auto& c = m_desc.columns[col];
    switch (c.type) {
    case LookupColumnType::Bool:
        return value == L"1" ? L"Có" : L"";
    case LookupColumnType::Color:
        return value.empty() ? L"" : L"■ " + one::HexColor(ToInt(value));
    case LookupColumnType::Choice:
        for (const auto& ch : c.choices)
            if (one::FromUtf8(ch.value) == value)
                return ch.label;
        return value;
    case LookupColumnType::Money:
        return value.empty() ? L"" : one::FormatMoney(ToInt(value));
    case LookupColumnType::Date: {
        auto d = one::Date::Parse(value);
        return d ? d->ToDisplay() : value;
    }
    default:
        return value;
    }
}

void CLookupEditorDlg::Fill(int select)
{
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    for (int r = 0; r < static_cast<int>(m_rows.size()); ++r) {
        const Row& row = m_rows[static_cast<size_t>(r)];
        for (size_t k = 0; k < m_listCols.size(); ++k) {
            const std::wstring text = Display(m_listCols[k], row.values[m_listCols[k]]);
            if (k == 0)
                m_list.InsertItem(r, text.c_str());
            else
                m_list.SetItemText(r, static_cast<int>(k), text.c_str());
        }
    }
    if (select >= 0 && select < m_list.GetItemCount()) {
        m_list.SetItemState(select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_list.EnsureVisible(select, FALSE);
    }
    m_list.SetRedraw(TRUE);
    m_list.Invalidate();
    UpdateButtons();
}

int CLookupEditorDlg::Selected() const
{
    return m_list.GetNextItem(-1, LVNI_SELECTED);
}

void CLookupEditorDlg::UpdateButtons()
{
    const int sel = Selected();
    GetDlgItem(IDC_LOOKUP_EDIT)->EnableWindow(sel >= 0);
    GetDlgItem(IDC_LOOKUP_DELETE)->EnableWindow(sel >= 0);
    GetDlgItem(IDC_LOOKUP_UP)->EnableWindow(sel > 0);
    GetDlgItem(IDC_LOOKUP_DOWN)->EnableWindow(sel >= 0 && sel + 1 < static_cast<int>(m_rows.size()));
}

void CLookupEditorDlg::BindValues(one::IStatement& st, int firstIndex, const std::vector<std::wstring>& values)
{
    for (size_t i = 0; i < m_desc.columns.size(); ++i) {
        const auto& c = m_desc.columns[i];
        const int idx = firstIndex + static_cast<int>(i);
        const std::wstring& v = values[i];
        switch (c.type) {
        case LookupColumnType::Integer:
        case LookupColumnType::Bool:
        case LookupColumnType::Color:
        case LookupColumnType::Money:
            if (v.empty()) st.Bind(idx, nullptr);
            else st.Bind(idx, ToInt(v));
            break;
        default:
            if (v.empty() && !c.required) st.Bind(idx, nullptr);
            else st.Bind(idx, v);
            break;
        }
    }
}

void CLookupEditorDlg::AfterChange(const std::wstring& actionDesc)
{
    m_changed = true;
    m_core.Log().WriteFor(m_desc.moduleId, one::LogLevel::Info, m_desc.title + L": " + actionDesc);
}

void CLookupEditorDlg::OnAdd()
{
    std::vector<std::wstring> values;
    for (const auto& c : m_desc.columns)
        values.push_back(NormalizeDefault(c));
    CLookupItemDlg dlg(m_desc, values, true, this);
    if (dlg.DoModal() != IDOK)
        return;

    m_core.Ui().RunGuarded(L"thêm vào danh mục", [&] {
        auto& db = m_core.Db();
        one::Transaction tx(db);
        std::string cols = "uid, " + m_desc.sortColumn;
        std::string params = "?1, (SELECT COALESCE(MAX(" + m_desc.sortColumn + "), 0) + 1 FROM " + m_desc.table + ")";
        for (size_t i = 0; i < m_desc.columns.size(); ++i) {
            cols += ", " + m_desc.columns[i].column;
            params += ", ?" + std::to_string(i + 2);
        }
        auto st = db.Prepare("INSERT INTO " + m_desc.table + "(" + cols + ") VALUES(" + params + ")");
        const std::wstring uid = one::NewUid();
        st->Bind(1, uid);
        BindValues(*st, 2, values);
        st->Step();
        m_core.History().Record(m_desc.moduleId, m_desc.entityType, uid, one::ChangeAction::Create,
                                m_desc.columns[0].label, L"", values[0]);
        if (!m_desc.changedTopic.empty())
            m_core.Bus().Publish({ m_desc.changedTopic, m_desc.moduleId, one::Json{ { "table", m_desc.table } } });
        tx.Commit();
        AfterChange(L"thêm '" + values[0] + L"'");
        Load();
    });
    Fill(static_cast<int>(m_rows.size()) - 1);
}

void CLookupEditorDlg::OnEdit()
{
    const int sel = Selected();
    if (sel < 0)
        return;
    Row& row = m_rows[static_cast<size_t>(sel)];
    std::vector<std::wstring> values = row.values;
    CLookupItemDlg dlg(m_desc, values, false, this);
    if (dlg.DoModal() != IDOK)
        return;

    m_core.Ui().RunGuarded(L"sửa danh mục", [&] {
        auto& db = m_core.Db();
        one::Transaction tx(db);
        std::string sets;
        for (size_t i = 0; i < m_desc.columns.size(); ++i) {
            if (i) sets += ", ";
            sets += m_desc.columns[i].column + " = ?" + std::to_string(i + 2);
        }
        auto st = db.Prepare("UPDATE " + m_desc.table + " SET " + sets + " WHERE id = ?1");
        st->Bind(1, row.id);
        BindValues(*st, 2, values);
        st->Step();
        for (size_t i = 0; i < m_desc.columns.size(); ++i) {
            if (values[i] != row.values[i]) {
                m_core.History().Record(m_desc.moduleId, m_desc.entityType, row.uid, one::ChangeAction::Update,
                                        m_desc.columns[i].label, Display(i, row.values[i]), Display(i, values[i]));
            }
        }
        if (!m_desc.changedTopic.empty())
            m_core.Bus().Publish({ m_desc.changedTopic, m_desc.moduleId, one::Json{ { "table", m_desc.table } } });
        tx.Commit();
        AfterChange(L"sửa '" + values[0] + L"'");
        Load();
    });
    Fill(sel);
}

void CLookupEditorDlg::OnDelete()
{
    const int sel = Selected();
    if (sel < 0)
        return;
    const Row row = m_rows[static_cast<size_t>(sel)];

    int64_t inUse = 0;
    if (!m_desc.inUseSql.empty()) {
        m_core.Ui().RunGuarded(L"kiểm tra danh mục", [&] {
            auto st = m_core.Db().Prepare(m_desc.inUseSql);
            st->Bind(1, row.id);
            inUse = st->Step() ? st->GetInt64(0) : 0;
        });
    }
    if (inUse > 0) {
        AfxMessageBox((L"Không xóa được '" + row.values[0] + L"' vì đang được dùng ở " + std::to_wstring(inUse) +
                       L" chỗ. Hãy đổi các mục đó sang giá trị khác trước.").c_str(), MB_ICONWARNING);
        return;
    }
    if (AfxMessageBox((L"Xóa '" + row.values[0] + L"' khỏi danh mục " + m_desc.title + L"?").c_str(),
                      MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;

    m_core.Ui().RunGuarded(L"xóa khỏi danh mục", [&] {
        auto& db = m_core.Db();
        one::Transaction tx(db);
        auto st = db.Prepare("DELETE FROM " + m_desc.table + " WHERE id = ?1");
        st->Bind(1, row.id);
        st->Step();
        m_core.History().Record(m_desc.moduleId, m_desc.entityType, row.uid, one::ChangeAction::Delete,
                                m_desc.columns[0].label, row.values[0], L"");
        if (!m_desc.changedTopic.empty())
            m_core.Bus().Publish({ m_desc.changedTopic, m_desc.moduleId, one::Json{ { "table", m_desc.table } } });
        tx.Commit();
        AfterChange(L"xóa '" + row.values[0] + L"'");
        Load();
    });
    Fill((std::min)(sel, static_cast<int>(m_rows.size()) - 1));
}

void CLookupEditorDlg::Move(int delta)
{
    const int sel = Selected();
    const int target = sel + delta;
    if (sel < 0 || target < 0 || target >= static_cast<int>(m_rows.size()))
        return;
    std::swap(m_rows[static_cast<size_t>(sel)], m_rows[static_cast<size_t>(target)]);
    m_core.Ui().RunGuarded(L"sắp xếp danh mục", [&] {
        auto& db = m_core.Db();
        one::Transaction tx(db);
        auto st = db.Prepare("UPDATE " + m_desc.table + " SET " + m_desc.sortColumn + " = ?2 WHERE id = ?1");
        for (size_t i = 0; i < m_rows.size(); ++i) {
            st->Reset();
            st->Bind(1, m_rows[i].id).Bind(2, static_cast<int64_t>(i + 1));
            st->Step();
        }
        if (!m_desc.changedTopic.empty())
            m_core.Bus().Publish({ m_desc.changedTopic, m_desc.moduleId, one::Json{ { "table", m_desc.table } } });
        tx.Commit();
        m_changed = true;
    });
    Fill(target);
}

void CLookupEditorDlg::OnUp() { Move(-1); }
void CLookupEditorDlg::OnDown() { Move(+1); }

void CLookupEditorDlg::OnDblClk(NMHDR*, LRESULT* pResult)
{
    OnEdit();
    *pResult = 0;
}

void CLookupEditorDlg::OnItemChanged(NMHDR*, LRESULT* pResult)
{
    UpdateButtons();
    *pResult = 0;
}

void CLookupEditorDlg::OnCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        *pResult = CDRF_NOTIFYITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT:
        *pResult = CDRF_NOTIFYSUBITEMDRAW;
        break;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        const size_t row = static_cast<size_t>(cd->nmcd.dwItemSpec);
        const size_t sub = static_cast<size_t>(cd->iSubItem);
        cd->clrText = ::GetSysColor(COLOR_WINDOWTEXT);
        if (row < m_rows.size() && sub < m_listCols.size()) {
            const size_t col = m_listCols[sub];
            if (m_desc.columns[col].type == LookupColumnType::Color && !m_rows[row].values[col].empty())
                cd->clrText = one::RgbIntToColorRef(ToInt(m_rows[row].values[col]));
        }
        break;
    }
    }
}
