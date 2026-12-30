/*
 *    cd.cpp: cd.hh
 *
 *    license:BSD-3-Clause
 *    psyqo's read (cdrom-device-readsectors.cpp, MIT, the PCSX-Redux authors) made to stand a real drive, as the workspace's other
 *    ports learned to (Sonic R, Sonic Rush):
 *    - a drive does not queue sectors: when one is fetched late, those that came meanwhile are lost without an error. So sectors
 *      are read whole, and the address in each one's header is compared with the one that is due: an earlier one is dropped, a
 *      later one makes the drive seek back;
 *    - the drive's own check does not cover the way into the RAM: each sector's sum (its last bytes on the disc, mkpsxiso writes
 *      them) is worked out again from what lies in the RAM, outside the interrupt, and a sector that is not right is read again;
 *    - a drive that says nothing for a while is asked to pause, and goes on from the last good sector, at single speed after a
 *      failure;
 *    - after an error a drive may still read on, and once its lid was open it refuses every command until a Nop has looked at it:
 *      so a Nop and a Pause come before the next try (Guitar Hero 3's first console test). While it is not ready it is asked
 *      twice a second, for 20 s;
 *    - a Complete before the read's own Pause (older PCSX-Redux versions send one) is dropped.
 */
#include "cd.hh"

#include <EASTL/atomic.h>
#include <common/hardware/dma.h>
#include <psyqo/cdrom-device.hh>
#include <psyqo/hardware/cdrom.hh>
#include <psyqo/hardware/sbus.hh>
#include <psyqo/kernel.hh>
#include <psyqo/msf.hh>

#include "platform.hh"
#include "stack.hh"

using namespace psyqo::Hardware;

namespace ps1 {
volatile CdCount g_cd;
}

namespace {

enum class State : uint8_t { IDLE, SETLOC, SETMODE, READ, READING, PAUSE, PAUSED, SEEK_BACK, SEEKING_BACK, LOOK, LOOK_AGAIN, CALM, CALMED };
constexpr uint32_t kMostSeeksBack = 16;
constexpr uint32_t kMostParts = 8;
constexpr uint32_t kSecond = 15734;          /* lines */
constexpr uint32_t kPatience = 3 * kSecond;  /* without a sector */
constexpr uint32_t kSums = 64;               /* sectors that wait to be checked, a power of 2 */
constexpr uint32_t kMostSilences = 3, kMostFailures = 6, kMostRefusals = 40;    /* one after another without a sector */
constexpr uint8_t kNotReady = 0x80, kLidOpened = 0x08, kLidFlag = 0x10;

/* a sector's sum: x^32 + x^31 + x^16 + x^15 + x^4 + x^3 + x + 1, the lowest bit first (psx-spx, "CDROM Disk Format") */
uint32_t s_sum[256];

void sumStart() {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t value = i;
        for (int bit = 0; bit < 8; bit++) value = value >> 1 ^ (value & 1 ? 0xD8018001u : 0);
        s_sum[i] = value;
    }
}

[[gnu::optimize("O2")]] uint32_t sum(uint32_t value, const uint32_t *from, uint32_t words) {
    while (words-- > 0) {
        value ^= *from++;
        value = value >> 8 ^ s_sum[value & 255u];
        value = value >> 8 ^ s_sum[value & 255u];
        value = value >> 8 ^ s_sum[value & 255u];
        value = value >> 8 ^ s_sum[value & 255u];
    }
    return value;
}

#ifdef PS1_TEST
/* run.py --cd "S 5" writes 'S' << 24 | 5 here, for each fifth sector: S it is not taken, L it is taken over three sectors late, D nothing is
   taken from then on, E the drive is given a command it does not know, R the same and its answer is "not ready", B a bit of it is another
   one, P each fifth read's own Pause is refused. In small letters the check that finds it is off: such a run has to fail */
