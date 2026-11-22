#include "pch.h"
#include "Modules/Meals/MealsView.h"
#include "Modules/Meals/MealsRes.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Money.h"

namespace meals {

namespace {
const COLORREF kText = RGB(32, 33, 36);
const COLORREF kMuted = RGB(95, 99, 104);
const COLORREF kGreen = RGB(24, 128, 56);
const COLORREF kOrange = RGB(227, 116, 0);
const int kPad = 8;

CFont& MakeFont(CFont& f, int weight, int pct)
{
    if (!f.GetSafeHandle()) {
        NONCLIENTMETRICSW ncm{ sizeof(ncm) };
        ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = weight;
        lf.lfHeight = lf.lfHeight * pct / 100;
        f.CreateFontIndirectW(&lf);
    }
    return f;
}
CFont& Font() { static CFont f; return MakeFont(f, FW_NORMAL, 100); }
CFont& Big() { static CFont f; return MakeFont(f, FW_SEMIBOLD, 150); }

void SetDtp(CDateTimeCtrl& c, const Date& d)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(d.y);
    st.wMonth = static_cast<WORD>(d.m);
    st.wDay = static_cast<WORD>(d.d);
    c.SetTime(&st);
}

Date GetDtp(const CDateTimeCtrl& c)
{
    SYSTEMTIME st{};
    const_cast<CDateTimeCtrl&>(c).GetTime(&st);
    return Date(st.wYear, st.wMonth, st.wDay);
}

const wchar_t kDisclaimer[] =
    L"Gợi ý chung cho người có MỘT quả thận bẩm sinh, chức năng thận bình thường: nêm nhạt (≤ 5 g muối/ngày), đạm vừa phải "
    L"(không ăn quá nhiều thịt đỏ, không dùng bột protein), hạn chế đồ chế biến sẵn/đồ hộp/mì gói, uống đủ nước, không tự ý "
    L"dùng thuốc giảm đau NSAID, tránh ăn khế (độc với thận). Đây không phải lời khuyên y tế — nên khám thận định kỳ và hỏi bác sĩ về chế độ ăn riêng.";
} // namespace

BEGIN_MESSAGE_MAP(CMealsView, CWnd)
    ON_WM_SIZE()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_COMMAND_RANGE(ID_MEALS_GENERATE, ID_MEALS_TODAY, &CMealsView::OnCommandRange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_MV_FROM, &CMealsView::OnRangeChange)
    ON_NOTIFY(DTN_DATETIMECHANGE, IDC_MV_TO, &CMealsView::OnRangeChange)
    ON_CBN_SELCHANGE(IDC_MV_DISH, &CMealsView::OnDishPick)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_MV_LIST, &CMealsView::OnListChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_MV_LIST, &CMealsView::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_MV_LIST, &CMealsView::OnListCustomDraw)
END_MESSAGE_MAP()

CMealsView::CMealsView(MealsService& svc) : m_svc(svc)
{
}

CMealsView::~CMealsView()
{
    m_sub.Reset();
    if (GetSafeHwnd())
        DestroyWindow();
}

CButton* CMealsView::AddButton(UINT id, const wchar_t* text, DWORD style)
{
    auto b = std::make_unique<CButton>();
    b->Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, CRect(0, 0, 10, 10), this, id);
    b->SetFont(&Font());
    m_buttons.push_back(std::move(b));
    return m_buttons.back().get();
}

