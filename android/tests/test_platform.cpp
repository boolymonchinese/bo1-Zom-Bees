// Host tests for the Android platform-layer components (no Android dependency):
// frame pacer, shader cache, touch controls, gamepad mapping, resolution scaling and the game-folder VFS.
#include "test.h"

#include <bo1/display_math.h>
#include <bo1/frame_pacer.h>
#include <bo1/game_fs.h>
#include <bo1/gamepad_map.h>
#include <bo1/low_window.h>
#include <bo1/memory_check.h>
#include <bo1/shader_cache.h>
#include <bo1/touch_input.h>

#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace bo1;

// ---------------------------------------------------------------------------------------------------------------
// FramePacer with a fake clock: sleeping advances the fake time exactly (plus optional overshoot).
static int64_t g_now = 0;
static int64_t g_overshoot = 0;
static int64_t g_slept = 0;
static int64_t FakeNow() { return g_now; }
static void FakeSleep(int64_t ns) { g_slept += ns; g_now += ns + g_overshoot; }

static void test_pacer_steady()
{
    g_now = 1000000000LL; g_slept = 0; g_overshoot = 0;
    FramePacer p(FakeNow, FakeSleep);
    p.setSpinMarginNs(0);
    p.setTargetFps(60);
    CHECK_EQ(p.targetFps(), 60);
    const int64_t period = 1000000000LL / 60;
    p.endFrame();                 // first call only starts the schedule
    int64_t start = g_now;
    for (int i = 0; i < 120; ++i)
    {
        g_now += 4000000;         // the "frame" costs 4 ms
        p.endFrame();
    }
    int64_t elapsed = g_now - start;
    // 120 frames at 60 fps must take 2.0 s, to within one period.
    CHECK(std::llabs(elapsed - 120 * period) <= period);
    CHECK(p.stats().frames >= 120);
}

static void test_pacer_unlimited_and_clamp()
{
    g_now = 5; g_slept = 0; g_overshoot = 0;
    FramePacer p(FakeNow, FakeSleep);
    p.setTargetFps(0);
    for (int i = 0; i < 50; ++i) { g_now += 1000; p.endFrame(); }
    CHECK_EQ(g_slept, 0);         // unlimited never sleeps
    p.setTargetFps(100000);
    CHECK(p.targetFps() <= 1000);
    p.setTargetFps(-3);
    CHECK_EQ(p.targetFps(), 0);
}

static void test_pacer_no_catchup_burst()
{
    g_now = 0; g_slept = 0; g_overshoot = 0;
    FramePacer p(FakeNow, FakeSleep);
    p.setSpinMarginNs(0);
    p.setTargetFps(30);
    const int64_t period = 1000000000LL / 30;
    p.endFrame();
    g_now += 10 * period;         // a one-second hitch (e.g. app was paused)
    p.endFrame();
    int64_t before = g_slept;
    // After the hitch the next frames must each wait a full period again, not run unthrottled to catch up.
    for (int i = 0; i < 5; ++i)
    {
        g_now += 2000000;
        p.endFrame();
    }
    int64_t sleptAfter = g_slept - before;
    CHECK(sleptAfter >= 5 * (period - 2000000) - period);
    CHECK(p.stats().slowFrames >= 1);
    CHECK(p.stats().worstFrameMs >= 10 * period / 1e6 * 0.99);
}

static void test_pacer_overshoot_does_not_drift()
{
    g_now = 0; g_slept = 0; g_overshoot = 700000;   // every sleep overshoots by 0.7 ms
    FramePacer p(FakeNow, FakeSleep);
    p.setSpinMarginNs(0);
    p.setTargetFps(60);
    const int64_t period = 1000000000LL / 60;
    p.endFrame();
    int64_t start = g_now;
    for (int i = 0; i < 300; ++i) { g_now += 1000000; p.endFrame(); }
    int64_t elapsed = g_now - start;
    CHECK(std::llabs(elapsed - 300 * period) <= 2 * period);   // deadline based: no accumulating drift
}

// ---------------------------------------------------------------------------------------------------------------
static std::string MakeTempDir()
{
    char tmpl[] = "/tmp/bo1test.XXXXXX";
    char* d = mkdtemp(tmpl);
    CHECK(d != nullptr);
    return d ? d : "/tmp";
}

