// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace nuzlocke {

namespace {

// Position der Blöcke A/B/C/D je nach Shuffle-Wert (PID >> 13) & 31 – wie BLOCK_POSITION in pt-save.js
constexpr uint8_t BLOCK_POSITION[32 * 4] = {
    0,1,2,3, 0,1,3,2, 0,2,1,3, 0,3,1,2, 0,2,3,1, 0,3,2,1, 1,0,2,3, 1,0,3,2,
    2,0,1,3, 3,0,1,2, 2,0,3,1, 3,0,2,1, 1,2,0,3, 1,3,0,2, 2,1,0,3, 3,1,0,2,
    2,3,0,1, 3,2,0,1, 1,2,3,0, 1,3,2,0, 2,1,3,0, 3,1,2,0, 2,3,1,0, 3,2,1,0,
    0,1,2,3, 0,1,3,2, 0,2,1,3, 0,3,1,2, 0,2,3,1, 0,3,2,1, 1,0,2,3, 1,0,3,2,
};

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

// LCG wie im Spiel: seed = seed * 0x41C64E6D + 0x6073 (32 Bit, Überlauf gewollt), XOR mit den oberen 16 Bit
void crypt(uint8_t* b, size_t start, size_t end, uint32_t seed)
{
    for (size_t i = start; i < end; i += 2)
    {
        seed = seed * 0x41C64E6Du + 0x6073u;
        const uint32_t x = seed >> 16;
        b[i] ^= uint8_t(x & 0xFF);
        b[i + 1] ^= uint8_t(x >> 8);
    }
}

// Werte in Spiel-Reihenfolge (KP, Ang, Vert, Init, SpAng, SpVert) aus BattleData (KP, Ang, Vert, SpAng, SpVert, Init)
std::array<int, 6> gameOrder(const std::array<int, 6>& s) { return {s[0], s[1], s[2], s[5], s[3], s[4]}; }

// Wie calcStats in pt-save.js
std::array<int, 6> calcStats(const std::array<int, 6>& base, const std::array<int, 6>& iv, const std::array<int, 6>& ev,
                             int level, int nature, int species)
{
    std::array<int, 6> out{};
    const int up = nature / 5, down = nature % 5;   // 0 Ang, 1 Vert, 2 Init, 3 SpAng, 4 SpVert
    for (int i = 0; i < 6; i++)
    {
        const int core = (2 * base[i] + iv[i] + ev[i] / 4) * level / 100;
        if (i == 0)
        {
            out[i] = species == 292 ? 1 : core + level + 10;   // Ninjatom hat immer 1 KP
            continue;
        }
        int v = core + 5;
        if (up != down)
        {
            if (up == i - 1) v = v * 110 / 100;
            else if (down == i - 1) v = v * 90 / 100;
        }
        out[i] = v;
    }
    return out;
}

const std::vector<int>& expTable(const GameData& data, int growth)
{
    static const std::vector<int> empty;
    if (growth >= 0 && growth < int(data.expTables.size()))
        return data.expTables[growth];
    return data.expTables.empty() ? empty : data.expTables[0];
}

// Gen-5-Ballnummer (PK5 0x83) → Item-Nummer des Balls. 1–16 sind dieselben Nummern (Meister- … Jubelball), 17–24 die
// Bälle aus HG/SS (Turbo-, Level-, Köder-, Schwer-, Sympa-, Freundes-, Mond-, Turnierball = Items 492–499),
// 25 Traumball (Item 576). Reihenfolge wie PKHeX Ball.cs. Unbekannt → 0.
int ballItemGen5(int ball)
{
    if (ball >= 1 && ball <= 16) return ball;
    if (ball >= 17 && ball <= 24) return 492 + (ball - 17);
    if (ball == 25) return 576;
    return 0;
}

void appendUtf8(std::string& out, uint32_t c)
{
    if (c < 0x80)
        out += char(c);
    else if (c < 0x800)
    {
        out += char(0xC0 | (c >> 6));
        out += char(0x80 | (c & 0x3F));
    }
    else if (c < 0x10000)
    {
        out += char(0xE0 | (c >> 12));
        out += char(0x80 | ((c >> 6) & 0x3F));
        out += char(0x80 | (c & 0x3F));
    }
    else
    {
        out += char(0xF0 | (c >> 18));
        out += char(0x80 | ((c >> 12) & 0x3F));
        out += char(0x80 | ((c >> 6) & 0x3F));
        out += char(0x80 | (c & 0x3F));
    }
}

constexpr size_t PK6_BLOCK = 56;

// PK6-Box-Teil (232 Byte) nach out: encrypted = so, wie das Spiel ihn ablegt; sonst offen (nur noch sortiert).
// Rückgabe: Prüfsumme stimmt.
bool pk6BoxPart(const uint8_t* src, uint8_t* out, bool encrypted)
{
    uint8_t b[PK6_BOX_SIZE];
    std::memcpy(b, src, PK6_BOX_SIZE);
    const uint32_t ec = u32(b, 0);
    if (encrypted)
        crypt(b, 8, PK6_BOX_SIZE, ec);
    std::memcpy(out, b, 8);
    const uint32_t sv = (ec >> 13) & 31;
    for (int k = 0; k < 4; k++)
        std::memcpy(out + 8 + k * PK6_BLOCK, b + 8 + BLOCK_POSITION[sv * 4 + k] * PK6_BLOCK, PK6_BLOCK);
    uint32_t sum = 0;
    for (size_t j = 8; j < PK6_BOX_SIZE; j += 2)
        sum = (sum + u16(out, j)) & 0xFFFF;
    return sum == u16(out, 6);
}

std::optional<Pokemon> readPokemon6(const GameData& data, const uint8_t* src, size_t size, Pk4Status* status,
                                    bool checkParty);

} // namespace