BOOL CMealsView::CreateView(CWnd* parent)
{
    const CString cls = AfxRegisterWndClass(CS_HREDRAW | CS_VREDRAW, ::LoadCursor(nullptr, IDC_ARROW));
    if (!Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(), parent, AFX_IDW_PANE_FIRST))
        return FALSE;
    auto label = [&](const wchar_t* t, UINT id) {
        auto l = std::make_unique<CStatic>();
        l->Create(t, WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE, CRect(), this, id);
        l->SetFont(&Font());
        m_labels.push_back(std::move(l));
    };
    label(L"Từ", IDC_MV_LABEL1);
    m_from.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(), this, IDC_MV_FROM);
    m_from.SetFont(&Font());
    m_from.SetFormat(L"dd/MM/yyyy");
    label(L"đến", IDC_MV_LABEL2);
    m_to.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | DTS_SHORTDATEFORMAT, CRect(), this, IDC_MV_TO);
    m_to.SetFont(&Font());
    m_to.SetFormat(L"dd/MM/yyyy");
    const wchar_t* slots[] = { L"Sáng", L"Trưa", L"Tối" };
    for (int i = 0; i < 3; ++i)
        AddButton(IDC_MV_SLOT_FIRST + i, slots[i], BS_AUTOCHECKBOX)->SetCheck(BST_CHECKED);
    const wchar_t* days[] = { L"T2", L"T3", L"T4", L"T5", L"T6", L"T7", L"CN" };
    for (int i = 0; i < 7; ++i)
        AddButton(IDC_MV_DAY_FIRST + i, days[i], BS_AUTOCHECKBOX)->SetCheck(BST_CHECKED);
    AddButton(IDC_MV_OVERWRITE, L"Ghi đè bữa đã có", BS_AUTOCHECKBOX);
    AddButton(ID_MEALS_GENERATE, L"Sinh thực đơn");
    label(L"Ngân sách ăn/ngày", IDC_MV_LABEL3);
    m_budget.CreateEx(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(), this,
                      IDC_MV_BUDGET);
    m_budget.SetFont(&Font());
    AddButton(ID_MEALS_SAVEBUDGET, L"Lưu");
    AddButton(ID_MEALS_REROLL, L"Đổi món khác");
    m_dish.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, CRect(0, 0, 10, 300), this, IDC_MV_DISH);
    m_dish.SetFont(&Font());
    AddButton(ID_MEALS_EATEN, L"Đã ăn / chưa");
    AddButton(ID_MEALS_DELETE, L"Xóa bữa");
    AddButton(ID_MEALS_DISHES, L"Danh sách món...");
    AddButton(ID_MEALS_TODAY, L"Tuần này");

    m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                      LVS_NOSORTHEADER,
                  CRect(), this, IDC_MV_LIST);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_list.SetFont(&Font());
    m_list.InsertColumn(0, L"Ngày", LVCFMT_LEFT, 110);
    m_list.InsertColumn(1, L"Bữa", LVCFMT_LEFT, 50);
    m_list.InsertColumn(2, L"Món", LVCFMT_LEFT, 220);
    m_list.InsertColumn(3, L"Ước tính", LVCFMT_RIGHT, 80);
    m_list.InsertColumn(4, L"Đã ăn", LVCFMT_CENTER, 55);
    m_list.InsertColumn(5, L"Lưu ý", LVCFMT_LEFT, 260);
    m_info.Create(L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, CRect(), this, IDC_MV_INFO);
    m_info.SetFont(&Font());
    m_chart = m_svc.Core().Ui().CreateChart(this, 8130);
    m_chart->SetEmptyText(L"Chưa có thực đơn trong khoảng ngày này. Bấm \"Sinh thực đơn\".");
    m_chart->GetWnd()->ShowWindow(SW_SHOW);

    const Date today = Date::Today();
    const Date monday = today.AddDays(-((today.DayOfWeek() + 6) % 7));
    SetDtp(m_from, monday);
    SetDtp(m_to, monday.AddDays(6));
    m_sub = m_svc.Core().Events().Subscribe("meals.*", [this](const one::Event&) {
        if (GetSafeHwnd() && !m_filling)
            Reload();
    });
    Reload();
    return TRUE;
}

Date CMealsView::From() const { return GetDtp(m_from); }
Date CMealsView::To() const { return GetDtp(m_to); }

void CMealsView::FillDishes()
{
    m_dishes = m_svc.Dishes(true);
    m_dish.ResetContent();
    m_dish.AddString(L"— chọn món cho bữa —");
    for (const auto& d : m_dishes)
        m_dish.AddString((d.name + L"  (" + one::FormatMoneyShort(d.cost) + L")").c_str());
    m_dish.SetCurSel(0);
}