extern "C" {
volatile uint32_t ps1_test_cd = 0x2D000000u;
uint32_t ps1_test_cd_hits;
}
bool fault(char which) {
    static uint32_t count;
    const uint32_t asked = ps1_test_cd;
    if ((asked >> 24 & 0xDFu) != static_cast<uint32_t>(which) || ++count % (asked & 0xFFFFFFu) != 0) return false;
    ps1_test_cd_hits++;
    return true;
}
bool unchecked(char which) { return ps1_test_cd >> 24 == static_cast<uint32_t>(which); }
#else
constexpr bool fault(char) { return false; }
constexpr bool unchecked(char) { return false; }
#endif

uint32_t binary(uint32_t bcd) { return (bcd >> 4 & 15u) * 10u + (bcd & 15u); }

class Read : public psyqo::CDRomDevice::Action<State> {
  public:
    Read() : Action("SegaSonicRead") {}

    volatile uint32_t m_got = 0;       /* sectors that came, */
    uint32_t m_checked = 0;            /* and that are right */
    bool m_bad = false;                /* the next one is not */
    volatile bool m_ended = false;
    volatile bool m_unclean = false;   /* an error was answered: a Nop and a Pause first */
    volatile uint8_t m_error = 0;      /* its number, 0: the read did not end with one */

    void start(uint32_t lba, uint32_t count, uint8_t *const *to, uint32_t part, bool slow) {
        registerMe(ps1::g_cdrom);
        setCallback([this](bool) { m_ended = true; });
        m_lba = lba + 150u;
        m_count = count;
        m_to = to;
        m_part = part;
#ifdef PS1_SLOW_DISC    /* (a test's: run.py --kind test-slow) */
        slow = true;
#endif
        m_mode = slow ? 0x20 : 0xA0;    /* whole sectors; double speed */
        m_seeks = 0;
        m_abort = m_ended = m_bad = m_queued = m_deaf = false;
        m_checked = m_got;
        m_error = 0;
        eastl::atomic_signal_fence(eastl::memory_order_release);
        if (m_unclean) {
            setState(State::LOOK);
            CDRom::Command.send(CDRom::CDL::NOP);
        } else {
            seek();
        }
    }
    /* the sums of the sectors that came: 13 lines each. In the time the program waits (psyqo's callbacks), and when the read is over */
    void check() {
        m_queued = false;
        while (!m_bad && m_checked != m_got) {
            psyqo::Kernel::dmaAcquireBarrier();
            const auto &due = m_due[m_checked % kSums];
            const uint32_t both[2] = {due.head, due.head};
            const auto *const at = reinterpret_cast<const uint32_t *>(m_to[m_checked / m_part] + m_checked % m_part * 2048u);
            if (sum(sum(0, both, 2), at, 512) == due.sum || unchecked('b')) {
                m_checked++;
            } else {
                m_bad = true;
                ps1::g_cd.bad = ps1::g_cd.bad + 1;
            }
        }
    }
    /* the read ends, as failed, when its Pause is over. Not at an answer before that: with no action left psyqo stops the program at the
       next one (its irq() takes all there are in one interrupt, before irq_guard.cpp sees them) */
    void abort() {
        psyqo::Kernel::fastEnterCriticalSection();
        m_abort = true;
        CDRom::Command.send(CDRom::CDL::PAUSE);
        psyqo::Kernel::fastLeaveCriticalSection();
    }
    static void drained() {
        for (uint32_t spin = 0; (DMA_CTRL[DMA_CDROM].CHCR & 0x01000000) && spin < 0x100000u; spin++) {
        }
    }