size_t partyMonSize(const GameData& data)
{
    return data.generation >= 6 ? PK6_PARTY_SIZE : data.generation >= 5 ? PK5_PARTY_SIZE : PK4_PARTY_SIZE;
}

size_t boxMonSize(const GameData& data)
{
    return data.generation >= 6 ? PK6_BOX_SIZE : PK4_BOX_SIZE;
}

bool decryptPk4(const uint8_t* src, size_t size, uint8_t* out, bool* checksumOk)
{
    bool empty = true;
    for (size_t i = 0; i < PK4_BOX_SIZE; i++)
        if (src[i]) { empty = false; break; }
    if (empty)
        return false;

    uint8_t b[PK4_PARTY_SIZE];
    std::memcpy(b, src, size);
    const uint32_t pid = u32(b, 0);
    const uint32_t chk = u16(b, 6);
    crypt(b, 8, PK4_BOX_SIZE, chk);
    if (size > PK4_BOX_SIZE)
        crypt(b, PK4_BOX_SIZE, size, pid);

    // Blöcke in die Reihenfolge A, B, C, D bringen
    std::memcpy(out, b, size);
    const uint32_t sv = (pid >> 13) & 31;
    for (int k = 0; k < 4; k++)
        std::memcpy(out + 8 + k * 32, b + 8 + BLOCK_POSITION[sv * 4 + k] * 32, 32);

    uint32_t sum = 0;
    for (size_t j = 8; j < PK4_BOX_SIZE; j += 2)
        sum = (sum + u16(out, j)) & 0xFFFF;
    if (checksumOk)
        *checksumOk = sum == chk;
    return true;
}

bool partyStatsPlausible(const uint8_t* d)
{
    if (d[0x8C] < 1 || d[0x8C] > 100)
        return false;
    for (int i = 0; i < 6; i++)
    {
        const uint32_t v = u16(d, 0x90 + i * 2);
        if (v < 1 || v > 999)
            return false;
    }
    return u16(d, 0x8E) <= u16(d, 0x90);
}

