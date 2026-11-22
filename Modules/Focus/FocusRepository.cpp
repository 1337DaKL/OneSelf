#include "pch.h"
#include "Modules/Focus/FocusRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <algorithm>

namespace focus {

namespace {

std::wstring Lower(std::wstring s)
{
    for (auto& c : s)
        c = static_cast<wchar_t>(::towlower(c));
    return s;
}

std::wstring Trim(const std::wstring& s)
{
    const wchar_t* ws = L" \t\r\n";
    const size_t a = s.find_first_not_of(ws);
    if (a == std::wstring::npos)
        return L"";
    return s.substr(a, s.find_last_not_of(ws) - a + 1);
}

} // namespace

std::wstring DefaultRulesText()
{
    return
        L"# Mỗi dòng: Tên hiển thị | từ khóa 1; từ khóa 2 | 1 nếu là mạng xã hội, 0 nếu không\r\n"
        L"# Trình duyệt: từ khóa khớp với tiêu đề tab. Ứng dụng khác: từ khóa khớp với tên file .exe.\r\n"
        L"# Dòng đứng trên được ưu tiên. Dòng bắt đầu bằng # là ghi chú.\r\n"
        L"Messenger|messenger|1\r\n"
        L"Facebook|facebook|1\r\n"
        L"Instagram|instagram|1\r\n"
        L"TikTok|tiktok|1\r\n"
        L"YouTube|youtube|1\r\n"
        L"X (Twitter)|twitter; / x; on x:|1\r\n"
        L"Threads|threads|1\r\n"
        L"Reddit|reddit|1\r\n"
        L"Zalo|zalo|1\r\n"
        L"Telegram|telegram|1\r\n"
        L"Discord|discord|1\r\n"
        L"Pinterest|pinterest|1\r\n"
        L"Snapchat|snapchat|1\r\n"
        L"Twitch|twitch|1\r\n"
        L"Netflix|netflix|0\r\n"
        L"Gmail|gmail; inbox|0\r\n"
        L"Google Docs|google docs; google sheets; google slides|0\r\n"
        L"GitHub|github|0\r\n"
        L"Stack Overflow|stack overflow; stackoverflow|0\r\n"
        L"ChatGPT|chatgpt|0\r\n"
        L"Claude|claude|0\r\n"
        L"Wikipedia|wikipedia|0\r\n"
        L"VnExpress|vnexpress|0\r\n"
        L"Tuổi Trẻ|tuoi tre; tuổi trẻ|0\r\n"
        L"Shopee|shopee|0\r\n"
        L"Lazada|lazada|0\r\n"
        L"Google (tìm kiếm)|google search; - google|0\r\n";
}

std::vector<Rule> ParseRules(const std::wstring& text, std::wstring* errors)
{
    std::vector<Rule> out;
    size_t pos = 0, lineNo = 0;
    while (pos <= text.size()) {
        size_t e = text.find(L'\n', pos);
        if (e == std::wstring::npos)
            e = text.size();
        std::wstring line = Trim(text.substr(pos, e - pos));
        pos = e + 1;
        ++lineNo;
        if (line.empty() || line[0] == L'#')
            continue;
        const size_t a = line.find(L'|');
        const size_t b = a == std::wstring::npos ? a : line.find(L'|', a + 1);
        if (a == std::wstring::npos || b == std::wstring::npos) {
            if (errors)
                *errors += L"Dòng " + std::to_wstring(lineNo) + L": thiếu dấu | (cần dạng Tên | từ khóa | 1)\n";
            continue;
        }
        Rule r;
        r.label = Trim(line.substr(0, a));
        const std::wstring kws = line.substr(a + 1, b - a - 1);
        size_t p = 0;
        while (p <= kws.size()) {
            size_t q = kws.find(L';', p);
            if (q == std::wstring::npos)
                q = kws.size();
            const std::wstring k = Lower(Trim(kws.substr(p, q - p)));
            if (!k.empty())
                r.keywords.push_back(k);
            p = q + 1;
        }
        const std::wstring flag = Trim(line.substr(b + 1));
        r.social = flag == L"1";
        if (r.label.empty() || r.keywords.empty()) {
            if (errors)
                *errors += L"Dòng " + std::to_wstring(lineNo) + L": thiếu tên hoặc từ khóa\n";
            continue;
        }
        out.push_back(std::move(r));
    }
    return out;
}

void FocusRepository::Publish(const char* topic)
{
    core_.Events().Publish({ topic, L"", one::Json::object() });
}

Settings FocusRepository::Load()
{
    Settings s;
    auto& st = core_.Settings();
    s.enabled = st.GetBool("enabled", true);
    s.limitMinutes = static_cast<int>(st.GetInt("limit_min", 30));
    s.repeatMinutes = static_cast<int>(st.GetInt("repeat_min", 10));
    s.limitMinutes = (std::max)(1, (std::min)(s.limitMinutes, 24 * 60));
    s.repeatMinutes = (std::max)(1, (std::min)(s.repeatMinutes, 240));
    return s;
}

void FocusRepository::Save(const Settings& s)
{
    auto& st = core_.Settings();
    st.SetBool("enabled", s.enabled);
    st.SetInt("limit_min", (std::max)(1, (std::min)(s.limitMinutes, 24 * 60)));
    st.SetInt("repeat_min", (std::max)(1, (std::min)(s.repeatMinutes, 240)));
    Publish("focus.settings");
}

std::wstring FocusRepository::RulesText()
{
    std::wstring t = core_.Settings().GetString("rules");
    return Trim(t).empty() ? DefaultRulesText() : t;
}

void FocusRepository::SaveRulesText(const std::wstring& text)
{
    core_.Settings().SetString("rules", text);
    Publish("focus.settings");
}

void FocusRepository::AddUsage(const std::wstring& dayIso, Kind kind, const std::wstring& name, int seconds, bool social)
{
    if (seconds <= 0 || name.empty())
        return;
    auto st = core_.Db().Prepare(
        "INSERT INTO focus_usage(day, kind, name, seconds, social) VALUES(?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(day, kind, name) DO UPDATE SET seconds = seconds + excluded.seconds, social = excluded.social");
    st->Bind(1, dayIso).Bind(2, kind == Kind::App ? L"app" : L"site").Bind(3, name).Bind(4, seconds).BindBool(5, social);
    st->Step();
}

std::vector<UsageRow> FocusRepository::Usage(const one::Date& from, const one::Date& to)
{
    std::vector<UsageRow> out;
    auto st = core_.Db().Prepare(
        "SELECT kind, name, SUM(seconds), MAX(social) FROM focus_usage WHERE day >= ?1 AND day <= ?2 "
        "GROUP BY kind, name ORDER BY SUM(seconds) DESC");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step()) {
        UsageRow r;
        r.kind = st->GetText(0) == L"site" ? Kind::Site : Kind::App;
        r.name = st->GetText(1);
        r.seconds = st->GetInt(2);
        r.social = st->GetBool(3);
        out.push_back(std::move(r));
    }
    return out;
}