    bool dataReady(const psyqo::CDRomDevice::Response &) override {
        CDRom::Ctrl.throwAway();
        CDRom::DataRequest = 0;
        CDRom::InterruptControl.throwAway();
        if (m_abort || m_deaf || getState() != State::READING) return false;    /* (a sector can land behind a Pause) */
        if (fault('S')) return false;
        if (fault('D')) {
            m_deaf = true;
            return false;
        }
        if (fault('E') || fault('R')) {
            CDRom::Command.send(static_cast<CDRom::CDL>(0x1F));
            return false;
        }
        if (fault('L')) {
            for (const uint16_t from = ps1::lines(); static_cast<uint16_t>(ps1::lines() - from) < 330;) {
            }
        }
        CDRom::DataRequest = 0x80;
        SBus::Dev5Ctrl = 0x20943;
        SBus::ComCtrl = 0x1323;    /* (put back below: with it the SPU loses writes) */
        for (uint32_t spin = 0; !(CDRom::Ctrl.access() & 0x40) && spin < 4096u; spin++) {
        }
        uint32_t head[3];    /* minute, second, frame, mode; the subheader twice */
        fetch(head, 3);
        psyqo::Kernel::dmaAcquireBarrier();
        int32_t ahead = static_cast<int32_t>((binary(head[0]) * 60u + binary(head[0] >> 8)) * 75u + binary(head[0] >> 16) - m_lba - m_got);
        if (unchecked('s') || unchecked('l')) ahead = 0;
        if (ahead == 0 && m_got - m_checked == kSums) {
            pause(State::SEEK_BACK);    /* (nobody checked them for half a second) */
        } else if (ahead == 0) {
            uint8_t *const to = m_to[m_got / m_part] + m_got % m_part * 2048u;
            auto &due = m_due[m_got % kSums];
            due.head = head[1];
            fetch(to, 512);
            fetch(&due.sum, 1);
            if (fault('B')) to[1000] ^= 4;
            m_got = m_got + 1;
            if (m_got == m_count) pause(State::PAUSE, fault('P') ? static_cast<CDRom::CDL>(0x1F) : CDRom::CDL::PAUSE);
            if (!m_queued) {
                m_queued = true;
                psyqo::Kernel::queueCallbackFromISR([this]() { check(); });
            }
        } else if (ahead > 0) {
            ps1::g_cd.skipped = ps1::g_cd.skipped + 1;
            pause(State::SEEK_BACK);
        }
        SBus::ComCtrl = 0x132c;
        CDRom::DataRequest = 0;    /* the error correction's bytes stay unread */
        eastl::atomic_signal_fence(eastl::memory_order_release);
        return false;
    }
    bool end(const psyqo::CDRomDevice::Response &) override { return false; }
    void error(const psyqo::CDRomDevice::Response &response) override {
        ps1::g_cd.errors = ps1::g_cd.errors + 1;
        ps1::g_cd.error = (response.size() > 0 ? response[0] : 0u) << 8 | (response.size() > 1 ? response[1] : 0u);
        m_error = response.size() > 1 && response[1] ? response[1] : 1;
#ifdef PS1_TEST
        if ((ps1_test_cd >> 24) == 'R') m_error = kNotReady;
#endif
        m_unclean = true;
    }
    bool complete(const psyqo::CDRomDevice::Response &) override {
        if (aborted()) return true;
        switch (getState()) {
            case State::SEEKING_BACK:
                setSuccess(false);
                if (++m_seeks > kMostSeeksBack) return true;
                seek();
                return false;
            case State::PAUSED:
                setSuccess(true);
                return true;
            case State::CALMED:
                m_unclean = false;
                seek();
                return false;
            default:
                return false;
        }
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &response) override {
        if (m_abort) return false;
        switch (getState()) {
            case State::SETLOC:
                setState(State::SETMODE);
                CDRom::Command.send(CDRom::CDL::SETMODE, m_mode);
                return false;
            case State::SETMODE:
                setState(State::READ);
                CDRom::Command.send(CDRom::CDL::READN);
                return false;
            case State::READ:
                setState(State::READING);
                return false;
            case State::PAUSE:
                setState(State::PAUSED);
                return false;
            case State::SEEK_BACK:
                setState(State::SEEKING_BACK);
                return false;
            case State::LOOK:
            case State::LOOK_AGAIN:
                /* the first Nop still tells of the lid that it forgets with it: when a second one does, the lid is open */
                if (response.size() > 0 && response[0] & kLidFlag) {
                    if (getState() == State::LOOK) {
                        setState(State::LOOK_AGAIN);
                        CDRom::Command.send(CDRom::CDL::NOP);
                        return false;
                    }
                    m_error = kNotReady;
                    setSuccess(false);
                    return true;
                }
                pause(State::CALM);
                return false;
            case State::CALM:
                setState(State::CALMED);
                return false;
            default:
                setSuccess(false);
                return true;
        }
    }