Pk4Status decodePk4(const uint8_t* src, size_t size, uint8_t* out)
{
    bool empty = true;
    for (size_t i = 0; i < PK4_BOX_SIZE; i++)
        if (src[i]) { empty = false; break; }
    if (empty)
        return Pk4Status::Empty;

    const uint32_t pid = u32(src, 0);
    const uint32_t chk = u16(src, 6);
    const uint32_t sv = (pid >> 13) & 31;
    auto boxPart = [&](bool encrypted) {
        uint8_t b[PK4_BOX_SIZE];
        std::memcpy(b, src, PK4_BOX_SIZE);
        if (encrypted)
            crypt(b, 8, PK4_BOX_SIZE, chk);
        std::memcpy(out, b, 8);
        for (int k = 0; k < 4; k++)
            std::memcpy(out + 8 + k * 32, b + 8 + BLOCK_POSITION[sv * 4 + k] * 32, 32);
        uint32_t sum = 0;
        for (size_t j = 8; j < PK4_BOX_SIZE; j += 2)
            sum = (sum + u16(out, j)) & 0xFFFF;
        return sum == chk;
    };
    // Prüfsumme ist eine Summe – falsch positiv nur mit 1 : 65 536
    const bool ok = boxPart(true) || boxPart(false);
    if (!ok)
        boxPart(true);   // für die Diagnose: Stand „verschlüsselt“ zurückgeben
    // Flags @0x04 zeigen nur, dass das Spiel gerade daran arbeitet – kein Inhalt (sonst „ändert“ sich ein Pokémon,
    // nur weil das Spiel es kurz anfasst; im Kampf bei jeder Aktion für alle Team-Pokémon gesehen)
    out[4] = out[5] = 0;

    if (size > PK4_BOX_SIZE)
    {
        // out: Kampfwerte offen gelesen; enc: verschlüsselt gelesen. Normalfall verschlüsselt (wie pt-save.js) –
        // offen nur, wenn das verschlüsselt unglaubhaft und offen glaubhaft ist
        std::memcpy(out + PK4_BOX_SIZE, src + PK4_BOX_SIZE, size - PK4_BOX_SIZE);
        uint8_t enc[PK4_PARTY_SIZE];
        std::memcpy(enc, out, size);
        crypt(enc, PK4_BOX_SIZE, size, pid);
        if (!(partyStatsPlausible(out) && !partyStatsPlausible(enc)))
            std::memcpy(out + PK4_BOX_SIZE, enc + PK4_BOX_SIZE, size - PK4_BOX_SIZE);
    }
    return ok ? Pk4Status::Ok : Pk4Status::BadChecksum;
}

void encryptPk4(const uint8_t* dec, size_t size, uint8_t* out)
{
    uint8_t d[PK4_PARTY_SIZE];
    std::memcpy(d, dec, size);
    d[4] = d[5] = 0;   // Flags: Ruhezustand
    uint32_t sum = 0;
    for (size_t j = 8; j < PK4_BOX_SIZE; j += 2)
        sum = (sum + u16(d, j)) & 0xFFFF;
    d[6] = uint8_t(sum & 0xFF);
    d[7] = uint8_t(sum >> 8);
    const uint32_t pid = u32(d, 0), sv = (pid >> 13) & 31;
    std::memcpy(out, d, size);
    for (int k = 0; k < 4; k++)
        std::memcpy(out + 8 + BLOCK_POSITION[sv * 4 + k] * 32, d + 8 + k * 32, 32);
    crypt(out, 8, PK4_BOX_SIZE, sum);
    if (size > PK4_BOX_SIZE)
        crypt(out, PK4_BOX_SIZE, size, pid);
}

bool partyStatsPlausible6(const uint8_t* d)
{
    if (d[0xEC] < 1 || d[0xEC] > 100)
        return false;
    for (int i = 0; i < 6; i++)
    {
        const uint32_t v = u16(d, 0xF2 + i * 2);
        if (v < 1 || v > 999)
            return false;
    }
    return u16(d, 0xF0) <= u16(d, 0xF2);
}

