#include "tools/world/ServerPubs.h"

#include "tools/world/Files.h"

#include <algorithm>
#include <initializer_list>

namespace verity::tools::world {

namespace {

struct Field {
    std::int64_t value;
    int width;
};

// Appends each field in order, left to right: the first that does not fit is the one std::out_of_range names.
void put(std::string& out, std::initializer_list<Field> fields)
{
    for (const Field& field : fields) {
        out += EncodeField(field.value, field.width);
    }
}

std::int64_t sizeOf(std::size_t size)
{
    return static_cast<std::int64_t>(size);
}

void putText(std::string& out, const std::string& value)
{
    put(out, {{sizeOf(value.size()), 1}});
    out += value;
}

void putPlace(std::string& out, const Place& at)
{
    put(out, {{at.map, 2}, {at.x, 1}, {at.y, 1}});
}

// AnsiString's SubString and Delete over the file's bytes after the magic, 1-based as the loaders use them. A
// SubString past the end gives what is there (maybe nothing), as AnsiString does.
class Reader {
public:
    Reader(std::string_view data, bool eolib) : data_(data), eolib_(eolib) {}

    std::string_view Sub(std::int64_t start, std::int64_t length) const
    {
        const auto from = static_cast<std::size_t>(start - 1);
        if (from >= data_.size() || length <= 0) {
            return {};
        }
        return data_.substr(from, static_cast<std::size_t>(length));
    }
    std::int64_t Num(std::int64_t start, std::int64_t length) const
    {
        return eolib_ ? DecodeEolibNumber(Sub(start, length)) : DecodeField(Sub(start, length));
    }
    void Delete(std::int64_t length) { data_.remove_prefix(std::min(data_.size(), static_cast<std::size_t>(length))); }
    std::size_t Left() const { return data_.size(); }

private:
    std::string_view data_;
    bool eolib_;
};

std::optional<Reader> body(std::string_view data, std::string_view magic, bool eolib)
{
    if (data.substr(0, 3) != magic) {
        return std::nullopt;
    }
    return Reader(data.substr(3), eolib);
}

} // namespace

std::int64_t DecodeEolibNumber(std::string_view bytes)
{
    constexpr std::int64_t kScale[4] = {1, 253, std::int64_t{253} * 253, std::int64_t{253} * 253 * 253};
    std::int64_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        int digit = i < bytes.size() ? static_cast<unsigned char>(bytes[i]) : 254;
        if (digit == 0 || digit == 254) {
            digit = 1;
        }
        value += (digit - 1) * kScale[i];
    }
    // i32's wrapping arithmetic: 254 * 253^3 and more turn negative.
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(value));
}

std::vector<Drop>& DropsOf(DropTable& table, std::int64_t npc)
{
    for (NpcDrops& entry : table) {
        if (entry.npc == npc) {
            return entry.drops;
        }
    }
    table.push_back(NpcDrops{npc, {}});
    return table.back().drops;
}

std::string WriteShops(const std::vector<Shop>& shops)
{
    std::string out = "ESF";
    for (const Shop& s : shops) {
        put(out, {{s.vendor, 2}});
        putText(out, s.name);
        put(out, {{s.minLevel, 1},
                  {s.maxLevel, 1},
                  {s.classReq, 1},
                  {sizeOf(s.trades.size()), 2},
                  {sizeOf(s.crafts.size()), 1}});
        for (const Trade& t : s.trades) {
            put(out, {{t.item, 2}, {t.buy, 3}, {t.sell, 3}, {t.maxAmount, 1}});
        }
        for (const Craft& c : s.crafts) {
            put(out, {{c.item, 2}});
            for (const auto& [item, amount] : c.ingredients) {
                put(out, {{item, 2}, {amount, 1}});
            }
        }
    }
    return out;
}

std::string WriteMasters(const std::vector<Master>& masters)
{
    std::string out = "EMF";
    for (const Master& m : masters) {
        put(out, {{m.vendor, 2}});
        putText(out, m.name);
        put(out, {{m.minLevel, 1}, {m.maxLevel, 1}, {m.classReq, 1}, {sizeOf(m.skills.size()), 2}});
        for (const Skill& s : m.skills) {
            put(out, {{s.spell, 2}, {s.levelReq, 1}, {s.classReq, 1}, {s.price, 4}});
            for (const std::int64_t spell : s.spellReqs) {
                put(out, {{spell, 2}});
            }
            for (const std::int64_t stat : s.statReqs) {
                put(out, {{stat, 2}});
            }
        }
    }
    return out;
}