  private:
    void seek() {
        setState(State::SETLOC);
        uint8_t at[3];
        psyqo::MSF(m_lba + m_got).toBCD(at);
        CDRom::Command.send(CDRom::CDL::SETLOC, at[0], at[1], at[2]);
    }
    void pause(State next, CDRom::CDL command = CDRom::CDL::PAUSE) {
        setState(next);
        CDRom::Command.send(command);
    }
    bool aborted() {
        if (!m_abort) return false;
        m_abort = false;
        setSuccess(false);
        return true;
    }
    static void fetch(void *to, uint32_t words) {
        DMA_CTRL[DMA_CDROM].MADR = reinterpret_cast<uintptr_t>(to);
        DMA_CTRL[DMA_CDROM].BCR = words | 0x10000;
        psyqo::Kernel::dmaReleaseBarrier();
        DMA_CTRL[DMA_CDROM].CHCR = 0x11000000;
        drained();
    }

    uint32_t m_lba = 0, m_count = 0, m_part = 1, m_seeks = 0;
    uint8_t *const *m_to = nullptr;
    uint8_t m_mode = 0;
    volatile bool m_abort = false, m_queued = false, m_deaf = false;
    struct {
        uint32_t head, sum;    /* the subheader (twice on the disc) */
    } m_due[kSums];
};

Read s_read;
struct {
    uint32_t lba, count, part;
    uint8_t *to[kMostParts];
    bool busy, slow, aborting;
    uint32_t failures, refusals, got_before, seen, waited, rest;    /* rest: lines until the next try */
    uint16_t since;
} s_job;
uint32_t s_files[DISC_FILES][2];    /* first sector, bytes */
void (*s_hook)();

void attempt() {
    s_job.got_before = s_job.seen = s_read.m_got;
    s_job.waited = 0;
    s_job.since = ps1::lines();
    s_job.aborting = false;
    s_job.rest = 0;
    s_read.start(s_job.lba, s_job.count, s_job.to, s_job.part, s_job.slow);
}

void startAt(uint32_t lba, uint32_t count, uint8_t *const *to, uint32_t part) {
    ps1::cdFinish();
    ps1::g_cd.reads = ps1::g_cd.reads + 1;
    ps1::g_cd.sectors = ps1::g_cd.sectors + count;
    s_job.lba = lba;
    s_job.count = count;
    s_job.part = part;
    for (uint32_t i = 0; i * part < count; i++) s_job.to[i] = to[i];
    s_job.busy = true;
    s_job.slow = false;
    s_job.failures = s_job.refusals = 0;
    s_read.m_got = 0;
    attempt();
}

void startAt(uint32_t lba, uint32_t count, void *to) {
    uint8_t *const one = static_cast<uint8_t *>(to);
    startAt(lba, count, &one, count);
}

void finish() {
    const uint16_t from = ps1::lines();
    uint16_t before = from;
    uint32_t spent = 0;
    while (!ps1::cdDone()) {
        psyqo::Kernel::Internal::pumpCallbacks();
        if (s_hook) s_hook();
        const uint16_t now = ps1::lines();
        spent += static_cast<uint16_t>(now - before);
        before = now;
    }
    ps1::g_cd.lines = ps1::g_cd.lines + spent;
}

}  // namespace