Pk4Status decodePk6(const uint8_t* src, size_t size, uint8_t* out)
{
    bool empty = true;
    for (size_t i = 0; i < PK6_BOX_SIZE; i++)
        if (src[i]) { empty = false; break; }
    if (empty)
        return Pk4Status::Empty;

    // Wie decodePk4: erst verschlüsselt, dann offen; Prüfsumme entscheidet (falsch positiv 1 : 65 536)
    const bool ok = pk6BoxPart(src, out, true) || pk6BoxPart(src, out, false);
    if (!ok)
        pk6BoxPart(src, out, true);   // für die Diagnose: Stand „verschlüsselt“
    out[4] = out[5] = 0;              // 0x04 („Sanity“) gehört nicht zum Inhalt

    if (size > PK6_BOX_SIZE)
    {
        // Kampfwerte: verschlüsselt (Startwert EC), außer das ist unglaubhaft und offen glaubhaft
        std::memcpy(out + PK6_BOX_SIZE, src + PK6_BOX_SIZE, size - PK6_BOX_SIZE);
        uint8_t enc[PK6_PARTY_SIZE];
        std::memcpy(enc, out, size);
        crypt(enc, PK6_BOX_SIZE, size, u32(src, 0));
        if (!(partyStatsPlausible6(out) && !partyStatsPlausible6(enc)))
            std::memcpy(out + PK6_BOX_SIZE, enc + PK6_BOX_SIZE, size - PK6_BOX_SIZE);
    }
    return ok ? Pk4Status::Ok : Pk4Status::BadChecksum;
}

void encryptPk6(const uint8_t* dec, size_t size, uint8_t* out)
{
    uint8_t d[PK6_PARTY_SIZE];
    std::memcpy(d, dec, size);
    d[4] = d[5] = 0;
    uint32_t sum = 0;
    for (size_t j = 8; j < PK6_BOX_SIZE; j += 2)
        sum = (sum + u16(d, j)) & 0xFFFF;
    d[6] = uint8_t(sum & 0xFF);
    d[7] = uint8_t(sum >> 8);
    const uint32_t ec = u32(d, 0), sv = (ec >> 13) & 31;
    std::memcpy(out, d, size);
    for (int k = 0; k < 4; k++)
        std::memcpy(out + 8 + BLOCK_POSITION[sv * 4 + k] * PK6_BLOCK, d + 8 + k * PK6_BLOCK, PK6_BLOCK);
    crypt(out, 8, PK6_BOX_SIZE, ec);
    if (size > PK6_BOX_SIZE)
        crypt(out, PK6_BOX_SIZE, size, ec);
}

std::string decodeGen4String(const GameData& data, const uint8_t* src, size_t maxBytes)
{
    std::string out;
    for (size_t i = 0; i + 2 <= maxBytes; i += 2)
    {
        const uint32_t v = u16(src, i);
        if (v == 0xFFFF || v == 0)
            break;
        if (v < data.chars.size())
            out += data.chars[v];
    }
    return out;
}

std::string decodeGen5String(const uint8_t* src, size_t maxBytes)
{
    std::string out;
    for (size_t i = 0; i + 2 <= maxBytes; i += 2)
    {
        uint32_t c = u16(src, i);
        if (c == 0xFFFF || c == 0)
            break;
        if (c == 0x246D) c = 0x2642;        // ♂ (Halbbreite im Spiel)
        else if (c == 0x246E) c = 0x2640;   // ♀
        if (c >= 0xD800 && c <= 0xDBFF && i + 4 <= maxBytes)
        {
            const uint32_t lo = u16(src, i + 2);
            if (lo >= 0xDC00 && lo <= 0xDFFF)
            {
                appendUtf8(out, 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00));
                i += 2;
                continue;
            }
        }
        // Einzelne Ersatzzeichen-Hälften sind kein Text – als Ersatzzeichen ausgeben (gültiges UTF-8 für JSON)
        appendUtf8(out, c >= 0xD800 && c <= 0xDFFF ? 0xFFFD : c);
    }
    return out;
}

std::string decodeGen6String(const uint8_t* src, size_t maxBytes)
{
    // Wie Gen 5, nur Ende 0 und ♂/♀ im privaten Bereich: ♂/♀ übersetzen, Rest wie decodeGen5String
    std::vector<uint8_t> b(src, src + maxBytes);
    for (size_t i = 0; i + 2 <= maxBytes; i += 2)
    {
        const uint32_t c = u16(src, i);
        if (c == 0)
            break;
        const uint32_t to = c == 0xE08E ? 0x2642u : c == 0xE08F ? 0x2640u : c == 0xFFFF ? 0xFFFDu : c;
        b[i] = uint8_t(to & 0xFF);
        b[i + 1] = uint8_t(to >> 8);
    }
    return decodeGen5String(b.data(), maxBytes);
}