static void RemoveTree(const std::string& dir)
{
    std::string cmd = "rm -rf '" + dir + "'";
    int rc = system(cmd.c_str());
    (void)rc;
}

static void test_shader_cache()
{
    std::string dir = MakeTempDir() + "/cache";
    ShaderCache c(dir, 1024 * 1024);

    std::vector<uint8_t> blob(1000);
    for (size_t i = 0; i < blob.size(); ++i) blob[i] = uint8_t(i * 7 + 3);

    uint64_t keyA = ShaderCache::MakeKey("ps_3_0 shader bytes", 19, "Mali-G720|v1");
    uint64_t keyB = ShaderCache::MakeKey("ps_3_0 shader bytes", 19, "Mali-G720|v2");
    CHECK(keyA != keyB);                                   // driver change invalidates
    CHECK(keyA == ShaderCache::MakeKey("ps_3_0 shader bytes", 19, "Mali-G720|v1"));

    std::vector<uint8_t> out;
    CHECK(!c.get(keyA, out));                               // miss
    CHECK(c.put(keyA, blob.data(), blob.size()));
    CHECK(c.contains(keyA));
    CHECK(c.get(keyA, out));
    CHECK(out == blob);
    CHECK_EQ(c.stats().hits, 1u);
    CHECK_EQ(c.stats().misses, 1u);

    // Corrupt one payload byte on disk: must be detected, deleted, and reported as a miss.
    {
        // The cache chooses its own file names; find the single file in the directory instead of guessing.
        std::string cmd = "ls '" + dir + "'";
        FILE* f = popen(cmd.c_str(), "r");
        char line[512] = {0};
        CHECK(f && fgets(line, sizeof line, f));
        if (f) pclose(f);
        std::string fn = dir + "/" + std::string(line);
        while (!fn.empty() && (fn.back() == '\n' || fn.back() == '\r')) fn.pop_back();
        int fd = open(fn.c_str(), O_RDWR);
        CHECK(fd >= 0);
        if (fd >= 0)
        {
            struct stat st; fstat(fd, &st);
            uint8_t b = 0;
            CHECK(pread(fd, &b, 1, st.st_size - 1) == 1);
            b ^= 0x55;
            CHECK(pwrite(fd, &b, 1, st.st_size - 1) == 1);
            close(fd);
        }
    }
    CHECK(!c.get(keyA, out));
    CHECK_EQ(c.stats().corrupt, 1u);
    CHECK(!c.contains(keyA));

    // Trim: write more than the budget and check the oldest entries go first and the total fits.
    ShaderCache small(dir + "2", 10 * 1024);
    std::vector<uint8_t> chunk(2048, 0xAB);
    for (uint64_t k = 1; k <= 8; ++k)
    {
        chunk[0] = uint8_t(k);
        CHECK(small.put(k, chunk.data(), chunk.size()));
        usleep(20000);   // distinct mtimes
    }
    small.trim();
    CHECK(small.stats().bytes <= 10 * 1024);
    CHECK(!small.contains(1));
    CHECK(small.contains(8));

    small.clear();
    CHECK_EQ(small.stats().entries, 0u);
    RemoveTree(dir.substr(0, dir.rfind('/')));
}

static void test_fnv()
{
    // Known FNV-1a 64 test vectors.
    CHECK_EQ(Fnv1a64("", 0), 0xcbf29ce484222325ULL);
    CHECK_EQ(Fnv1a64("a", 1), 0xaf63dc4c8601ec8cULL);
    CHECK_EQ(Fnv1a64("foobar", 6), 0x85944171f73967e8ULL);
}