bool ps1::cdDone() {
    if (!s_job.busy) return true;
    const uint16_t now = lines();
    s_job.waited += static_cast<uint16_t>(now - s_job.since);
    s_job.since = now;
    if (s_job.rest) {
        if (s_job.waited >= s_job.rest) attempt();
        return false;
    }
    if (!s_read.m_ended) {
        if (s_job.seen != s_read.m_got) {
            s_job.seen = s_read.m_got;
            s_job.waited = 0;
#ifdef PS1_TEST
            if (s_read.m_got + 8 < s_job.count && fault('A')) {
                s_job.aborting = true;
                s_read.abort();
            }
#endif
        }
        /* (near its end a read ends by itself) */
        const bool useless = s_read.m_bad && !s_job.aborting && s_read.m_got + 8 < s_job.count;
        if (useless || s_job.waited > kPatience * (s_job.failures + 1)) {
            s_job.waited = 0;
            if (s_job.aborting) discError();    /* not even a Pause is answered */
            s_job.aborting = true;
            s_read.abort();
        }
        return false;
    }
    /* the Pause can be answered before the last sector's DMA is over */
    Read::drained();
    s_read.check();
    /* (all of them there: how the read ended does not matter, and one more try would write behind them. The next read puts the drive right) */
    if (s_read.m_checked == s_job.count) {
        s_job.busy = false;
        return true;
    }
    s_read.m_got = s_read.m_checked;
    if (s_read.m_got != s_job.got_before) s_job.failures = s_job.refusals = 0;
    /* (a Pause that comes while the drive looks for a place is refused as well) */
    const bool silent = s_job.aborting && !s_read.m_bad;
    s_job.waited = 0;
    if (!silent && (s_read.m_error == kNotReady || s_read.m_error == kLidOpened)) {
        if (++s_job.refusals > kMostRefusals) discError();
        s_job.rest = kSecond / 2;
    } else {
        if (++s_job.failures >= (silent ? kMostSilences : kMostFailures)) discError();
        s_job.rest = s_read.m_error ? kSecond / 10 : 1;
    }
    s_job.slow = true;
    g_cd.retried = g_cd.retried + 1;
    return false;
}

uint32_t ps1::cdSector() { return s_job.lba + s_read.m_got; }

void ps1::cdStart(uint32_t file, uint32_t first, uint32_t count, void *to) {
    uint8_t *const one = static_cast<uint8_t *>(to);
    cdStartParts(file, first, count, &one, count);
}

void ps1::cdStartParts(uint32_t file, uint32_t first, uint32_t count, uint8_t *const *to, uint32_t part) {
    psyqo::Kernel::assert(file < DISC_FILES && s_files[file][1] != 0 && (first + count - 1) * 2048 < s_files[file][1], "not on the disc");
    psyqo::Kernel::assert(count <= part * kMostParts, "too many places");
    startAt(s_files[file][0] + first, count, to, part);
}

void ps1::cdFinish() {
    if (s_job.busy) finish();
}

void ps1::cdRead(uint32_t file, uint32_t first, uint32_t count, void *to) {
    cdStart(file, first, count, to);
    finish();
}

void ps1::cdWaitHook(void (*each)()) { s_hook = each; }

uint32_t ps1::cdFileSize(uint32_t file) { return s_files[file][1]; }

/* FILES.TBL in the root directory: "SSFT", the number of files, then the first sector and the bytes of each */
bool ps1::cdOpen() {
    alignas(4) static uint8_t sector[2048];
    static const char name[] = "FILES.TBL;1";
    const auto word = [](const uint8_t *at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<uint32_t>(at[3]) << 24; };
    sumStart();
    startAt(16, 1, sector);
    finish();
    if (__builtin_memcmp(sector + 1, "CD001", 5) != 0) return false;
    startAt(word(sector + 158), 1, sector);
    finish();
    for (uint32_t at = 0; at + 33 < 2048 && sector[at] != 0; at += sector[at]) {
        if (sector[at + 32] != sizeof name - 1 || __builtin_memcmp(sector + at + 33, name, sizeof name - 1) != 0) continue;
        startAt(word(sector + at + 2), 1, sector);
        finish();
        static_assert(8 + sizeof s_files <= sizeof sector);
        if (__builtin_memcmp(sector, "SSFT", 4) != 0 || word(sector + 4) != DISC_FILES) return false;
        __builtin_memcpy(s_files, sector + 8, sizeof s_files);
        return true;
    }
    return false;
}