std::string decodePkString(const GameData& data, const uint8_t* src, size_t maxBytes)
{
    return data.generation >= 6 ? decodeGen6String(src, maxBytes)
         : data.generation >= 5 ? decodeGen5String(src, maxBytes) : decodeGen4String(data, src, maxBytes);
}

int levelFromExp(const GameData& data, int growth, uint32_t exp)
{
    // t[L] = EP ab Level L (L = 0 … 100)
    const std::vector<int>& t = expTable(data, growth);
    if (t.size() < 101)
        return 1;
    if (exp >= uint32_t(t[100]))
        return 100;
    int lv = 1;
    while (lv < 100 && exp >= uint32_t(t[lv + 1]))
        lv++;
    return lv;
}

std::string Pokemon::key() const
{
    char buf[40];
    std::snprintf(buf, sizeof buf, "%x-%d-%d", unsigned(pid), tid, sid);
    return buf;
}

std::optional<Pokemon> readPokemon(const GameData& data, const uint8_t* src, size_t size, Pk4Status* status,
                                   bool checkParty)
{
    if (data.generation >= 6)
        return readPokemon6(data, src, size, status, checkParty);
    auto fail = [&](Pk4Status s) -> std::optional<Pokemon> {
        if (status) *status = s;
        return std::nullopt;
    };
    const bool gen5 = data.generation >= 5;
    const size_t partySize = partyMonSize(data);
    if (size != PK4_BOX_SIZE && size != partySize)
        return fail(Pk4Status::Empty);

    uint8_t d[PK4_PARTY_SIZE];
    const Pk4Status decoded = decodePk4(src, size, d);   // versteht auch Zwischenstände (Spiel arbeitet gerade daran)
    if (decoded != Pk4Status::Ok)
        return fail(decoded);
    const int species = int(u16(d, 0x08));
    if (species == 0 || species > (data.speciesCount() > 0 ? data.speciesCount() : 493))
        return fail(Pk4Status::NoSpecies);
    const bool party = size == partySize;
    if (party && checkParty && !partyStatsPlausible(d))
        return fail(Pk4Status::Implausible);

    Pokemon m;
    m.pid = u32(d, 0);
    m.species = species;
    const uint32_t iv32 = u32(d, 0x38);
    for (int i = 0; i < 6; i++)
    {
        m.iv[i] = int((iv32 >> (5 * i)) & 31);
        m.ev[i] = d[0x18 + i];
    }
    const uint8_t flags40 = d[0x40];
    m.form = flags40 >> 3;
    m.fateful = (flags40 & 1) != 0;
    m.gender = (flags40 >> 1) & 3;
    m.item = int(u16(d, 0x0A));
    m.tid = int(u16(d, 0x0C));
    m.sid = int(u16(d, 0x0E));
    m.exp = u32(d, 0x10);
    m.friendship = d[0x14];
    m.ability = d[0x15];
    m.language = d[0x17];
    m.nature = gen5 ? int(d[0x41]) : int(m.pid % 25);
    m.hiddenAbility = gen5 && (d[0x42] & 1) != 0;

    const BattleData* bd = data.battleData(species, data.formIndex(species, m.form));
    m.growth = bd ? bd->growth : 0;
    m.level = party && d[0x8C] >= 1 && d[0x8C] <= 100 ? d[0x8C] : levelFromExp(data, m.growth, m.exp);

    for (int k = 0; k < 4; k++)
    {
        const int mv = int(u16(d, 0x28 + k * 2));
        if (!mv)
            continue;
        m.moves.push_back(mv);
        m.pp.push_back(d[0x30 + k]);
        m.ppUps.push_back(d[0x34 + k]);
    }

    m.egg = ((iv32 >> 30) & 1) != 0;
    m.nicknamed = ((iv32 >> 31) & 1) != 0;
    m.nickname = decodePkString(data, d + 0x48, 22);
    m.version = d[0x5F];
    m.otName = decodePkString(data, d + 0x68, 16);
    m.otGender = d[0x84] >> 7;
    if (d[0x78]) m.eggDate = {2000 + d[0x78], d[0x79], d[0x7A]};
    if (d[0x7B]) m.metDate = {2000 + d[0x7B], d[0x7C], d[0x7D]};
    if (gen5)
    {
        // Gen 5: nur noch die alten Felder; 0x44–0x47 sind leer
        m.eggLocation = int(u16(d, 0x7E));
        m.metLocation = int(u16(d, 0x80));
    }
    else
    {
        // Platin hat eigene Felder für Orte (0x44/0x46); sind sie 0, gilt das alte Feld von Diamant/Perl (0x7E/0x80)
        const int eggPt = int(u16(d, 0x44)), metPt = int(u16(d, 0x46));
        m.eggLocation = eggPt ? eggPt : int(u16(d, 0x7E));
        m.metLocation = metPt ? metPt : int(u16(d, 0x80));
    }
    m.metLevel = d[0x84] & 0x7F;
    m.pokerus = d[0x82];
    if (gen5)
        m.ball = ballItemGen5(d[0x83]);
    else
    {
        m.ball = std::max(d[0x83], d[0x86]);   // 0x86 = Ball aus HG/SS
        m.encounterType = d[0x85];
    }
    m.shiny = ((uint32_t(m.tid) ^ uint32_t(m.sid) ^ (m.pid >> 16) ^ (m.pid & 0xFFFF))) < 8;

    const std::vector<int>& t = expTable(data, m.growth);
    if (t.size() >= 101)
    {
        m.expThis = t[m.level];
        m.expNext = m.level < 100 ? t[m.level + 1] : -1;
    }

    const std::array<int, 6> base = bd ? gameOrder(bd->stats) : std::array<int, 6>{};
    m.inParty = party;
    if (party)
    {
        m.status = u32(d, 0x88);
        m.hp = int(u16(d, 0x8E));
        for (int i = 0; i < 6; i++)
            m.stats[i] = int(u16(d, 0x90 + i * 2));
        if (!m.stats[0])   // ungültige Kampfwerte (sollte nicht vorkommen) → selbst berechnen
            m.stats = calcStats(base, m.iv, m.ev, m.level, m.nature, species);
    }
    else
    {
        m.stats = calcStats(base, m.iv, m.ev, m.level, m.nature, species);
        m.hp = m.stats[0];
    }

    // Kraftreserve: je ein Bit jedes DV (Reihenfolge KP, Ang, Vert, Init, SpAng, SpVert)
    int a = 0, pw = 0;
    for (int s = 0; s < 6; s++)
    {
        a += (m.iv[s] & 1) << s;
        pw += ((m.iv[s] >> 1) & 1) << s;
    }
    m.hiddenPowerType = 1 + a * 15 / 63;   // 1 Kampf … 16 Unlicht (Typ-Nummern wie GameData)
    m.hiddenPowerPower = pw * 40 / 63 + 30;

    if (status)
        *status = Pk4Status::Ok;
    return m;
}