// ---------------------------------------------------------------------------------------------------------------
static void test_touch_joystick()
{
    TouchControls t;
    t.setViewSize(2000, 1000);
    JoystickConfig j; j.floating = true; j.radius = 0.2f; j.deadzone = 0.1f; j.zoneWidth = 0.5f;
    t.setJoystick(j);                       // radius = 0.2 * 1000 = 200 px

    t.pointerDown(1, 300, 700);
    CHECK(t.joystickActive());
    CHECK(t.state().lx == 0.f && t.state().ly == 0.f);   // thumb exactly at the base

    t.pointerMove(1, 300 + 200, 700);       // full right
    CHECK(std::fabs(t.state().lx - 1.f) < 1e-4f);
    CHECK(std::fabs(t.state().ly) < 1e-4f);

    t.pointerMove(1, 300, 700 - 400);       // far up, beyond the ring: clamped to 1, and "up" is positive
    CHECK(std::fabs(t.state().ly - 1.f) < 1e-4f);
    CHECK(std::fabs(t.state().lx) < 1e-4f);

    t.pointerMove(1, 300 + 10, 700);        // inside the 10 % deadzone
    CHECK(t.state().lx == 0.f);

    t.pointerMove(1, 300 + 200 * 0.55f, 700);   // 55 % of the ring: rescaled (0.55-0.1)/0.9 = 0.5
    CHECK(std::fabs(t.state().lx - 0.5f) < 1e-3f);

    float kx, ky; t.joystickKnob(kx, ky);
    t.pointerMove(1, 300 + 900, 700);       // knob is drawn clamped to the ring
    t.joystickKnob(kx, ky);
    CHECK(std::fabs(kx - 500.f) < 1e-2f);

    t.pointerUp(1);
    CHECK(!t.joystickActive());
    CHECK(t.state().lx == 0.f && t.state().ly == 0.f);

    t.pointerDown(2, 1500, 500);            // right half of the screen: outside the joystick zone
    CHECK(!t.joystickActive());
}

static void test_touch_fixed_joystick()
{
    TouchControls t;
    t.setViewSize(1000, 1000);
    JoystickConfig j; j.floating = false; j.cx = 0.2f; j.cy = 0.8f; j.radius = 0.1f; j.zoneWidth = 0.5f;
    t.setJoystick(j);
    t.pointerDown(1, 900 * 0.5f, 100);      // too far from the fixed stick: ignored
    CHECK(!t.joystickActive());
    t.pointerDown(1, 210, 790);
    CHECK(t.joystickActive());
    float bx, by; t.joystickBase(bx, by);
    CHECK(std::fabs(bx - 200.f) < 1e-3f && std::fabs(by - 800.f) < 1e-3f);
}

static void test_touch_buttons_multitouch()
{
    TouchControls t;
    t.setViewSize(2000, 1000);
    std::vector<ButtonDef> bs;
    ButtonDef fire; fire.id = BTN_FIRE; fire.cx = 0.9f; fire.cy = 0.6f; fire.radius = 0.1f;
    ButtonDef jump; jump.id = BTN_JUMP; jump.cx = 0.8f; jump.cy = 0.8f; jump.radius = 0.1f;
    bs.push_back(fire); bs.push_back(jump);
    t.setButtons(bs);
    JoystickConfig j; t.setJoystick(j);

    t.pointerDown(1, 1800, 600);            // fire
    t.pointerDown(2, 1600, 800);            // jump
    t.pointerDown(3, 300, 700);             // joystick, at the same time
    TouchControls::State s = t.state();
    CHECK(s.buttons & (1u << BTN_FIRE));
    CHECK(s.buttons & (1u << BTN_JUMP));
    CHECK(!(s.buttons & (1u << BTN_RELOAD)));
    CHECK(t.joystickActive());

    t.pointerMove(1, 100, 100);             // sliding off a held button keeps it pressed (sticky)
    CHECK(t.buttonPressed(BTN_FIRE));
    t.pointerUp(1);
    CHECK(!t.buttonPressed(BTN_FIRE));
    CHECK(t.buttonPressed(BTN_JUMP));

    t.pointerDown(4, 1600, 800);            // a second finger can't hold the same button
    t.pointerUp(2);
    CHECK(!t.buttonPressed(BTN_JUMP));      // finger 4 wasn't registered, so releasing 2 releases it

    t.cancelAll();
    CHECK(t.state().buttons == 0 && !t.joystickActive());
}