std::string WriteInns(const std::vector<Inn>& inns)
{
    std::string out = "EID";
    for (const Inn& i : inns) {
        put(out, {{i.vendor, 2}});
        putText(out, i.name);
        putPlace(out, i.spawn);
        putPlace(out, i.sleep);
        put(out, {{i.alternateLevel, 1}});
        putPlace(out, i.alternate);
        for (std::size_t k = 0; k < 3; ++k) {
            putText(out, i.questions[k]);
            putText(out, i.answers[k]);
        }
    }
    return out;
}

std::string WriteDrops(const DropTable& drops)
{
    std::vector<const NpcDrops*> order;
    for (const NpcDrops& entry : drops) {
        order.push_back(&entry);
    }
    std::stable_sort(order.begin(), order.end(), [](const NpcDrops* a, const NpcDrops* b) { return a->npc < b->npc; });
    std::string out = "EDF";
    for (const NpcDrops* entry : order) {
        put(out, {{entry->npc, 2}, {sizeOf(entry->drops.size()), 2}});
        for (const Drop& d : entry->drops) {
            put(out, {{d.item, 2}, {d.minAmount, 3}, {d.maxAmount, 3}, {d.rate, 2}});
        }
    }
    return out;
}

std::string WriteTalk(const std::vector<Talk>& talk)
{
    std::string out = "ETF";
    for (const Talk& t : talk) {
        put(out, {{t.npc, 2}, {t.rate, 1}, {sizeOf(t.messages.size()), 1}});
        for (const std::string& message : t.messages) {
            putText(out, message);
        }
    }
    return out;
}

std::optional<std::vector<Shop>> ReadShops(std::string_view data, bool eolib)
{
    std::optional<Reader> reader = body(data, "ESF", eolib);
    if (!reader) {
        return std::nullopt;
    }
    Reader& r = *reader;
    std::vector<Shop> shops;
    while (r.Left() > 0 || !eolib) {
        Shop shop;
        shop.vendor = r.Num(1, 2);
        const std::int64_t n = r.Num(3, 1);
        shop.name = std::string(r.Sub(4, n));
        shop.minLevel = r.Num(n + 4, 1);
        shop.maxLevel = r.Num(n + 5, 1);
        shop.classReq = r.Num(n + 6, 1);
        const std::int64_t trades = r.Num(n + 7, 2);
        const std::int64_t crafts = r.Num(n + 9, 1);
        r.Delete(n + 9);
        for (std::int64_t k = 0; k < trades; ++k) {
            shop.trades.push_back(Trade{r.Num(1, 2), r.Num(3, 3), r.Num(6, 3), r.Num(9, 1)});
            r.Delete(9);
        }
        for (std::int64_t k = 0; k < crafts; ++k) {
            Craft craft;
            craft.item = r.Num(1, 2);
            for (std::int64_t i = 0; i < 4; ++i) {
                craft.ingredients[static_cast<std::size_t>(i)] = {r.Num(3 + 3 * i, 2), r.Num(5 + 3 * i, 1)};
            }
            shop.crafts.push_back(craft);
            r.Delete(14);
        }
        shops.push_back(std::move(shop));
        if (r.Left() <= 9 && !eolib) {
            break;
        }
    }
    return shops;
}