namespace {

// Gen 6 (PK6): Felder nach PKHeX PK6.cs, wie readPK6 in Hub SaveViewer/oras-save.js
std::optional<Pokemon> readPokemon6(const GameData& data, const uint8_t* src, size_t size, Pk4Status* status,
                                    bool checkParty)
{
    auto fail = [&](Pk4Status s) -> std::optional<Pokemon> {
        if (status) *status = s;
        return std::nullopt;
    };
    if (size != PK6_BOX_SIZE && size != PK6_PARTY_SIZE)
        return fail(Pk4Status::Empty);

    uint8_t d[PK6_PARTY_SIZE];
    const Pk4Status decoded = decodePk6(src, size, d);
    if (decoded != Pk4Status::Ok)
        return fail(decoded);
    const int species = int(u16(d, 0x08));
    if (species == 0 || species > (data.speciesCount() > 0 ? data.speciesCount() : 721))
        return fail(Pk4Status::NoSpecies);
    const bool party = size == PK6_PARTY_SIZE;
    if (party && checkParty && !partyStatsPlausible6(d))
        return fail(Pk4Status::Implausible);

    Pokemon m;
    m.ec = u32(d, 0x00);
    m.pid = u32(d, 0x18);
    m.species = species;
    m.item = int(u16(d, 0x0A));
    m.tid = int(u16(d, 0x0C));
    m.sid = int(u16(d, 0x0E));
    m.exp = u32(d, 0x10);
    m.ability = d[0x14];
    m.hiddenAbility = d[0x15] == 4;   // Fähigkeits-Nummer 1, 2 oder 4 (= versteckte)
    m.nature = d[0x1C];
    const uint8_t flags1d = d[0x1D];
    m.fateful = (flags1d & 1) != 0;
    m.gender = (flags1d >> 1) & 3;
    m.form = flags1d >> 3;
    const uint32_t iv32 = u32(d, 0x74);
    for (int i = 0; i < 6; i++)
    {
        m.ev[i] = d[0x1E + i];
        m.iv[i] = int((iv32 >> (5 * i)) & 31);
    }
    m.pokerus = d[0x2B];
    // Freundschaft beim aktuellen Besitzer: 0x93 = 0 → Originaltrainer (0xCA), sonst Halter nach Tausch (0xA2);
    // wie PKHeX CurrentFriendship
    m.friendship = d[0x93] ? d[0xA2] : d[0xCA];
    m.language = d[0xE3];

    const BattleData* bd = data.battleData(species, data.formIndex(species, m.form));
    m.growth = bd ? bd->growth : 0;
    m.level = party && d[0xEC] >= 1 && d[0xEC] <= 100 ? d[0xEC] : levelFromExp(data, m.growth, m.exp);

    for (int k = 0; k < 4; k++)
    {
        const int mv = int(u16(d, 0x5A + k * 2));
        if (!mv)
            continue;
        m.moves.push_back(mv);
        m.pp.push_back(d[0x62 + k]);
        m.ppUps.push_back(d[0x66 + k]);
    }

    m.egg = ((iv32 >> 30) & 1) != 0;
    m.nicknamed = ((iv32 >> 31) & 1) != 0;
    m.nickname = decodeGen6String(d + 0x40, 0x1A);
    m.otName = decodeGen6String(d + 0xB0, 0x1A);
    if (d[0xD1]) m.eggDate = {2000 + d[0xD1], d[0xD2], d[0xD3]};
    if (d[0xD4]) m.metDate = {2000 + d[0xD4], d[0xD5], d[0xD6]};
    m.eggLocation = int(u16(d, 0xD8));
    m.metLocation = int(u16(d, 0xDA));
    m.ball = ballItemGen5(d[0xDC]);   // gleiche Nummern wie Gen 5 (bis 25 Traumball)
    m.metLevel = d[0xDD] & 0x7F;
    m.otGender = d[0xDD] >> 7;
    m.version = d[0xDF];
    m.shiny = ((uint32_t(m.tid) ^ uint32_t(m.sid) ^ (m.pid >> 16) ^ (m.pid & 0xFFFF))) < 16;

    const std::vector<int>& t = expTable(data, m.growth);
    if (t.size() >= 101)
    {
        m.expThis = t[m.level];
        m.expNext = m.level < 100 ? t[m.level + 1] : -1;
    }

    const std::array<int, 6> base = bd ? gameOrder(bd->stats) : std::array<int, 6>{};
    m.inParty = party;
    if (party)
    {
        m.status = u32(d, 0xE8);
        m.hp = int(u16(d, 0xF0));
        for (int i = 0; i < 6; i++)
            m.stats[i] = int(u16(d, 0xF2 + i * 2));
        if (!m.stats[0])
            m.stats = calcStats(base, m.iv, m.ev, m.level, m.nature, species);
    }
    else
    {
        m.stats = calcStats(base, m.iv, m.ev, m.level, m.nature, species);
        m.hp = m.stats[0];
    }

    int a = 0, pw = 0;
    for (int s = 0; s < 6; s++)
    {
        a += (m.iv[s] & 1) << s;
        pw += ((m.iv[s] >> 1) & 1) << s;
    }
    m.hiddenPowerType = 1 + a * 15 / 63;
    m.hiddenPowerPower = pw * 40 / 63 + 30;   // ab Gen 6 im Spiel immer 60 – Formel nur zur Anzeige wie bisher

    if (status)
        *status = Pk4Status::Ok;
    return m;
}

} // namespace

} // namespace nuzlocke
