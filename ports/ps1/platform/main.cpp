/*
 *    main.cpp: the PS1's program: starts the machine, opens the disc, then a frame of the game a vertical blank
 *
 *    license:BSD-3-Clause
 */
#include <common/syscalls/syscalls.h>
#include <psyqo/application.hh>
#include <psyqo/coroutine.hh>

#include "cd.hh"
#include "irq_guard.hh"
#include "pads.hh"
#include "platform.hh"
#include "stack.hh"

psyqo::GPU *g_ps1GPU;               /* (irq_guard.cpp's) */
psyqo::CDRomDevice *g_ps1CDRom;

namespace ps1 {
psyqo::GPU *g_gpu;
psyqo::CDRomDevice *g_cdrom;
}  // namespace ps1

namespace {

class Program final : public psyqo::Application {
    psyqo::CDRomDevice m_cdrom;
    psyqo::Coroutine<> m_start;
    bool m_ready = false;

    void prepare() override {
        psyqo::GPU::Configuration config;
        config.set(psyqo::GPU::Resolution::W320)
            .set(psyqo::GPU::VideoMode::NTSC)
            .set(psyqo::GPU::ColorMode::C15BITS)
            .set(psyqo::GPU::Interlace::PROGRESSIVE);
        gpu().initialize(config);
        m_cdrom.prepare();
        g_ps1GPU = ps1::g_gpu = &gpu();
        g_ps1CDRom = ps1::g_cdrom = &m_cdrom;
        PS1IrqGuardInstall();
        ps1::crashInstall();
        ps1::padsPrepare();
    }

    void start() override {
        m_start = open();
        m_start.resume();
    }

    psyqo::Coroutine<> open() {
        using namespace psyqo::timer_literals;
        for (int tries = 0; !co_await m_cdrom.reset(); tries++) {
            if (tries == 10) ps1::discError();
            co_await gpu().delay(1_s);
        }
        m_ready = true;
    }

    void frame() override {
        static bool started;
        ps1::g_frames = ps1::g_frames + 1;
        if (!m_ready) return;
        if (!started) {
            started = true;
            if (!ps1::cdOpen()) ps1::discError();
            ps1::gameStart();
        }
        ps1::gameFrame();
    }
};

Program s_program;

void run() {
    s_program.run();
}

}  // namespace

int main() {
    ps1::runOnStack(run);
}