void CMealsView::Reload()
{
    const int64_t keep = SelectedMeal();
    m_filling = true;
    m_budget.SetWindowTextW(one::FormatMoney(m_svc.DailyBudget(), false).c_str());
    m_svc.Core().Ui().RunGuarded(L"tải thực đơn", [&] {
        FillDishes();
        m_meals = m_svc.Plan(From(), To());
    });
    m_list.SetRedraw(FALSE);
    m_list.DeleteAllItems();
    static const wchar_t* dayNames[] = { L"CN", L"T2", L"T3", L"T4", L"T5", L"T6", L"T7" };
    int64_t total = 0, eaten = 0;
    std::map<int64_t, int64_t> perDay;
    for (int i = 0; i < static_cast<int>(m_meals.size()); ++i) {
        const PlannedMeal& m = m_meals[static_cast<size_t>(i)];
        m_list.InsertItem(i, (std::wstring(dayNames[m.date.DayOfWeek()]) + L" " + m.date.ToDisplay()).c_str());
        m_list.SetItemData(i, static_cast<DWORD_PTR>(m.id));
        m_list.SetItemText(i, 1, SlotName(m.slot));
        m_list.SetItemText(i, 2, m.dishName.c_str());
        m_list.SetItemText(i, 3, one::FormatMoney(m.cost).c_str());
        m_list.SetItemText(i, 4, m.eaten ? L"✓" : L"");
        m_list.SetItemText(i, 5, m.note.c_str());
        total += m.cost;
        if (m.eaten)
            eaten += m.cost;
        perDay[m.date.ToSerial()] += m.cost;
        if (m.id == keep)
            m_list.SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    m_list.SetRedraw(TRUE);
    m_filling = false;

    const int64_t days = (std::max<int64_t>)(1, To().ToSerial() - From().ToSerial() + 1);
    const int64_t budget = m_svc.DailyBudget() * days;
    std::wstring info = L"Khoảng " + From().ToDisplay() + L" – " + To().ToDisplay() + L": dự kiến " + one::FormatMoney(total) +
                        L" / ngân sách " + one::FormatMoney(budget) + L" (" + std::to_wstring(days) + L" ngày × " +
                        one::FormatMoney(m_svc.DailyBudget()) + L") · đã ăn " + one::FormatMoney(eaten) +
                        (total > budget ? L"  ⚠ vượt ngân sách" : L"") +
                        L"\r\nPhân bổ: sáng " + one::FormatMoney(m_svc.SlotBudget(Breakfast)) + L", trưa " +
                        one::FormatMoney(m_svc.SlotBudget(Lunch)) + L", tối " + one::FormatMoney(m_svc.SlotBudget(Dinner)) +
                        L" · " + std::to_wstring(m_dishes.size()) + L" món đang dùng";
    m_info.SetWindowTextW(info.c_str());

    one::ChartModel model;
    model.title = L"Chi phí ăn uống dự kiến theo ngày";
    model.xAxis = one::AxisKind::Date;
    model.yFormat = one::ValueFmt::MoneyVnd;
    model.yMin = 0;
    model.xMin = static_cast<double>(From().ToSerial());
    model.xMax = static_cast<double>(To().ToSerial());
    one::ChartSeries s;
    s.name = L"Dự kiến";
    s.kind = one::SeriesKind::Bar;
    s.color = kOrange;
    for (const auto& kv : perDay)
        s.points.push_back({ static_cast<double>(kv.first), static_cast<double>(kv.second), {}, false });
    if (!s.points.empty())
        model.series.push_back(std::move(s));
    model.targets.push_back({ static_cast<double>(m_svc.DailyBudget()), L"Ngân sách/ngày", RGB(217, 48, 37) });
    m_chart->SetModel(model);
    UpdateButtons();
    Layout();
}

int64_t CMealsView::SelectedMeal() const
{
    const int sel = m_list.GetNextItem(-1, LVNI_SELECTED);
    return sel >= 0 ? static_cast<int64_t>(m_list.GetItemData(sel)) : 0;
}

void CMealsView::UpdateButtons()
{
    const bool sel = SelectedMeal() != 0;
    for (UINT id : { ID_MEALS_REROLL, ID_MEALS_EATEN, ID_MEALS_DELETE })
        GetDlgItem(id)->EnableWindow(sel);
    m_dish.EnableWindow(sel);
}

void CMealsView::OnCommandRange(UINT id)
{
    const int64_t meal = SelectedMeal();
    switch (id) {
    case ID_MEALS_GENERATE: {
        GenerateOptions o;
        o.from = From();
        o.to = To();
        for (int i = 0; i < 3; ++i)
            o.slots[i] = IsDlgButtonChecked(IDC_MV_SLOT_FIRST + i) == BST_CHECKED;
        o.weekdays = 0;
        for (int i = 0; i < 7; ++i)
            if (IsDlgButtonChecked(IDC_MV_DAY_FIRST + i) == BST_CHECKED)
                o.weekdays |= static_cast<uint8_t>(1u << i);
        o.overwrite = IsDlgButtonChecked(IDC_MV_OVERWRITE) == BST_CHECKED;
        int n = 0;
        m_filling = true;
        const bool ok = m_svc.Core().Ui().RunGuarded(L"sinh thực đơn", [&] { n = m_svc.Generate(o); });
        m_filling = false;
        if (ok) {
            Reload();
            m_svc.Core().Ui().SetStatusText(L"Đã sinh " + std::to_wstring(n) + L" bữa." +
                                            (n == 0 ? L" (Các bữa đã có sẵn — chọn \"Ghi đè\" để sinh lại.)" : L""));
        }
        break;
    }
    case ID_MEALS_REROLL:
        if (meal)
            m_svc.Core().Ui().RunGuarded(L"đổi món", [&] { m_svc.Reroll(meal); });
        break;
    case ID_MEALS_EATEN:
        for (const auto& m : m_meals)
            if (m.id == meal)
                m_svc.Core().Ui().RunGuarded(L"đánh dấu đã ăn", [&] { m_svc.SetEaten(meal, !m.eaten); });
        break;
    case ID_MEALS_DELETE:
        if (meal)
            m_svc.Core().Ui().RunGuarded(L"xóa bữa", [&] { m_svc.DeleteMeal(meal); });
        break;
    case ID_MEALS_DISHES:
        m_svc.Core().Ui().EditLookup(m_svc.DishLookup());
        Reload();
        break;
    case ID_MEALS_SAVEBUDGET: {
        CString s;
        m_budget.GetWindowTextW(s);
        auto v = one::ParseMoney(s.GetString());
        if (!v) {
            AfxMessageBox(L"Ngân sách không hợp lệ. Ví dụ: 100000, 100k, 0,12tr.", MB_ICONWARNING);
            break;
        }
        if (m_svc.Core().Ui().RunGuarded(L"lưu ngân sách", [&] { m_svc.SetDailyBudget(*v); }))
            Reload();
        break;
    }
    case ID_MEALS_TODAY: {
        const Date today = Date::Today();
        const Date monday = today.AddDays(-((today.DayOfWeek() + 6) % 7));
        SetDtp(m_from, monday);
        SetDtp(m_to, monday.AddDays(6));
        Reload();
        break;
    }
    default: break;
    }
}

void CMealsView::OnRangeChange(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    if (To().ToSerial() < From().ToSerial())
        SetDtp(m_to, From());
    Reload();
}

void CMealsView::OnDishPick()
{
    const int sel = m_dish.GetCurSel();
    const int64_t meal = SelectedMeal();
    if (sel <= 0 || !meal || sel - 1 >= static_cast<int>(m_dishes.size()))
        return;
    const int64_t dish = m_dishes[static_cast<size_t>(sel - 1)].id;
    m_svc.Core().Ui().RunGuarded(L"chọn món", [&] { m_svc.SetDish(meal, dish); });
}

void CMealsView::OnListChanged(NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    auto* nm = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    if (!m_filling && (nm->uChanged & LVIF_STATE) && ((nm->uNewState ^ nm->uOldState) & LVIS_SELECTED)) {
        m_dish.SetCurSel(0);
        UpdateButtons();
    }
}

void CMealsView::OnListDblClk(NMHDR*, LRESULT* pResult)
{
    *pResult = 0;
    OnCommandRange(ID_MEALS_EATEN);
}

void CMealsView::OnListCustomDraw(NMHDR* pNMHDR, LRESULT* pResult)
{
    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    *pResult = CDRF_DODEFAULT;
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *pResult = CDRF_NOTIFYITEMDRAW;
    } else if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        const size_t row = cd->nmcd.dwItemSpec;
        if (row < m_meals.size()) {
            if (m_meals[row].eaten)
                cd->clrText = kGreen;
            else if (m_meals[row].date == Date::Today())
                cd->clrText = kText;
            else
                cd->clrText = m_meals[row].date.ToSerial() < Date::Today().ToSerial() ? kMuted : kText;
            if (m_meals[row].date == Date::Today())
                cd->clrTextBk = RGB(254, 247, 224);
        }
    }
}

