/*
 *    card.cpp: card.hh
 *
 *    license:BSD-3-Clause
 *    The transfer of a sector is psyqo::MemoryCard's polled one (MIT, the PCSX-Redux authors), with an end to every wait; it and the way
 *    of saving are the Sonic Rush port's.
 *    The block, by its sectors of 128 bytes: 0 the title, 1 the icon, 4 and on one copy, 36 and on the other.
 */
#include "card.hh"

#include <common/hardware/counters.h>
#include <psyqo/hardware/cpu.hh>
#include <psyqo/hardware/sio.hh>
#include <psyqo/sio0-bus.hh>

#include "art.hh"
#include "buttons.h"
#include "pause.hh"
#include "platform.hh"
#include "test_run.hh"

extern "C" {
#include "console.h"
#include "game/port.h"
}

namespace {

using namespace psyqo::Hardware;

/* ---- a sector ---- */

enum class Told : uint8_t { OK, NO_CARD, WRONG };

constexpr uint32_t kShort = 0x4000, kLong = 0x40000;

uint16_t s_rested;    /* the line (root counter 1's) the last transfer ended at */
uint16_t line() { return COUNTERS[1].value; }

bool exchange(uint8_t out, uint8_t *in, uint32_t patience) {
    SIO::Ctrl |= SIO::Control::CTRL_ERRRES;
    CPU::IReg.clear(CPU::IRQ::Controller);
    SIO::Data = out;
    for (uint32_t n = 0; !(SIO::Stat & SIO::Status::STAT_RXRDY);)
        if (++n > kShort) return false;
    *in = SIO::Data;
    if (!patience) return true;    /* (the last byte is not acknowledged) */
    for (uint32_t n = 0; !CPU::IReg.isSet(CPU::IRQ::Controller);)
        if (++n > patience) return false;
    for (uint32_t n = 0; (SIO::Stat & SIO::Status::STAT_ACK) && n < kShort; n++) {
    }
    return true;
}

Told once(uint32_t port, uint32_t sector, uint8_t *data, bool write) {
    psyqo::SIO0Bus::Lock bus;    /* (the pads wait) */
    const uint8_t high = static_cast<uint8_t>(sector >> 8), low = static_cast<uint8_t>(sector);
    uint8_t got = 0, sum = high ^ low;
    const auto says = [&got](uint8_t out, uint8_t wanted) { return exchange(out, &got, kLong) && got == wanted; };
    const auto talk = [&]() -> Told {
        if (!exchange(0x81, &got, kShort)) return Told::NO_CARD;
        if (!exchange(write ? 0x57 : 0x52, &got, kLong) || !says(0, 0x5A) || !says(0, 0x5D)) return Told::WRONG;
        if (!exchange(high, &got, kLong) || !exchange(low, &got, kLong)) return Told::WRONG;
        if (!write && (!says(0, 0x5C) || !says(0, 0x5D) || !says(0, high) || !says(0, low))) return Told::WRONG;
        for (uint32_t i = 0; i < 128; i++) {
            if (write ? !exchange(data[i], &got, kLong) : !exchange(0, &data[i], kLong)) return Told::WRONG;
            sum ^= data[i];
        }
        if (write ? !exchange(sum, &got, kLong) || !says(0, 0x5C) || !says(0, 0x5D) : !says(0, sum)) return Told::WRONG;
        return exchange(0, &got, 0) && got == 0x47 ? Told::OK : Told::WRONG;
    };
    SIO::Ctrl = port * SIO::Control::CTRL_PORTSEL | SIO::Control::CTRL_DTR;
    SIO::Baud = 0x88;
    while (SIO::Stat & SIO::Status::STAT_RXRDY) SIO::Data.throwAway();
    SIO::Ctrl |= SIO::Control::CTRL_TXEN | SIO::Control::CTRL_ACKIRQEN;
    for (uint32_t i = 0; i < 100; i++) asm("");
    const Told told = talk();
    SIO::Ctrl = 0;
    s_rested = line();
    return told;
}

/* (a slow card is left alone for a field after each) */
bool rested() { return static_cast<uint16_t>(line() - s_rested) >= 263; }

Told now(uint32_t port, uint32_t sector, uint8_t *data, bool write) {
    Told told = Told::WRONG;
    for (int tries = 0; tries < 3; tries++) {
        while (!rested()) {
        }
        told = once(port, sector, data, write);
        if (told == Told::OK || (told == Told::NO_CARD && tries == 1)) break;
    }
    return told;
}

/* ---- what is kept ---- */

constexpr uint16_t kVersion = 2;
constexpr uint32_t kFeel = 1;

struct Kept {
    uint8_t game[GAME_SAVED_BYTES];
    uint32_t levels[CONSOLE_LEVELS], run[CONSOLE_LEVELS];
    int16_t volume, title_music, continues, stick_roll, stick_dead_zone, key_roll, mouse_speed, ball_drag, ball_friction, ball_rolls_on, vibration;    /* the ball's in 1/1000 */
    uint8_t buttons[BUTTONS_PLAYERS][ACTIONS][BUTTONS_EACH];
};

struct Copy {
    char magic[4];
    uint16_t version, bytes;
    uint32_t count;     /* one more each time it is written */
    uint32_t feel;      /* kFeel, or 0 from before: its stick's dead zone may be the PC's 15 % */
    uint32_t spare[3];
    uint32_t crc;       /* of all before it and the rest */
    Kept kept;
};
constexpr uint32_t kSectors = (sizeof(Copy) + 127) / 128;
constexpr uint32_t kCopy[2] = {4, 36};
static_assert(kSectors <= 28);

union Buffer {
    Copy copy;
    uint8_t raw[kSectors * 128];
};
alignas(4) Buffer s_out;
alignas(4) uint8_t s_sector[128];

constexpr char kFile[] = "BASLUS-00000SEGASONIC";    /* (20 letters are the most) */
constexpr uint32_t kFileLetters = 20;

uint32_t crc(uint32_t so_far, const void *data, uint32_t bytes) {
    const uint8_t *at = static_cast<const uint8_t *>(data);
    so_far = ~so_far;
    while (bytes--) {
        so_far ^= *at++;
        for (int bit = 0; bit < 8; bit++) so_far = so_far >> 1 ^ (0xEDB88320u & (0u - (so_far & 1u)));
    }
    return ~so_far;
}

uint32_t crcOf(const Copy &copy) { return crc(crc(0, &copy, 28), &copy.kept, sizeof copy.kept); }

int16_t thousandths(double value) { return static_cast<int16_t>(value * 1000 + 0.5); }

void gather(Kept &to) {
    const console_window &of = console_window_settings;
    __builtin_memset(&to, 0, sizeof to);
    game_saved_get(to.game);
    __builtin_memcpy(to.levels, console_best_times.levels, sizeof to.levels);
    __builtin_memcpy(to.run, console_best_times.run, sizeof to.run);
    to.volume = static_cast<int16_t>(of.volume);
    to.title_music = static_cast<int16_t>(of.title_music);
    to.continues = static_cast<int16_t>(of.continues);
    to.stick_roll = static_cast<int16_t>(of.stick_roll);
    to.stick_dead_zone = static_cast<int16_t>(of.stick_dead_zone);
    to.key_roll = static_cast<int16_t>(of.key_roll);
    to.mouse_speed = thousandths(of.mouse_speed);
    to.ball_drag = thousandths(of.ball_drag);
    to.ball_friction = thousandths(of.ball_friction);
    to.ball_rolls_on = of.ball_rolls_on;
    to.vibration = of.vibration;
    __builtin_memcpy(to.buttons, buttons_of, sizeof to.buttons);
}

int within(int value, int least, int most) { return value < least ? least : value > most ? most : value; }

void giveBack(const Kept &from) {
    console_window &to = console_window_settings;
    game_saved_put(from.game, sizeof from.game);
    __builtin_memcpy(console_best_times.levels, from.levels, sizeof from.levels);
    __builtin_memcpy(console_best_times.run, from.run, sizeof from.run);
    to.volume = within(from.volume, 0, 10);
    to.title_music = from.title_music & 0xFF;
    to.continues = within(from.continues, -1, 9);
    to.stick_roll = within(from.stick_roll, 1, 100);
    to.stick_dead_zone = within(from.stick_dead_zone, 0, 90);
    to.key_roll = within(from.key_roll, 1, 100);
    to.mouse_speed = from.mouse_speed / 1000.0;
    to.ball_drag = from.ball_drag / 1000.0;
    to.ball_friction = from.ball_friction / 1000.0;
    to.ball_rolls_on = from.ball_rolls_on != 0;
    to.vibration = from.vibration != 0;
    __builtin_memcpy(buttons_of, from.buttons, sizeof from.buttons);
}

/* what is worth writing for: all but the cabinet's bookkeeping, which every game changes. It is saved with the rest */
uint32_t worth(const Kept &kept) {
    constexpr uint32_t rankings = GAME_SAVED_SETTINGS + 0x82;    /* (runtime/src/saved.c's RANKING_AT) */
    const uint32_t settings = crc(0, kept.game, GAME_SAVED_SETTINGS);
    const uint8_t *const from = kept.game + rankings;
    return crc(settings, from, static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(&kept + 1) - from));
}

