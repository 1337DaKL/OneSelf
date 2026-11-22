// pch.h: precompiled header. Chỉ đặt ở đây các header ít thay đổi.

#ifndef PCH_H
#define PCH_H

#include "framework.h"

#include <gdiplus.h>          // vẽ biểu đồ (CChartCtrl); khởi động trong COneSelfApp::InitInstance
#pragma comment(lib, "gdiplus.lib")

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "Core/Sdk/Json.h"   // nlohmann/json khá nặng -> biên dịch sẵn một lần

#endif //PCH_H