void CMealsView::Layout()
{
    if (!m_list.GetSafeHwnd())
        return;
    CRect rc;
    GetClientRect(&rc);
    CClientDC dc(this);
    CFont* old = dc.SelectObject(&Big());
    m_headerH = 8 + dc.GetTextExtent(L"Ág").cy + 6;
    dc.SelectObject(&Font());
    const int lineH = dc.GetTextExtent(L"Ág").cy;
    const int btnH = lineH + 10;
    auto width = [&](CWnd* w, int extra) {
        CString t;
        w->GetWindowTextW(t);
        return dc.GetTextExtent(t).cx + extra;
    };
    int x = kPad, y = m_headerH;
    auto place = [&](CWnd* w, int wdt) {
        w->MoveWindow(x, y, wdt, w == &m_dish ? 300 : btnH);
        x += wdt + 4;
    };
    place(m_labels[0].get(), width(m_labels[0].get(), 4));
    place(&m_from, 105);
    place(m_labels[1].get(), width(m_labels[1].get(), 4));
    place(&m_to, 105);
    x += 8;
    for (int i = 0; i < 3; ++i)
        place(GetDlgItem(IDC_MV_SLOT_FIRST + i), width(GetDlgItem(IDC_MV_SLOT_FIRST + i), 26));
    x += 8;
    for (int i = 0; i < 7; ++i)
        place(GetDlgItem(IDC_MV_DAY_FIRST + i), width(GetDlgItem(IDC_MV_DAY_FIRST + i), 24));
    x += 8;
    place(GetDlgItem(IDC_MV_OVERWRITE), width(GetDlgItem(IDC_MV_OVERWRITE), 26));
    place(GetDlgItem(ID_MEALS_GENERATE), width(GetDlgItem(ID_MEALS_GENERATE), 24));
    x = kPad;
    y += btnH + 6;
    place(m_labels[2].get(), width(m_labels[2].get(), 4));
    place(&m_budget, 90);
    place(GetDlgItem(ID_MEALS_SAVEBUDGET), width(GetDlgItem(ID_MEALS_SAVEBUDGET), 24));
    x += 14;
    place(GetDlgItem(ID_MEALS_REROLL), width(GetDlgItem(ID_MEALS_REROLL), 24));
    place(&m_dish, 220);
    for (UINT id : { ID_MEALS_EATEN, ID_MEALS_DELETE })
        place(GetDlgItem(id), width(GetDlgItem(id), 24));
    x += 14;
    for (UINT id : { ID_MEALS_DISHES, ID_MEALS_TODAY })
        place(GetDlgItem(id), width(GetDlgItem(id), 24));
    y += btnH + 6;
    m_info.MoveWindow(kPad, y, rc.Width() - 2 * kPad, 2 * lineH + 4);
    y += 2 * lineH + 10;
    const int bodyH = (std::max)(10, static_cast<int>(rc.bottom) - kPad - y);
    const int listW = (rc.Width() - 3 * kPad) * 62 / 100;
    m_list.MoveWindow(kPad, y, listW, bodyH);
    const int cx = kPad * 2 + listW, cw = (std::max)(10, static_cast<int>(rc.right) - kPad - cx);
    m_chart->GetWnd()->MoveWindow(cx, y, cw, (std::min)(bodyH, 260));
    dc.SelectObject(old);
    Invalidate(FALSE);
}

