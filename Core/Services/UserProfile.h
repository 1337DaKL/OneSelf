#pragma once
// Hồ sơ người dùng (lưu ở cài đặt lõi "profile.*"): tên, biệt danh, ngày sinh, chiều cao, cân nặng
// + lịch sử cân nặng; tính tuổi và BMI theo ngưỡng châu Á – Thái Bình Dương (WHO 2000, Bộ Y tế VN dùng).

#include <cmath>
#include <optional>
#include <string>
#include <vector>
#include "Core/Sdk/Date.h"
#include "Core/Sdk/ISettings.h"
#include "Core/Sdk/Text.h"

namespace one {

struct WeightRecord {
    Date   date;
    double kg = 0;
};

struct BmiInfo {
    double       bmi = 0;
    std::wstring label;          // "Bình thường"
    std::wstring advice;         // lời khuyên ngắn
    COLORREF     color = RGB(24, 128, 56);
    double       minKg = 0, maxKg = 0;   // khoảng cân nặng "bình thường" cho chiều cao
};

struct UserProfile {
    std::wstring name, nickname;
    Date         birthDate;          // không hợp lệ = chưa nhập
    double       heightCm = 0;       // 0 = chưa nhập
    double       weightKg = 0;
    std::vector<WeightRecord> weights;   // tăng dần theo ngày

    static UserProfile Load(ISettings& s)
    {
        UserProfile p;
        p.name = s.GetString("profile.name");
        p.nickname = s.GetString("profile.nickname");
        if (auto d = Date::Parse(s.GetString("profile.birthDate")))
            p.birthDate = *d;
        p.heightCm = _wtof(s.GetString("profile.heightCm").c_str());
        p.weightKg = _wtof(s.GetString("profile.weightKg").c_str());
        const Json log = s.GetJson("profile.weightLog", Json::array());
        if (log.is_array())
            for (const auto& x : log)
                if (x.is_object())
                    if (auto d = Date::Parse(x.value("d", std::string())))
                        p.weights.push_back({ *d, x.value("kg", 0.0) });
        return p;
    }

    // Lưu; nếu cân nặng đổi thì ghi thêm/sửa bản ghi của hôm nay vào lịch sử (giữ tối đa 730 bản ghi).
    void Save(ISettings& s)
    {
        s.SetString("profile.name", name);
        s.SetString("profile.nickname", nickname);
        s.SetString("profile.birthDate", birthDate.IsValid() ? birthDate.ToIsoW() : L"");
        s.SetString("profile.heightCm", heightCm > 0 ? Num(heightCm) : L"");
        s.SetString("profile.weightKg", weightKg > 0 ? Num(weightKg) : L"");
        if (weightKg > 0) {
            const Date today = Date::Today();
            if (!weights.empty() && weights.back().date == today)
                weights.back().kg = weightKg;
            else if (weights.empty() || std::fabs(weights.back().kg - weightKg) > 0.001)
                weights.push_back({ today, weightKg });
            while (weights.size() > 730)
                weights.erase(weights.begin());
        }
        Json log = Json::array();
        for (const auto& w : weights)
            log.push_back({ { "d", w.date.ToIso() }, { "kg", w.kg } });
        s.SetJson("profile.weightLog", log);
    }

    bool IsEmpty() const { return name.empty() && nickname.empty() && heightCm <= 0 && weightKg <= 0; }

    std::wstring DisplayName() const { return !nickname.empty() ? nickname : name; }

    std::optional<int> Age(const Date& today = Date::Today()) const
    {
        if (!birthDate.IsValid() || today.ToSerial() < birthDate.ToSerial())
            return std::nullopt;
        int age = today.y - birthDate.y;
        if (today.m < birthDate.m || (today.m == birthDate.m && today.d < birthDate.d))
            --age;
        return age;
    }

    std::optional<BmiInfo> Bmi() const
    {
        if (heightCm < 50 || heightCm > 260 || weightKg < 10 || weightKg > 400)
            return std::nullopt;
        const double h = heightCm / 100.0;
        BmiInfo b;
        b.bmi = weightKg / (h * h);
        b.minKg = 18.5 * h * h;
        b.maxKg = 22.9 * h * h;
        if (b.bmi < 16.0) {
            b.label = L"Gầy độ II–III";
            b.advice = L"Thiếu cân nhiều — nên đi khám dinh dưỡng.";
            b.color = RGB(197, 34, 31);
        } else if (b.bmi < 18.5) {
            b.label = L"Thiếu cân";
            b.advice = L"Nên tăng nhẹ khẩu phần, ăn đủ bữa.";
            b.color = RGB(227, 116, 0);
        } else if (b.bmi < 23.0) {
            b.label = L"Bình thường";
            b.advice = L"Giữ thói quen ăn uống và vận động hiện tại.";
            b.color = RGB(24, 128, 56);
        } else if (b.bmi < 25.0) {
            b.label = L"Thừa cân";
            b.advice = L"Nên giảm đồ ngọt/chiên, tăng vận động.";
            b.color = RGB(227, 116, 0);
        } else if (b.bmi < 30.0) {
            b.label = L"Béo phì độ I";
            b.advice = L"Nên giảm cân dần 0,5 kg/tuần, hỏi bác sĩ nếu cần.";
            b.color = RGB(197, 34, 31);
        } else {
            b.label = L"Béo phì độ II";
            b.advice = L"Nên gặp bác sĩ để có kế hoạch giảm cân an toàn.";
            b.color = RGB(197, 34, 31);
        }
        return b;
    }

    static std::wstring Num(double v, int decimals = 1)
    {
        wchar_t buf[32];
        swprintf_s(buf, L"%.*f", decimals, v);
        std::wstring s = buf;
        if (s.find(L'.') != std::wstring::npos) {
            while (!s.empty() && s.back() == L'0')
                s.pop_back();
            if (!s.empty() && s.back() == L'.')
                s.pop_back();
        }
        return s;
    }
    // Hiển thị kiểu Việt Nam: dấu phẩy thập phân.
    static std::wstring NumVi(double v, int decimals = 1)
    {
        std::wstring s = Num(v, decimals);
        for (auto& c : s)
            if (c == L'.')
                c = L',';
        return s;
    }
};

} // namespace one
