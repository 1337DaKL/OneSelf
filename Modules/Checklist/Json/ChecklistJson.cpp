#include "pch.h"
#include "Modules/Checklist/Json/ChecklistJson.h"
#include "Modules/Checklist/Service/ChecklistService.h"
#include "Core/Sdk/JsonReader.h"
#include "Core/Sdk/Text.h"
#include "Core/Sdk/Errors.h"
#include <set>

namespace checklist {

using one::Json;
using one::FromUtf8;
using one::ToUtf8;

namespace {
const char* const kDayCodes[] = { "T2", "T3", "T4", "T5", "T6", "T7", "CN" };

std::string Idx(const std::string& p, size_t i)
{
    return p + "[" + std::to_string(i) + "]";
}
} // namespace

void ImportChecklistJson(ChecklistService& svc, const Json& data, const one::ImportOptions& opt,
                         one::ImportReport& rep)
{
    one::JsonReader r(rep);
    if (!data.is_object()) {
        r.Fail("data", L"phải là object");
        return;
    }
    r.CheckKeys(data, "data", { "items", "checks" });
    if (opt.mode == one::ImportMode::Replace) {
        rep.removed += static_cast<int>(one::QueryInt(svc.Core().Db(), "SELECT COUNT(*) FROM checklist_items"));
        svc.ClearAll();
    }

    std::set<std::wstring> seen;
    if (const Json* arr = r.Array(data, "items", "data")) {
        for (size_t i = 0; i < arr->size(); ++i) {
            const Json& o = (*arr)[i];
            const std::string p = Idx("data.items", i);
            if (!o.is_object()) {
                r.Fail(p, L"phải là object");
                continue;
            }
            r.CheckKeys(o, p, { "id", "title", "note", "repeat", "days", "date", "due", "active", "start" });
            const int before = r.Errors();
            Item it;
            auto id = r.Str(o, "id", p, true);
            it.title = r.Str(o, "title", p, true).value_or(L"");
            it.note = r.Str(o, "note", p).value_or(L"");
            const std::wstring rep_ = r.Str(o, "repeat", p).value_or(L"daily");
            if (auto rp = RepeatFromCode(ToUtf8(rep_)))
                it.repeat = *rp;
            else
                r.Fail(p + ".repeat", L"phải là \"daily\", \"weekly\" hoặc \"once\"");
            if (it.repeat == Repeat::Weekly) {
                it.weekdays = 0;
                if (const Json* days = r.Array(o, "days", p)) {
                    for (size_t k = 0; k < days->size(); ++k) {
                        const Json& d = (*days)[k];
                        bool ok = false;
                        if (d.is_string())
                            for (int w = 0; w < 7; ++w)
                                if (d.get<std::string>() == kDayCodes[w]) {
                                    it.weekdays |= static_cast<uint8_t>(1u << w);
                                    ok = true;
                                }
                        if (!ok)
                            r.Fail(Idx(p + ".days", k), L"phải là một trong T2, T3, T4, T5, T6, T7, CN");
                    }
                }
                if (!it.weekdays)
                    r.Fail(p + ".days", L"việc lặp theo thứ cần ít nhất một thứ");
            }
            if (it.repeat == Repeat::Once) {
                if (auto d = r.DateIso(o, "date", p, true))
                    it.onceDate = *d;
            }
            if (auto due = r.Str(o, "due", p)) {
                if (auto m = ParseHm(*due))
                    it.dueMinute = *m;
                else
                    r.Fail(p + ".due", L"giờ phải dạng HH:MM");
            }
            it.active = r.Bool(o, "active", p).value_or(true);
            if (auto s = r.DateIso(o, "start", p))
                it.startDate = *s;
            if (!id || r.Errors() != before)
                continue;
            if (!seen.insert(*id).second) {
                r.Fail(p + ".id", L"trùng id \"" + *id + L"\"");
                continue;
            }
            it.uid = *id;
            try {
                if (auto existing = svc.FindByUid(it.uid)) {
                    it.id = existing->id;
                    svc.Save(it);
                    ++rep.updated;
                } else {
                    it.sortOrder = static_cast<int64_t>(i + 1) * 10;
                    svc.Save(it);
                    ++rep.added;
                }
            } catch (const std::exception& e) {
                r.Fail(p, one::WhatW(e));
            }
        }
    }
    if (r.Errors())
        return;

    if (const Json* arr = r.Array(data, "checks", "data")) {
        for (size_t i = 0; i < arr->size(); ++i) {
            const Json& o = (*arr)[i];
            const std::string p = Idx("data.checks", i);
            if (!o.is_object()) {
                r.Fail(p, L"phải là object");
                continue;
            }
            r.CheckKeys(o, p, { "item", "date", "at" });
            auto uid = r.Str(o, "item", p, true);
            auto d = r.DateIso(o, "date", p, true);
            const std::wstring at = r.Str(o, "at", p).value_or(d ? d->ToIsoW() + L"T00:00:00" : L"");
            if (!uid || !d)
                continue;
            auto it = svc.FindByUid(*uid);
            if (!it) {
                r.Fail(p + ".item", L"không có việc \"" + *uid + L"\"");
                continue;
            }
            svc.Check(it->id, *d, at);
            ++rep.added;
        }
    }
    if (!r.Errors()) {
        svc.Core().History().Record(L"catalog", L"checklist", one::ChangeAction::Import, L"Checklist", L"",
                                    L"nhập từ JSON");
        svc.SyncReminders();
        svc.Core().Events().Publish({ "checklist.imported", L"", Json::object() });
    }
}

Json ExportChecklistJson(ChecklistService& svc, const one::ExportOptions&)
{
    Json data;
    Json items = Json::array();
    const auto all = svc.Items(true);
    for (const auto& it : all) {
        Json o{ { "id", ToUtf8(it.uid) }, { "title", ToUtf8(it.title) } };
        if (!it.note.empty())
            o["note"] = ToUtf8(it.note);
        o["repeat"] = RepeatCode(it.repeat);
        if (it.repeat == Repeat::Weekly) {
            Json days = Json::array();
            for (int w = 0; w < 7; ++w)
                if (it.weekdays & (1u << w))
                    days.push_back(kDayCodes[w]);
            o["days"] = std::move(days);
        }
        if (it.repeat == Repeat::Once)
            o["date"] = it.onceDate.ToIso();
        if (it.dueMinute)
            o["due"] = ToUtf8(FormatHm(*it.dueMinute));
        if (!it.active)
            o["active"] = false;
        if (it.startDate.IsValid())
            o["start"] = it.startDate.ToIso();
        items.push_back(std::move(o));
    }
    data["items"] = std::move(items);

    Json checks = Json::array();
    auto st = svc.Core().Db().Prepare(
        "SELECT i.uid, c.check_date, c.checked_at FROM checklist_checks c JOIN checklist_items i ON i.id = c.item_id "
        "ORDER BY c.check_date, i.sort_order");
    while (st->Step())
        checks.push_back({ { "item", st->GetUtf8(0) }, { "date", st->GetUtf8(1) }, { "at", st->GetUtf8(2) } });
    data["checks"] = std::move(checks);
    return data;
}

} // namespace checklist
