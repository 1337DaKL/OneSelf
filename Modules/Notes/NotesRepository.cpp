#include "pch.h"
#include "Modules/Notes/NotesRepository.h"
#include "Core/Sdk/Errors.h"
#include "Core/Sdk/Text.h"

namespace notes {

namespace {
constexpr char kSelect[] = "SELECT id, uid, title, body, pinned, color, created_at, updated_at FROM notes_notes ";

Note Read(one::IStatement& st)
{
    Note n;
    n.id = st.GetInt64(0);
    n.uid = st.GetText(1);
    n.title = st.GetText(2);
    n.body = st.GetText(3);
    n.pinned = st.GetBool(4);
    n.color = st.GetOptInt64(5);
    n.createdAt = st.GetText(6);
    n.updatedAt = st.GetText(7);
    return n;
}

std::wstring Lower(std::wstring s)
{
    if (!s.empty())
        ::CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
    return s;
}

std::wstring Shorten(const std::wstring& s, size_t n)
{
    return s.size() <= n ? s : s.substr(0, n) + L"…";
}
} // namespace

std::vector<Note> NotesRepository::List(const std::wstring& filter)
{
    std::vector<Note> v;
    auto st = core_.Db().Prepare(std::string(kSelect) + "ORDER BY pinned DESC, updated_at DESC, id DESC");
    const std::wstring f = Lower(filter);
    while (st->Step()) {
        Note n = Read(*st);
        if (!f.empty() && Lower(n.title).find(f) == std::wstring::npos && Lower(n.body).find(f) == std::wstring::npos)
            continue;
        v.push_back(std::move(n));
    }
    return v;
}

std::optional<Note> NotesRepository::Get(int64_t id)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE id = ?1");
    st->Bind(1, id);
    if (st->Step())
        return Read(*st);
    return std::nullopt;
}

std::optional<Note> NotesRepository::FindByUid(const std::wstring& uid)
{
    auto st = core_.Db().Prepare(std::string(kSelect) + "WHERE uid = ?1");
    st->Bind(1, uid);
    if (st->Step())
        return Read(*st);
    return std::nullopt;
}

int64_t NotesRepository::Save(Note n)
{
    if (n.title.empty())
        n.title = L"(Không tiêu đề)";
    if (n.title.size() > 300)
        throw one::Error(L"Tiêu đề quá dài (tối đa 300 ký tự).");
    auto& db = core_.Db();
    one::Transaction tx(db);
    const std::wstring now = one::NowIso();
    const bool create = n.id == 0;
    if (create) {
        if (n.uid.empty())
            n.uid = one::NewUid();
        auto st = db.Prepare(
            "INSERT INTO notes_notes(uid, title, body, pinned, color, created_at, updated_at) "
            "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?6)");
        st->Bind(1, n.uid).Bind(2, n.title).Bind(3, n.body).BindBool(4, n.pinned).BindOpt(5, n.color).Bind(6, now);
        st->Step();
        n.id = db.LastInsertId();
        core_.History().Record(L"note", n.uid, one::ChangeAction::Create, L"", L"", n.title);
    } else {
        auto old = Get(n.id);
        if (!old)
            throw one::Error(L"Ghi chú không còn tồn tại.");
        n.uid = old->uid;
        auto st = db.Prepare(
            "UPDATE notes_notes SET title = ?2, body = ?3, pinned = ?4, color = ?5, updated_at = ?6 WHERE id = ?1");
        st->Bind(1, n.id).Bind(2, n.title).Bind(3, n.body).BindBool(4, n.pinned).BindOpt(5, n.color).Bind(6, now);
        st->Step();
        if (old->title != n.title)
            core_.History().Record(L"note", n.uid, one::ChangeAction::Update, L"title", old->title, n.title);
        if (old->body != n.body)
            core_.History().Record(L"note", n.uid, one::ChangeAction::Update, L"body", Shorten(old->body, 80),
                                   Shorten(n.body, 80));
        if (old->pinned != n.pinned)
            core_.History().Record(L"note", n.uid, one::ChangeAction::Update, L"pinned", old->pinned ? L"ghim" : L"",
                                   n.pinned ? L"ghim" : L"");
    }
    core_.Events().Publish({ "notes.note.saved", L"", { { "uid", one::ToUtf8(n.uid) }, { "title", one::ToUtf8(n.title) } } });
    tx.Commit();
    return n.id;
}

void NotesRepository::Delete(int64_t id)
{
    auto n = Get(id);
    if (!n)
        return;
    auto& db = core_.Db();
    one::Transaction tx(db);
    auto st = db.Prepare("DELETE FROM notes_notes WHERE id = ?1");
    st->Bind(1, id);
    st->Step();
    core_.History().Record(L"note", n->uid, one::ChangeAction::Delete, L"", n->title, L"");
    core_.Events().Publish({ "notes.note.deleted", L"", { { "uid", one::ToUtf8(n->uid) } } });
    tx.Commit();
}

void NotesRepository::Upsert(const Note& n, bool& created)
{
    auto existing = FindByUid(n.uid);
    created = !existing;
    const std::wstring now = one::NowIso();
    auto st = core_.Db().Prepare(
        "INSERT INTO notes_notes(uid, title, body, pinned, color, created_at, updated_at) VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7) "
        "ON CONFLICT(uid) DO UPDATE SET title = excluded.title, body = excluded.body, pinned = excluded.pinned, "
        "color = excluded.color, updated_at = excluded.updated_at");
    st->Bind(1, n.uid).Bind(2, n.title).Bind(3, n.body).BindBool(4, n.pinned).BindOpt(5, n.color)
        .Bind(6, n.createdAt.empty() ? now : n.createdAt).Bind(7, n.updatedAt.empty() ? now : n.updatedAt);
    st->Step();
}

void NotesRepository::ClearAll()
{
    core_.Db().Exec("DELETE FROM notes_notes;");
}

} // namespace notes