// Mạng xã hội: các dòng được đánh dấu social. Trình duyệt chỉ ghi dòng "app" với social=0 nên không bị đếm trùng.
int FocusRepository::SocialSeconds(const one::Date& day)
{
    auto st = core_.Db().Prepare("SELECT COALESCE(SUM(seconds), 0) FROM focus_usage WHERE day = ?1 AND social = 1");
    st->BindDate(1, day);
    return st->Step() ? st->GetInt(0) : 0;
}

int FocusRepository::TotalSeconds(const one::Date& day)
{
    auto st = core_.Db().Prepare("SELECT COALESCE(SUM(seconds), 0) FROM focus_usage WHERE day = ?1 AND kind = 'app'");
    st->BindDate(1, day);
    return st->Step() ? st->GetInt(0) : 0;
}

std::map<int64_t, int> FocusRepository::SocialByDay(const one::Date& from, const one::Date& to)
{
    std::map<int64_t, int> out;
    auto st = core_.Db().Prepare(
        "SELECT day, SUM(seconds) FROM focus_usage WHERE day >= ?1 AND day <= ?2 AND social = 1 GROUP BY day");
    st->BindDate(1, from).BindDate(2, to);
    while (st->Step())
        if (auto d = one::Date::Parse(st->GetText(0)))
            out[d->ToSerial()] = st->GetInt(1);
    return out;
}

void FocusRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM focus_usage;");
    Publish("focus.updated");
}

void FocusRepository::Prune(int keepDays)
{
    auto st = core_.Db().Prepare("DELETE FROM focus_usage WHERE day < ?1");
    st->BindDate(1, one::Date::Today().AddDays(-keepDays));
    st->Step();
}

} // namespace focus