void CMealsView::OnSize(UINT nType, int cx, int cy)
{
    CWnd::OnSize(nType, cx, cy);
    Layout();
}

void CMealsView::OnPaint()
{
    CPaintDC pdc(this);
    CRect rc;
    GetClientRect(&rc);
    CMemDC mem(pdc, this);
    CDC& dc = mem.GetDC();
    dc.FillSolidRect(rc, ::GetSysColor(COLOR_WINDOW));
    dc.SetBkMode(TRANSPARENT);
    CFont* old = dc.SelectObject(&Big());
    dc.SetTextColor(kText);
    dc.TextOutW(kPad + 4, 6, L"Ăn uống");
    // Lưu ý sức khỏe dưới biểu đồ
    CRect chart;
    m_chart->GetWnd()->GetWindowRect(&chart);
    ScreenToClient(&chart);
    dc.SelectObject(&Font());
    dc.SetTextColor(kMuted);
    CRect note(chart.left, chart.bottom + 10, chart.right, rc.bottom - kPad);
    dc.DrawTextW(kDisclaimer, -1, &note, DT_WORDBREAK | DT_NOPREFIX);
    dc.SelectObject(old);
}

HBRUSH CMealsView::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    if (nCtlColor == CTLCOLOR_STATIC || nCtlColor == CTLCOLOR_BTN) {
        pDC->SetBkColor(::GetSysColor(COLOR_WINDOW));
        pDC->SetTextColor(pWnd == &m_info ? kMuted : kText);
        return ::GetSysColorBrush(COLOR_WINDOW);
    }
    return CWnd::OnCtlColor(pDC, pWnd, nCtlColor);
}

} // namespace meals
