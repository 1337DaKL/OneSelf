#include "pch.h"
#include "Modules/DailyQuestion/DailyQRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"
#include <set>

namespace dailyq {

namespace {

constexpr wchar_t kQuestions[][96] = {
    L"Hôm nay điều gì khiến bạn tự hào về bản thân?",
    L"Một việc nhỏ hôm nay bạn đã làm tốt là gì?",
    L"Hôm nay bạn biết ơn điều gì nhất?",
    L"Điều gì hôm nay làm bạn mỉm cười?",
    L"Nếu được làm lại hôm nay, bạn sẽ đổi điều gì?",
    L"Bạn đã học được điều gì mới hôm nay?",
    L"Hôm nay bạn đã sống đúng với giá trị nào của mình?",
    L"Điều gì đang làm bạn lo lắng, và bạn kiểm soát được phần nào?",
    L"Ai đã giúp đỡ bạn gần đây? Bạn muốn nói gì với họ?",
    L"Hôm nay bạn đã chăm sóc cơ thể mình như thế nào?",
    L"Khoảnh khắc bình yên nhất hôm nay là lúc nào?",
    L"Bạn đã né tránh việc gì hôm nay? Vì sao?",
    L"Một thói quen bạn muốn bắt đầu tuần này là gì?",
    L"Một thói quen bạn muốn bỏ là gì, và điều gì giữ bạn lại?",
    L"Nếu một năm nữa nhìn lại, hôm nay bạn muốn mình nhớ điều gì?",
    L"Điều gì hôm nay tiêu tốn năng lượng của bạn nhiều nhất?",
    L"Điều gì hôm nay nạp lại năng lượng cho bạn?",
    L"Bạn đã nói \"không\" với điều gì hôm nay? Hay đáng lẽ nên nói?",
    L"Mục tiêu quan trọng nhất của bạn lúc này là gì?",
    L"Hôm nay bạn đã tiến gần mục tiêu đó thêm một bước nào?",
    L"Bạn đã mắc sai lầm nào gần đây, và nó dạy bạn điều gì?",
    L"Điều gì ở hiện tại mà tương lai bạn sẽ ước mình trân trọng hơn?",
    L"Bạn đã dành thời gian cho người quan trọng chưa? Bằng cách nào?",
    L"Hôm nay bạn đã tử tế với ai, kể cả với chính mình?",
    L"Cảm xúc nổi bật nhất của bạn hôm nay là gì? Nó đến từ đâu?",
    L"Nếu hôm nay là một chương sách, tên chương sẽ là gì?",
    L"Điều gì bạn đang trì hoãn, và bước nhỏ nhất để bắt đầu là gì?",
    L"Bạn đã nghỉ ngơi đủ chưa? Cơ thể đang cần gì?",
    L"Một điều bạn thấy được tự do khi buông bỏ là gì?",
    L"Hôm nay bạn đã dành bao nhiêu thời gian cho điều thực sự quan trọng?",
    L"Một lời khuyên bạn sẽ tặng chính mình của một năm trước?",
    L"Bạn muốn trở thành người như thế nào, và hôm nay giống đến đâu?",
    L"Một điều giản dị hôm nay mà bạn thấy thật đẹp là gì?",
    L"Điều gì khiến bạn thấy mình đang tiến bộ gần đây?",
    L"Bạn đã thử điều gì mới, hoặc muốn thử điều gì mới?",
    L"Nếu không sợ thất bại, bạn sẽ làm gì tuần này?",
    L"Người bạn ngưỡng mộ có điều gì mà bạn muốn học?",
    L"Hôm nay bạn đã tiêu tiền cho điều gì đáng giá, hoặc không đáng?",
    L"Điều gì bạn cần tha thứ, cho người khác hoặc cho chính mình?",
    L"Một ranh giới nào bạn cần đặt ra để bảo vệ thời gian của mình?",
    L"Hôm nay bạn đã lắng nghe ai thật sự? Điều gì đọng lại?",
    L"Điều gì bạn muốn nhớ về giai đoạn này của cuộc đời?",
    L"Ba việc bạn cần làm ngày mai để thấy mình đã sống trọn vẹn?",
    L"Điều gì hôm nay chứng minh bạn mạnh mẽ hơn bạn nghĩ?",
    L"Bạn đang mang gánh nặng nào không thật sự của mình?",
    L"Một câu nói hoặc ý nghĩ hôm nay đáng được ghi nhớ?",
    L"Hôm nay bạn đã giữ lời hứa nào với bản thân?",
    L"Điều gì khiến bạn thấy biết ơn về công việc hoặc việc học?",
    L"Bạn có đang sống chậm lại đủ để cảm nhận cuộc sống không?",
    L"Một thành công nhỏ gần đây bạn chưa ăn mừng là gì?",
    L"Nếu hôm nay được chấm điểm 1-10, bạn cho mấy điểm và vì sao?",
    L"Điều gì bạn muốn con người của 5 năm nữa nhắc bạn bây giờ?",
    L"Hôm nay bạn đã làm gì cho sức khỏe tinh thần của mình?",
    L"Bạn cần sự giúp đỡ nào và ai có thể giúp?",
    L"Điều gì khiến bạn mất tập trung nhiều nhất, và cách giảm nó?",
    L"Một điều bạn đang chờ đợi với niềm vui là gì?",
    L"Điều gì khiến ngày hôm nay khác với hôm qua?",
    L"Bạn sẽ chuẩn bị gì tối nay để ngày mai nhẹ nhàng hơn?",
    L"Bạn đã sống thật với cảm xúc của mình hôm nay chưa?",
    L"Viết một lời cảm ơn gửi cho chính mình hôm nay.",
};
constexpr int kQuestionCount = static_cast<int>(sizeof(kQuestions) / sizeof(kQuestions[0]));

constexpr char kAnswerSelect[] = "SELECT id, uid, day, question, answer, starred, created_at, updated_at FROM dailyq_answers ";

Answer ReadAnswer(one::IStatement& st)
{
    Answer a;
    a.id = st.GetInt64(0);
    a.uid = st.GetText(1);
    a.day = st.GetText(2);
    a.question = st.GetText(3);
    a.answer = st.GetText(4);
    a.starred = st.GetBool(5);
    a.createdAt = st.GetText(6);
    a.updatedAt = st.GetText(7);
    return a;
}

std::wstring Shorten(const std::wstring& s, size_t n)
{
    return s.size() <= n ? s : s.substr(0, n) + L"…";
}

} // namespace

std::wstring QuestionFor(const one::Date& day, int shift)
{
    // 7 và 13 nguyên tố cùng nhau với số câu hỏi (60) nên chu kỳ lặp dài và thứ tự trông ngẫu nhiên.
    const int64_t k = (day.ToSerial() * 7 + static_cast<int64_t>(shift) * 13) % kQuestionCount;
    return kQuestions[(k + kQuestionCount) % kQuestionCount];
}

void DailyQRepository::Publish(const char* topic)
{
    core_.Events().Publish({ topic, L"", one::Json::object() });
}

// ===========================================================================
// Câu trả lời
// ===========================================================================

std::vector<Answer> DailyQRepository::ListAnswers()
{
    std::vector<Answer> v;
    auto st = core_.Db().Prepare(std::string(kAnswerSelect) + "ORDER BY day DESC");
    while (st->Step())
        v.push_back(ReadAnswer(*st));
    return v;
}

std::optional<Answer> DailyQRepository::GetAnswer(const std::wstring& day)
{
    auto st = core_.Db().Prepare(std::string(kAnswerSelect) + "WHERE day = ?1");
    st->Bind(1, day);
    if (st->Step())
        return ReadAnswer(*st);
    return std::nullopt;
}

void DailyQRepository::SaveAnswer(const std::wstring& day, const std::wstring& question, const std::wstring& answer,
                                   bool starred)
{
    if (!one::Date::Parse(day))
        throw one::Error(L"Ngày không hợp lệ.");
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    auto old = GetAnswer(day);
    if (old) {
        auto st = db.Prepare("UPDATE dailyq_answers SET answer = ?2, starred = ?3, updated_at = ?4 WHERE day = ?1");
        st->Bind(1, day).Bind(2, answer).BindBool(3, starred).Bind(4, now);
        st->Step();
        if (old->answer != answer)
            core_.History().Record(L"answer", old->uid, one::ChangeAction::Update, L"trả lời", Shorten(old->answer, 60),
                                   Shorten(answer, 60));
    } else {
        const std::wstring uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO dailyq_answers(uid, day, question, answer, starred, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?6)");
        st->Bind(1, uid).Bind(2, day).Bind(3, question).Bind(4, answer).BindBool(5, starred).Bind(6, now);
        st->Step();
        core_.History().Record(L"answer", uid, one::ChangeAction::Create, L"", L"", day);
    }
    Publish("letters.changed");
    tx.Commit();
}

void DailyQRepository::DeleteAnswer(const std::wstring& day)
{
    auto old = GetAnswer(day);
    if (!old)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM dailyq_answers WHERE day = ?1");
    st->Bind(1, day);
    st->Step();
    core_.History().Record(L"answer", old->uid, one::ChangeAction::Delete, L"", old->day, L"");
    Publish("letters.changed");
    tx.Commit();
}

bool DailyQRepository::AnsweredToday()
{
    auto a = GetAnswer(one::Date::Today().ToIsoW());
    return a && !a->answer.empty();
}

int DailyQRepository::Streak()
{
    std::set<std::wstring> days;
    auto st = core_.Db().Prepare("SELECT day FROM dailyq_answers WHERE answer <> ''");
    while (st->Step())
        days.insert(st->GetText(0));
    one::Date d = one::Date::Today();
    if (!days.count(d.ToIsoW()))
        d = one::Date::FromSerial(d.ToSerial() - 1);   // hôm nay chưa trả lời vẫn chưa mất chuỗi
    int n = 0;
    while (days.count(d.ToIsoW())) {
        ++n;
        d = one::Date::FromSerial(d.ToSerial() - 1);
    }
    return n;
}

// ===========================================================================
// Cài đặt & nhắc nhở
// ===========================================================================

int DailyQRepository::QuestionShift(const one::Date& day)
{
    auto v = core_.Settings().GetRaw("shift." + day.ToIso());
    return v ? _wtoi(v->c_str()) : 0;
}

void DailyQRepository::SetQuestionShift(const one::Date& day, int shift)
{
    core_.Settings().SetRaw("shift." + day.ToIso(), std::to_wstring(shift));
}

bool DailyQRepository::DailyReminderOn()
{
    auto v = core_.Settings().GetRaw("reminder.daily");
    return !v || *v != L"0";   // mặc định bật
}

void DailyQRepository::SetDailyReminder(bool on)
{
    core_.Settings().SetRaw("reminder.daily", on ? L"1" : L"0");
    SyncReminders();
}

void DailyQRepository::SyncReminders()
{
    auto& rem = core_.Reminders();
    if (DailyReminderOn()) {
        one::ReminderSpec s;
        s.refKey = L"daily-question";
        s.title = L"Câu hỏi hôm nay";
        s.message = L"Dành vài phút trả lời câu hỏi mỗi ngày nhé.";
        s.kind = one::ReminderKind::Daily;
        s.date = one::Date::Today();
        s.minuteOfDay = 21 * 60;
        s.onClick = one::OpenTarget{ kModuleId, one::ViewRequest{} };
        rem.Upsert(s);
    } else {
        rem.Remove(L"daily-question");
    }
}

void DailyQRepository::UpsertAnswer(const Answer& a, bool& created)
{
    created = !GetAnswer(a.day);
    const std::wstring now = one::NowIso();
    auto st = core_.Db().Prepare(
        "INSERT INTO dailyq_answers(uid, day, question, answer, starred, created_at, updated_at) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7) "
        "ON CONFLICT(day) DO UPDATE SET question = excluded.question, answer = excluded.answer, "
        "starred = excluded.starred, updated_at = excluded.updated_at");
    st->Bind(1, a.uid.empty() ? one::NewUid() : a.uid).Bind(2, a.day).Bind(3, a.question).Bind(4, a.answer)
        .BindBool(5, a.starred).Bind(6, a.createdAt.empty() ? now : a.createdAt).Bind(7, a.updatedAt.empty() ? now : a.updatedAt);
    st->Step();
}

void DailyQRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM dailyq_answers;");
}

} // namespace dailyq
