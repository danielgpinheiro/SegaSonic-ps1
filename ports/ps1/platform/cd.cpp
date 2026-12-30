/*
 *    cd.cpp: cd.hh
 *
 *    license:BSD-3-Clause
 *    psyqo's read (cdrom-device-readsectors.cpp, MIT, the PCSX-Redux authors) made to stand a real drive, as the workspace's other
 *    ports learned to (Sonic R, Sonic Rush):
 *    - a drive does not queue sectors: when one is fetched late, those that came meanwhile are lost without an error. So sectors
 *      are read whole, and the address in each one's header is compared with the one that is due: an earlier one is dropped, a
 *      later one makes the drive seek back;
 *    - a drive that says nothing for a while is asked to pause, which always answers, and goes on from the last good sector, at
 *      single speed after a failure;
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

enum class State : uint8_t { IDLE, SETLOC, SETMODE, READ, READING, PAUSE, PAUSED, SEEK_BACK, SEEKING_BACK };
constexpr uint32_t kMostSeeksBack = 16;
constexpr uint32_t kMostParts = 8;
constexpr uint32_t kPatience = 3 * 15734;    /* lines without a sector: about 3 s */

uint32_t binary(uint32_t bcd) { return (bcd >> 4 & 15u) * 10u + (bcd & 15u); }

class Read : public psyqo::CDRomDevice::Action<State> {
  public:
    Read() : Action("SegaSonicRead") {}

    volatile uint32_t m_got = 0;
    volatile bool m_ended = false, m_good = false;

    void start(uint32_t lba, uint32_t count, uint8_t *const *to, uint32_t part, bool slow) {
        registerMe(ps1::g_cdrom);
        setCallback([this](bool good) {
            m_good = good;
            m_ended = true;
        });
        m_lba = lba + 150u;
        m_count = count;
        m_to = to;
        m_part = part;
#ifdef PS1_SLOW_DISC    /* (a test's: run.py --kind test-slow) */
        slow = true;
#endif
        m_mode = slow ? 0x20 : 0xA0;    /* whole sectors; double speed */
        m_seeks = 0;
        m_abort = m_ended = m_good = false;
        eastl::atomic_signal_fence(eastl::memory_order_release);
        seek();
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
        if (m_abort || getState() != State::READING) return false;    /* (a sector can land behind a Pause) */
        CDRom::DataRequest = 0x80;
        SBus::Dev5Ctrl = 0x20943;
        SBus::ComCtrl = 0x1323;    /* (put back below: with it the SPU loses writes) */
        for (uint32_t spin = 0; !(CDRom::Ctrl.access() & 0x40) && spin < 4096u; spin++) {
        }
        uint32_t head[3];    /* minute, second, frame, mode; the subheader twice */
        fetch(head, 3);
        psyqo::Kernel::dmaAcquireBarrier();
        const int32_t ahead = static_cast<int32_t>((binary(head[0]) * 60u + binary(head[0] >> 8)) * 75u + binary(head[0] >> 16) - m_lba - m_got);
        if (ahead == 0) {
            fetch(m_to[m_got / m_part] + m_got % m_part * 2048u, 512);
            m_got = m_got + 1;
            if (m_got == m_count) pause(State::PAUSE);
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
            default:
                return false;
        }
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &) override {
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
    void pause(State next) {
        setState(next);
        CDRom::Command.send(CDRom::CDL::PAUSE);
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
    volatile bool m_abort = false;
};

Read s_read;
struct {
    uint32_t lba, count, part;
    uint8_t *to[kMostParts];
    bool busy, slow, aborting;
    uint32_t failures, got_before, seen, waited;
    uint16_t since;
} s_job;
uint32_t s_files[DISC_FILES][2];    /* first sector, bytes */
void (*s_hook)();

void attempt() {
    s_job.got_before = s_job.seen = s_read.m_got;
    s_job.waited = 0;
    s_job.since = ps1::lines();
    s_job.aborting = false;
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
    s_job.failures = 0;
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
    if (!s_read.m_ended) {
        const uint16_t now = lines();
        s_job.waited += static_cast<uint16_t>(now - s_job.since);
        s_job.since = now;
        if (s_job.seen != s_read.m_got) {
            s_job.seen = s_read.m_got;
            s_job.waited = 0;
        }
        if (s_job.waited > kPatience * (s_job.failures + 1)) {
            s_job.waited = 0;
            if (s_job.aborting) discError();    /* not even a Pause is answered */
            s_job.aborting = true;
            s_read.abort();
        }
        return false;
    }
    /* the Pause can be answered before the last sector's DMA is over */
    Read::drained();
    if (s_read.m_good && s_read.m_got == s_job.count) {
        s_job.busy = false;
        return true;
    }
    s_job.failures = s_read.m_got != s_job.got_before ? 0 : s_job.failures + 1;
    if (s_job.failures == 3) discError();
    s_job.slow = true;
    g_cd.retried = g_cd.retried + 1;
    attempt();
    return false;
}

uint32_t ps1::cdArrived() { return s_read.m_got; }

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
