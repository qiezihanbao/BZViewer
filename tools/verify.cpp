#include "decode.h"
#include <iostream>
#include "album.h"
#include <d2d1_1.h>
#include "orientation.h"
using std::wstring;
#include "commands.h"
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            std::cerr << __LINE__ << ": " #x << " failed\n";                                                 \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)
// Work only inside the disposable fixture passed by verify.py.
static int controls(const fs::path &root) {
    using namespace UI;
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str()));
    Preferences original;
    CHECK(original.lookup('R') == TurnRight && original.lookup(Shift | 'R') == TurnLeft &&
          original.lookup(Ctrl | 'R') == TurnAround);
    CHECK(original.save());
    std::ofstream(Preferences::file()) << "next 82\nopt16 7\n";
    Preferences legacy;
    legacy.load();
    CHECK(legacy.lookup('R') == Next && legacy.keys[TurnRight] == 0 && legacy.opt[Backdrop] == 0);
    // Forward canvas transform + inverse JPEG ROI for all eight orientations.
    Orientation rotation;
    for (int n = 0; n < 4; ++n) {
        for (int mirror : {-1, 1}) {
            auto o = rotation;
            o.sx *= mirror;
            float w = o.swap ? 80.f : 160.f, h = o.swap ? 160.f : 80.f;
            auto m = o.matrix(5, 7, w, h);
            auto p = m.TransformPoint({20, 20}), q = m.TransformPoint({80, 60});
            auto roi = o.source({(std::min(p.x, q.x) - 5) / w, (std::min(p.y, q.y) - 7) / h,
                                 (std::max(p.x, q.x) - 5) / w, (std::max(p.y, q.y) - 7) / h, true});
            CHECK(roi.x0 == .125f && roi.x1 == .5f && roi.y0 == .25f && roi.y1 == .75f && roi.active);
        }
        rotation.turn(true);
    }
    CHECK(rotation.original());
    rotation.turn(false);
    CHECK(rotation.swap && rotation.sx == 1 && rotation.sy == -1);
    CHECK(valid(Ctrl | Shift | 'N') && !valid(Ctrl | VK_OEM_COMMA));
    CHECK(original.lookup(Ctrl | Shift | 'C') == CopyPath);
    original.keys[Next] = Ctrl | Shift | 'N';
    original.keys[Sort] = 0;
    original.order = 3;
    original.opt[Wheel] = WheelBrowse;
    original.opt[CtrlWheel] = WheelFrame;
    original.opt[ShiftWheel] = WheelOff;
    original.opt[SideBack] = MouseInfo;
    original.opt[Double] = Maximize;
    CHECK(original.save());
    Preferences loaded;
    loaded.load();
    CHECK(loaded.keys == original.keys && loaded.order == 3 && loaded.opt == original.opt);
    std::ofstream(Preferences::file()) << "opt4 1\nopt5 2\nopt9 -1\nopt13 999\n";
    loaded.load();
    CHECK(loaded.opt[Wheel] == WheelBrowse && loaded.opt[Double] == Disabled &&
          loaded.opt[Middle] == ToggleSize && loaded.opt[CtrlWheel] == WheelZoom);
    CHECK(Preferences{}.save());
    loaded.load();
    CHECK(loaded.lookup(Ctrl | Shift | 'C') == CopyPath && loaded.lookup(VK_RIGHT) == Next);

    auto a = root / "a", b = root / "b";
    CHECK(fs::create_directory(a) && fs::create_directory(b));
    auto first = a / "1.png", current = a / "2.jpg", last = a / "10.gif", single = b / "4.bmp";
    for (auto &file : {first, current, last, single, a / "other.txt"})
        std::ofstream(file).put('x');
    auto stamp = fs::last_write_time(first);
    fs::last_write_time(current, stamp);
    fs::last_write_time(last, stamp - std::chrono::hours(2));
    Album album;
    auto ready = [&](const fs::path &file) {
        auto time = Key(Job{file, 1, 1, 0}).time;
        for (int i = 0; i < 1000; ++i) {
            if (album.accept(file, time)) return true;
            Sleep(1);
        }
        return false;
    };
    album.begin(nullptr, current, 0);
    album.move(1, true);
    album.begin(nullptr, single, 1);
    album.begin(nullptr, current, 0);
    for (int n : {1, 1, -1})
        album.move(n, true);
    CHECK(ready(current) && album.position() == L"2 / 3");
    CHECK(album.move(0, true).first == last && !album.can(1, false));
    CHECK(album.move(1, true).first == first);
    for (int order : {1, 2, 3}) {
        album.begin(nullptr, current, order);
        CHECK(ready(current));
        CHECK(album.move(1, true).first == (order == 2 ? last : first));
    }
    album.begin(nullptr, single, 0);
    CHECK(ready(single) && album.position() == L"1 / 1");
    CHECK(!album.can(1, true) && !album.can(-1, true) && album.move(1, true).first.empty());
    album.begin(nullptr, current, 0);
    CHECK(ready(current));
    CHECK(fs::remove(current));
    CHECK(album.refresh(nullptr) && !album.refresh(nullptr) && album.updating());
    CHECK(album.containsCurrent() && album.position() == L"2 / 3");
    CHECK(ready(current) && !album.updating() && !album.containsCurrent() && album.neighbor() == last);
    CHECK(album.move(1, false).first == last);
    album.anchor(current, 0);
    CHECK(album.move(-1, false).first == first);
    std::cout << "8 orientations, bindings, preferences, folder epochs, refresh, 4 sort orders (1/2/10), "
                 "missing file passed\n";
    return 0;
}
int wmain(int argc, wchar_t **argv) {
    if (argc == 2) CHECK(controls(argv[1]) == 0);
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
    ComPtr<IWICImagingFactory> factory;
    CHECK(SUCCEEDED(
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))));
    int tests = 0, parallel = 0;
    for (auto file : {L"rst0.jpg", L"rst1.jpg", L"rst2.jpg", L"plain.jpg", L"prog.jpg"}) {
        for (unsigned scale = 2; scale <= 8; scale++) {
            Job job{file, 2048 * scale / 8, 1360 * scale / 8, 1};
            Frame a, b, c;
            CHECK(jpeg(job, a));
            job.parallel = false;
            CHECK(jpeg(job, b));
            CHECK(a.w == b.w && a.h == b.h && a.bgra == b.bgra);
            if (a.parts > 1) ++parallel;
            job.view = {.31f, .22f, .69f, .78f, true};
            CHECK(jpeg(job, c));
            CHECK(c.w < a.w && c.h < a.h && c.x + c.w <= a.w && c.y + c.h <= a.h);
            for (unsigned y = 4; y + 4 < c.h; y++)
                CHECK(!memcmp(&a.bgra[((y + c.y) * a.w + c.x + 4) * 4], &c.bgra[(y * c.w + 4) * 4],
                              (c.w - 8) * 4));
            ++tests;
        }
    }
    std::cout << tests << " pixel comparisons, " << parallel << " parallel\n";
    CHECK(concurrency() == 1 || parallel >= 12);
    Frame rotated, icc, png, straight;
    CHECK(jpeg({L"straight.jpg", 800, 800, 1}, straight));
    CHECK(!jpeg({L"exif.jpg", 800, 800, 1}, rotated));
    CHECK(wic(factory.Get(), {L"exif.jpg", 4096, 4096, 1}, rotated));
    CHECK(rotated.width == 1360 && rotated.height == 2048);
    CHECK(jpeg({L"icc.jpg", 800, 800, 1}, icc) && !icc.icc.empty());
    CHECK(wic(factory.Get(), {L"alpha.png", 512, 512, 1}, png));
    CHECK(png.bgra[3] == 128 && png.bgra[2] == 128);
    Job job{L"plain.jpg", 1024, 680, 1};
    Frame orig, copy;
    CHECK(jpeg(job, orig));
    Key key(job);
    Disk::save(key, orig);
    CHECK(Disk::load(key, copy));
    CHECK(copy.bgra == orig.bgra);
    auto modified = key;
    modified.time++;
    CHECK(!Disk::load(modified, copy));
    std::ofstream(Disk::name(key), std::ios::binary | std::ios::app).put('x');
    {
        std::fstream f(Disk::name(key), std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(25);
        f.write("BAD!", 4);
    }
    CHECK(!Disk::load(key, copy));
    Level cache(9);
    auto frame = std::make_shared<Frame>();
    frame->w = frame->h = 1;
    auto third = modified;
    third.time++;
    cache.insert(key, frame);
    cache.insert(modified, frame);
    CHECK(cache.get(key));
    cache.insert(third, frame);
    CHECK(!cache.get(modified) && cache.get(key) && cache.used == 8);
    std::cout << "EXIF ICC PNG BGR24 cache corruption + LRU passed\n";
}
