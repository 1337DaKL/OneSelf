#pragma once
// Biểu đồ dùng chung do lõi cung cấp (IUiServices::CreateChart). Module chỉ đưa ChartModel.

#include <string>
#include "ChartModel.h"

class CWnd;

namespace one {

class IChartView {
public:
    virtual ~IChartView() = default;
    virtual CWnd* GetWnd() = 0;                          // cửa sổ con để module đặt vị trí (MoveWindow)
    virtual void  SetModel(const ChartModel& model) = 0;
    virtual void  SetEmptyText(const std::wstring& text) = 0;   // hiện khi chưa có dữ liệu
};

} // namespace one