// ---------------------------------------------------------------------------------------------------------------
static void test_gamepad()
{
    GamepadMapper m;
    CHECK(m.map(keycode::BUTTON_A) >= 0);
    CHECK_EQ(m.map(12345), -1);
    int before = m.map(keycode::BUTTON_X);
    m.set(keycode::BUTTON_X, BTN_GRENADE);
    CHECK_EQ(m.map(keycode::BUTTON_X), (int)BTN_GRENADE);
    m.set(keycode::BUTTON_X, -1);
    CHECK_EQ(m.map(keycode::BUTTON_X), -1);
    m.reset();
    CHECK_EQ(m.map(keycode::BUTTON_X), before);

    float ox, oy;
    GamepadMapper::stickWithDeadzone(0.05f, 0.05f, 0.2f, ox, oy);
    CHECK(ox == 0.f && oy == 0.f);
    GamepadMapper::stickWithDeadzone(1.f, 0.f, 0.2f, ox, oy);
    CHECK(std::fabs(ox - 1.f) < 1e-4f);
    GamepadMapper::stickWithDeadzone(0.6f, 0.8f, 0.2f, ox, oy);    // magnitude 1.0 diagonal keeps direction
    CHECK(std::fabs(std::sqrt(ox * ox + oy * oy) - 1.f) < 1e-3f);
    CHECK(std::fabs(ox / oy - 0.75f) < 1e-3f);

    CHECK(!GamepadMapper::triggerPressed(0.5f, false));
    CHECK(GamepadMapper::triggerPressed(0.6f, false));
    CHECK(GamepadMapper::triggerPressed(0.4f, true));    // hysteresis: stays pressed above the release level
    CHECK(!GamepadMapper::triggerPressed(0.3f, true));
}

static void test_display_math()
{
    RenderSize r = ScaledRenderSize(3200, 1440, 100);
    CHECK(r.width == 3200 && r.height == 1440);
    r = ScaledRenderSize(3200, 1440, 50);
    CHECK(r.width == 1600 && r.height == 720);
    r = ScaledRenderSize(3200, 1440, 75);
    CHECK(r.width % 8 == 0 && r.height % 8 == 0);
    CHECK(r.width == 2400 && r.height == 1080);
    r = ScaledRenderSize(3200, 1440, 1);        // clamped to 25 %
    CHECK(r.width == 800 && r.height == 360);
    r = ScaledRenderSize(300, 200, 25);          // floor applies, but never above the display
    CHECK(r.width == 240 && r.height == 200);
}

// ---------------------------------------------------------------------------------------------------------------
static void test_vfs_paths_and_lookup()
{
    GameFileSystem fs;
    fs.setEntries({{"zone/Common/ui_mp.ff", 100}, {"zone/Common/code_post_gfx_mp.ff", 200},
                   {"main/iw_00.iwd", 300}, {"Zone/English/en_patch_mp.ff", 50}});
    CHECK_EQ(fs.fileCount(), 4u);
    CHECK(fs.isFile("zone\\Common\\ui_mp.ff"));              // backslashes
    CHECK(fs.isFile("ZONE/COMMON/UI_MP.FF"));                // case-insensitive
    CHECK(fs.isFile("./zone/Common/../Common/ui_mp.ff"));    // . and ..
    CHECK(fs.isFile("zone//Common///ui_mp.ff"));             // repeated separators
    CHECK(fs.isDirectory("zone/common/"));                    // trailing slash
    CHECK(fs.isDirectory("ZONE"));
    CHECK(!fs.isFile("zone/Common"));
    CHECK(!fs.exists("zone/Common/missing.ff"));
    CHECK_EQ(fs.size("zone/common/ui_mp.ff"), 100);
    CHECK_EQ(fs.size("nope"), -1);

    std::vector<std::string> l = fs.list("zone");
    CHECK_EQ(l.size(), 2u);                                   // Common + English, original case, sorted
    CHECK(l[0] == "Common" && l[1] == "English");
    l = fs.list("zone\\common");
    CHECK_EQ(l.size(), 2u);
    CHECK(l[0] == "code_post_gfx_mp.ff" && l[1] == "ui_mp.ff");
    CHECK(fs.list("zone/missing").empty());

    fs.setRootPrefix("/storage/emulated/0/BO1/");
    CHECK(fs.isFile("/storage/emulated/0/bo1/zone/Common/ui_mp.ff"));
    CHECK(fs.isFile("zone/Common/ui_mp.ff"));
    CHECK_EQ(fs.normalize("..\\..\\..\\etc\\passwd").find(".."), std::string::npos);   // can't climb out of the root
}