/* ---- the card ---- */

uint8_t sumOf(const uint8_t *sector) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < 127; i++) sum ^= sector[i];
    return sum;
}
bool ours(const uint8_t *entry) { return entry[0] == 0x51 && !__builtin_memcmp(entry + 10, kFile, kFileLetters) && sumOf(entry) == entry[127]; }
bool unused(const uint8_t *entry) { return (entry[0] & 0xF0) == 0xA0 && sumOf(entry) == entry[127]; }

enum class Card : uint8_t { NONE, UNFORMATTED, FULL, ROOM, OURS };

struct {
    Card card;
    uint8_t port, block, copy;    /* copy: the newest of the two */
    bool known, damaged;          /* a good copy is known; one or both are not good */
    uint32_t count, crc;
} s_is;

Card look(uint32_t port, uint8_t *block) {
    Told told = now(port, 0, s_sector, false);
    if (told == Told::NO_CARD) return Card::NONE;
    if (told != Told::OK || s_sector[0] != 'M' || s_sector[1] != 'C' || sumOf(s_sector) != s_sector[127]) return Card::UNFORMATTED;
    Card found = Card::FULL;
    for (uint32_t at = 1; at < 16; at++) {
        told = now(port, at, s_sector, false);
        if (told == Told::NO_CARD) return Card::NONE;
        if (told != Told::OK) continue;
        if (ours(s_sector)) {
            *block = static_cast<uint8_t>(at);
            return Card::OURS;
        }
        if (found != Card::ROOM && unused(s_sector)) {
            found = Card::ROOM;
            *block = static_cast<uint8_t>(at);
        }
    }
    return found;
}