std::optional<std::vector<Master>> ReadMasters(std::string_view data, bool eolib)
{
    std::optional<Reader> reader = body(data, "EMF", eolib);
    if (!reader) {
        return std::nullopt;
    }
    Reader& r = *reader;
    std::vector<Master> masters;
    while (r.Left() > 0 || !eolib) {
        Master master;
        master.vendor = r.Num(1, 2);
        const std::int64_t n = r.Num(3, 1);
        master.name = std::string(r.Sub(4, n));
        master.minLevel = r.Num(n + 4, 1);
        master.maxLevel = r.Num(n + 5, 1);
        master.classReq = r.Num(n + 6, 1);
        const std::int64_t count = r.Num(n + 7, 2);
        r.Delete(n + 8);
        for (std::int64_t k = 0; k < count; ++k) {
            Skill skill{r.Num(1, 2), r.Num(3, 1), r.Num(4, 1), r.Num(5, 4), {}, {}};
            for (std::int64_t i = 0; i < 4; ++i) {
                skill.spellReqs[static_cast<std::size_t>(i)] = r.Num(9 + 2 * i, 2);
            }
            for (std::int64_t i = 0; i < 6; ++i) {
                skill.statReqs[static_cast<std::size_t>(i)] = r.Num(17 + 2 * i, 2);
            }
            master.skills.push_back(skill);
            r.Delete(28);
        }
        masters.push_back(std::move(master));
        if (r.Left() <= 9 && !eolib) {
            break;
        }
    }
    return masters;
}

std::optional<std::vector<Inn>> ReadInns(std::string_view data, bool eolib)
{
    std::optional<Reader> reader = body(data, "EID", eolib);
    if (!reader) {
        return std::nullopt;
    }
    Reader& r = *reader;
    std::vector<Inn> inns;
    while (r.Left() > 0 || !eolib) {
        Inn inn;
        inn.vendor = r.Num(1, 2);
        std::int64_t n = r.Num(3, 1);
        inn.name = std::string(r.Sub(4, n));
        inn.spawn = Place{r.Num(n + 4, 2), r.Num(n + 6, 1), r.Num(n + 7, 1)};
        inn.sleep = Place{r.Num(n + 8, 2), r.Num(n + 10, 1), r.Num(n + 11, 1)};
        inn.alternateLevel = r.Num(n + 12, 1);
        inn.alternate = Place{r.Num(n + 13, 2), r.Num(n + 15, 1), r.Num(n + 16, 1)};
        for (std::size_t i = 0; i < 3; ++i) {
            const std::int64_t q = r.Num(n + 17, 1);
            inn.questions[i] = q > 0 ? std::string(r.Sub(n + 18, q)) : std::string();
            n += q + 1;
            const std::int64_t a = r.Num(n + 17, 1);
            inn.answers[i] = a > 0 ? std::string(r.Sub(n + 18, a)) : std::string();
            n += a + 1;
        }
        r.Delete(n + 16);
        inns.push_back(std::move(inn));
        if (r.Left() <= 15 && !eolib) {
            break;
        }
    }
    return inns;
}

std::optional<DropTable> ReadDrops(std::string_view data, bool eolib)
{
    std::optional<Reader> reader = body(data, "EDF", eolib);
    if (!reader) {
        return std::nullopt;
    }
    Reader& r = *reader;
    DropTable drops;
    while (r.Left() > 0 || !eolib) {
        const std::int64_t npc = r.Num(1, 2);
        const std::int64_t count = r.Num(3, 2);
        r.Delete(4);
        for (std::int64_t k = 0; k < count; ++k) {
            DropsOf(drops, npc).push_back(Drop{r.Num(1, 2), r.Num(3, 3), r.Num(6, 3), r.Num(9, 2)});
            r.Delete(10);
        }
        if (r.Left() <= 3 && !eolib) {
            break;
        }
    }
    return drops;
}

std::optional<std::vector<Talk>> ReadTalk(std::string_view data, bool eolib)
{
    std::optional<Reader> reader = body(data, "ETF", eolib);
    if (!reader) {
        return std::nullopt;
    }
    Reader& r = *reader;
    std::vector<Talk> talk;
    while (r.Left() > 0 || !eolib) {
        Talk entry;
        entry.npc = r.Num(1, 2);
        entry.rate = r.Num(3, 1);
        const std::int64_t count = r.Num(4, 1);
        r.Delete(4);
        for (std::int64_t k = 0; k < count; ++k) {
            const std::int64_t length = r.Num(1, 1);
            entry.messages.emplace_back(r.Sub(2, length));
            r.Delete(length + 1);
        }
        talk.push_back(std::move(entry));
        if (r.Left() <= 3 && !eolib) {
            break;
        }
    }
    return talk;
}

} // namespace verity::tools::world