static void test_vfs_read()
{
    std::string dir = MakeTempDir();
    std::string file = dir + "/real.bin";
    std::vector<uint8_t> data(100000);
    for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t((i * 31) ^ (i >> 8));
    {
        FILE* f = fopen(file.c_str(), "wb");
        CHECK(f != nullptr);
        if (f) { fwrite(data.data(), 1, data.size(), f); fclose(f); }
    }

    GameFileSystem fs;
    fs.setEntries({{"zone/Common/ui_mp.ff", (int64_t)data.size()}, {"zone/Common/nofd.ff", 10}});
    int openCalls = 0;
    fs.setOpener([&](const std::string& p) -> int {
        ++openCalls;
        if (p == "zone/Common/ui_mp.ff") return open(file.c_str(), O_RDONLY);
        return -1;
    });

    CHECK_EQ(fs.open("zone/Common/missing.ff"), -2);
    CHECK_EQ(fs.open("zone/Common/nofd.ff"), -5);            // listed but the opener failed
    int h = fs.open("ZONE\\common\\UI_MP.ff");
    CHECK(h > 0);
    CHECK_EQ(fs.handleSize(h), (int64_t)data.size());
    CHECK_EQ(fs.openHandleCount(), 1u);

    std::vector<uint8_t> buf(4096);
    CHECK_EQ(fs.read(h, buf.data(), buf.size(), 5000), 4096);
    CHECK(std::memcmp(buf.data(), data.data() + 5000, 4096) == 0);
    CHECK_EQ(fs.read(h, buf.data(), buf.size(), 0), 4096);              // pread: order doesn't matter
    CHECK(std::memcmp(buf.data(), data.data(), 4096) == 0);
    CHECK_EQ(fs.read(h, buf.data(), buf.size(), (int64_t)data.size() - 100), 100);   // short read at the end
    CHECK_EQ(fs.read(h, buf.data(), buf.size(), (int64_t)data.size()), 0);           // EOF
    CHECK(fs.read(9999, buf.data(), buf.size(), 0) < 0);                              // bad handle

    fs.close(h);
    CHECK_EQ(fs.openHandleCount(), 0u);
    CHECK(fs.read(h, buf.data(), 16, 0) < 0);                                         // closed handle
    fs.close(h);                                                                      // double close is harmless
    RemoveTree(dir);
}

static void test_memory_check()
{
    std::string r = RunMemoryCheck();
    CHECK(r.rfind("RESULT: OK", 0) == 0);
    CHECK(RunMemoryCheck().rfind("RESULT: OK", 0) == 0);   // repeatable in one process
}

static void test_low_window()
{
    const std::string maps =
        "00400000-00500000 r-xp 00000000 00:00 0  /bin/x\n"
        "70000000-70004000 rw-p 00000000 00:00 0\n"
        "f0000000-100010000 rw-p 00000000 00:00 0\n"
        "7f0000000000-7f0000001000 rw-p 00000000 00:00 0\n";
    std::vector<Gap> g = FreeBelow4G(maps);
    CHECK(g.size() == 3);
    if (g.size() == 3)
    {
        CHECK(g[0].begin == 0x10000 && g[0].end == 0x400000);
        CHECK(g[1].begin == 0x500000 && g[1].end == 0x70000000);
        CHECK(g[2].begin == 0x70010000 && g[2].end == 0xf0000000);
    }
    CHECK(FreeBelow4G("").size() == 1 && FreeBelow4G("")[0].end == 0x100000000ull);

    size_t size = 0;
    const uintptr_t base = ReserveLowWindow(64u << 20, &size);
    CHECK(base != 0 && size >= (64u << 20) && base + size <= 0x100000000ull);
    ReleaseLowWindow(base, size);

    const std::string r = RunLowWindowCheck("");
    printf("%s", r.c_str());
    CHECK(r.rfind("LOW MEMORY RESULT: OK", 0) == 0);
    CHECK(RunLowWindowCheck("") == r);
}

int main()
{
    RUN(test_pacer_steady);
    RUN(test_pacer_unlimited_and_clamp);
    RUN(test_pacer_no_catchup_burst);
    RUN(test_pacer_overshoot_does_not_drift);
    RUN(test_fnv);
    RUN(test_shader_cache);
    RUN(test_touch_joystick);
    RUN(test_touch_fixed_joystick);
    RUN(test_touch_buttons_multitouch);
    RUN(test_gamepad);
    RUN(test_display_math);
    RUN(test_vfs_paths_and_lookup);
    RUN(test_vfs_read);
    RUN(test_memory_check);
    RUN(test_low_window);
    TEST_MAIN_END();
}