/* a file of ours on either card, or else the one that is best to have one */
void find() {
    uint8_t blocks[2] = {0, 0};
    Card found[2] = {look(0, &blocks[0]), Card::NONE};
    if (found[0] != Card::OURS) found[1] = look(1, &blocks[1]);
    const uint32_t port = found[1] > found[0];
    s_is = {};
    s_is.card = found[port];
    s_is.port = static_cast<uint8_t>(port);
    s_is.block = blocks[port];
}

/* the newest good copy, in 'to' */
void read(Buffer &to) {
    static Buffer one;
    for (uint32_t copy = 0; copy < 2; copy++) {
        bool good = true;
        for (uint32_t i = 0; good && i < kSectors; i++) good = now(s_is.port, s_is.block * 64u + kCopy[copy] + i, one.raw + i * 128, false) == Told::OK;
        if (good && !one.copy.magic[0]) continue;    /* (never written) */
        if (!good || __builtin_memcmp(one.copy.magic, "SSON", 4) || one.copy.version != kVersion || one.copy.bytes != sizeof(Kept) || one.copy.crc != crcOf(one.copy)) {
            s_is.damaged = true;
            continue;
        }
        if (s_is.known && static_cast<int32_t>(one.copy.count - s_is.count) < 0) continue;
        s_is.known = true;
        s_is.copy = static_cast<uint8_t>(copy);
        s_is.count = one.copy.count;
        s_is.crc = one.copy.crc;
        to = one;
    }
}

/* ---- writing, a sector at a time ---- */

/* SAVE: the card is still the one that is known, the older copy, and it is read again. CREATE: the block is still free, title, icon, both
   copies' starts blank, the first one, and last the directory. RENEW, when no copy is good: as SAVE, after the second one's start */
enum class Job : uint8_t { NONE, SAVE, CREATE, RENEW };
Job s_job;
uint8_t s_step, s_tries, s_copy;
uint32_t s_saved, s_writes;    /* worth() of what the card has, and of what is being written */

void begin(Job job) {
    Copy &copy = s_out.copy;
    s_job = job;
    s_step = s_tries = 0;
    s_copy = job == Job::SAVE ? s_is.copy ^ 1 : 0;
    __builtin_memset(&s_out, 0, sizeof s_out);
    __builtin_memcpy(copy.magic, "SSON", 4);
    copy.version = kVersion;
    copy.bytes = sizeof(Kept);
    copy.feel = kFeel;
    copy.count = job == Job::SAVE ? s_is.count + 1 : 1;
    gather(copy.kept);
    copy.crc = crcOf(copy);
    s_writes = worth(copy.kept);
}

/* "SEGASONIC THE HEDGEHOG" as the BIOS's letters, and the icon: art/'s, or a ring drawn here */
void titleSector(uint8_t *to) {
    static const char title[] = "SEGASONIC THE HEDGEHOG";
    static const uint16_t colours[4] = {0, 0x0000 | 0x8000, 0x02DF, 0x5BFF};
    to[0] = 'S';
    to[1] = 'C';
    to[2] = 0x11;
    to[3] = 1;
    for (uint32_t i = 0; title[i]; i++) {
        const uint32_t letter = title[i] == ' ' ? 0x8140 : 0x8260 + static_cast<uint32_t>(title[i] - 'A');
        to[4 + 2 * i] = static_cast<uint8_t>(letter >> 8);
        to[5 + 2 * i] = static_cast<uint8_t>(letter);
    }
    if (!ps1::iconColours(to + 0x60)) __builtin_memcpy(to + 0x60, colours, sizeof colours);
}
void iconSector(uint8_t *to) {
    if (ps1::iconPixels(to)) return;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            const int across = 2 * x - 15, along = 2 * y - 15, far = across * across + along * along;
            const int pen = far > 225 || far < 36 ? 0 : far > 180 || far < 64 ? 1 : across + along < -8 ? 3 : 2;
            to[y * 8 + x / 2] |= static_cast<uint8_t>(pen << 4 * (x & 1));
        }
}
void entrySector(uint8_t *to) {
    to[0] = 0x51;
    to[5] = 0x20;    /* 8,192 bytes */
    to[8] = to[9] = 0xFF;
    __builtin_memcpy(to + 10, kFile, kFileLetters);
    to[127] = sumOf(to);
}

enum class Went : uint8_t { ON, DONE, FAILED };

Went step() {
    const uint32_t base = s_is.block * 64u, before = s_job == Job::CREATE ? 4 : 1;
    uint32_t at = s_step;
    Told told;
    bool right = true, last = false, other = false;    /* other: another card's */
    const auto put = [&](uint32_t sector) { told = once(s_is.port, sector, s_sector, true); };
    const auto get = [&](uint32_t sector) { told = once(s_is.port, sector, s_sector, false); };

    if (at == 0) {
        get(s_is.block);
        right = s_job == Job::CREATE ? unused(s_sector) : ours(s_sector);
        other = told == Told::OK && !right;
    } else if (--at < before && s_job == Job::SAVE) {
        const Copy *const has = reinterpret_cast<const Copy *>(s_sector);
        get(base + kCopy[s_is.copy]);
        right = !__builtin_memcmp(has->magic, "SSON", 4) && has->count == s_is.count && has->crc == s_is.crc;
        other = told == Told::OK && !right;
    } else if (at < before) {
        static const uint8_t sectors[4] = {0, 1, kCopy[0], kCopy[1]};
        const uint32_t sector = s_job == Job::CREATE ? sectors[at] : kCopy[1];
        __builtin_memset(s_sector, 0, sizeof s_sector);
        if (sector == 0) titleSector(s_sector);
        if (sector == 1) iconSector(s_sector);
        put(base + sector);
    } else if ((at -= before) < kSectors) {
        told = once(s_is.port, base + kCopy[s_copy] + at, s_out.raw + at * 128, true);
    } else if ((at -= kSectors) < kSectors) {
        get(base + kCopy[s_copy] + at);
        right = !__builtin_memcmp(s_sector, s_out.raw + at * 128, 128);
        last = at == kSectors - 1 && s_job != Job::CREATE;
    } else if (at == kSectors) {
        __builtin_memset(s_sector, 0, sizeof s_sector);
        entrySector(s_sector);
        put(s_is.block);
    } else {
        get(s_is.block);
        right = ours(s_sector);
        last = true;
    }
    if (told != Told::OK || !right) {
        if (!other && ++s_tries < 3) return Went::ON;
        s_job = Job::NONE;
        return Went::FAILED;
    }
    s_tries = 0;
    s_step++;
    if (!last) return Went::ON;
    s_job = Job::NONE;
    s_is.card = Card::OURS;
    s_is.known = true;
    s_is.copy = s_copy;
    s_is.count = s_out.copy.count;
    s_is.crc = s_out.copy.crc;
    s_saved = s_writes;
    ps1::g_cardSaves = ps1::g_cardSaves + 1;
    return Went::DONE;
}

/* ---- when, and what the player is asked ---- */

bool s_open;            /* the program keeps things at all: not in a test of the scripts */
bool s_leftAlone;       /* the player went on without saving: no more questions */
struct {
    bool known;
    uint32_t count, crc;
} s_mine;               /* the copy the program last read or wrote: only a card with that one is written over without asking */

bool mine() { return s_is.card == Card::OURS && s_is.known && s_mine.known && s_is.count == s_mine.count && s_is.crc == s_mine.crc; }
void makeMine() { s_mine = {s_is.known, s_is.count, s_is.crc}; }
void lookAgain() {
    find();
    if (s_is.card == Card::OURS) read(s_out);
}

const char *const kKept[2] = {"CONTINUE", "RETRY"}, *const kYes[2] = {"YES", "NO"};

/* asks until a job is on its way or the player goes on without */
void ask(bool failed) {
    for (;;) {
        int choice;
        if (failed) {
            static const char *const lines[] = {"THE GAME COULD NOT BE SAVED.", "CHECK THE MEMORY CARD."};
            choice = ps1::pauseAsk(lines, 2, kKept);
        } else if (s_is.card == Card::OURS && s_is.known) {
            static const char *const lines[] = {"THIS CARD HAS OTHER DATA", "OF THIS GAME.", "WRITE OVER THEM?"};
            choice = ps1::pauseAsk(lines, 3, kYes);
            if (choice == 0) return begin(Job::SAVE);
            s_leftAlone = true;
            return;
        } else if (s_is.card == Card::OURS) {
            static const char *const lines[] = {"THE SAVED DATA IS DAMAGED.", "MAKE IT AGAIN?"};
            choice = ps1::pauseAsk(lines, 2, kYes);
            if (choice == 0) return begin(Job::RENEW);
            s_leftAlone = true;
            return;
        } else if (s_is.card == Card::ROOM) {
            static const char *const lines[] = {"SAVE THE SETTINGS AND RECORDS", "ON THE MEMORY CARD?", "(1 BLOCK)"};
            choice = ps1::pauseAsk(lines, 3, kYes);
            if (choice == 0) return begin(Job::CREATE);
            s_leftAlone = true;
            return;
        } else {
            static const char *const none[] = {"NO MEMORY CARD.", "SETTINGS AND RECORDS", "WILL NOT BE KEPT."};
            static const char *const full[] = {"THE MEMORY CARD IS FULL.", "1 FREE BLOCK IS NEEDED", "TO KEEP SETTINGS AND RECORDS."};
            static const char *const bare[] = {"THE MEMORY CARD IS NOT", "FORMATTED. SETTINGS AND", "RECORDS WILL NOT BE KEPT."};
            choice = ps1::pauseAsk(s_is.card == Card::NONE ? none : s_is.card == Card::FULL ? full : bare, 3, kKept);
        }
        if (choice == 0) {
            s_leftAlone = true;
            return;
        }
        lookAgain();
        failed = false;
        if (mine()) return begin(Job::SAVE);
    }
}

}  // namespace

namespace ps1 {
volatile uint32_t g_cardSaves;    /* how many times it was written: for the tests */
}

void ps1::cardLoad() {
    s_open = !testPlays();
    if (!s_open) return;
    lookAgain();
    makeMine();
    if (s_is.known) {
        if (!s_out.copy.feel && s_out.copy.kept.stick_dead_zone == 15) s_out.copy.kept.stick_dead_zone = static_cast<int16_t>(console_window_settings.stick_dead_zone);
        giveBack(s_out.copy.kept);
    }
}

/* what is worth it is looked at each half second, and is written once it has stayed the same for as long: what OPTIONS changes has its
   last value then. The first look is what the game itself makes of nothing kept, or of what it was given back: nothing to write */
void ps1::cardFrame() {
    static uint32_t frames, seen, tried;
    static bool settled;
    if (!s_open || !console_out_of_game()) {
        s_step = s_tries = 0;    /* (a game began: what was being written is written from its first sector after it, looking at the card again) */
        return;
    }
    if (s_job != Job::NONE) {
        if (!rested()) return;
        const Went went = step();
        if (went == Went::DONE) makeMine();
        if (went == Went::FAILED) ask(true);
        return;
    }
    if (++frames % 30) return;
    static Kept kept;
    gather(kept);
    const uint32_t now = worth(kept);
    if (!settled && now == seen) {
        settled = true;
        s_saved = tried = now;
    }
    if (now != seen || now == s_saved || now == tried) {
        seen = now;
        return;
    }
    tried = now;
    if (mine()) return begin(Job::SAVE);
    if (s_leftAlone && !s_mine.known) return;
    lookAgain();    /* (it may have been put in since) */
    if (mine()) return begin(Job::SAVE);
    if (!s_leftAlone) ask(false);
}
