// `mosaic_engine --source-watch-self-test`: SourceWatch (io/source_watch.hpp) against made-up
// connections and discovery answers. Nothing here waits.
#include <iostream>
#include <string>

#include "io/source_watch.hpp"

namespace mosaic {

int sourceWatchSelfTest() {
    using Act = SourceWatch::Act;
    using Addresses = SourceWatch::Addresses;
    int failed = 0;
    auto check = [&](bool ok, const std::string& what) {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n";
        if (!ok) ++failed;
    };
    const Addresses none, red{"10.0.0.5:5961"}, blue{"10.0.0.5:5962"}, both{"10.0.0.5:5961", "10.0.0.5:5962"}, otherCard{"10.0.0.5:5961", "10.1.0.5:5961"};

    // One input, driven a tenth of a second at a time; a connection is made again when asked for.
    struct Input {
        SourceWatch w;
        SourceWatch::Time now = SourceWatch::Time{} + std::chrono::hours(1);
        int dropped = 0, moved = 0, silent = 0;
        void run(double seconds, int connections, bool arriving, const Addresses& listed) {
            for (int i = 0; i < static_cast<int>(seconds * 10 + 0.5); ++i) {
                now += std::chrono::milliseconds(100);
                const Act a = w.step(connections, arriving, listed, now);
                dropped += a == Act::Dropped, moved += a == Act::Moved, silent += a == Act::Silent;
                if (a != Act::None) w.made(listed, now);
            }
        }
        int made() const { return dropped + moved + silent; }
    };
    auto start = [&](const Addresses& listed) {
        Input in;
        in.w.made(listed, in.now);
        return in;
    };

    {
        Input in = start(none);
        in.run(5, 0, false, none);
        in.run(60, 1, true, red);
        in.run(5, 1, true, none);
        in.run(60, 1, true, red);
        check(in.made() == 0, "a source that starts, plays, and is missing from discovery for a moment: left alone");
    }
    {
        Input in = start(red);
        in.run(20, 1, true, red);
        in.run(0.2, 0, false, red);  // a fast restart: discovery still has the old address
        check(in.dropped == 1 && in.made() == 1, "its signal drops: connected again at once, and only once");
        in.run(1, 1, true, red);  // the wrong stream is there now
        in.run(0.1, 1, true, none);
        in.run(30, 1, true, blue);
        check(in.moved == 1 && in.made() == 2, "discovery then lists it at another port: connected again, though frames were arriving");
        in.run(600, 1, true, blue);
        check(in.made() == 2, "and after that left alone");
    }
    {
        Input in = start(red);
        in.run(20, 1, true, red);
        in.run(0.2, 0, false, red);
        in.run(1, 1, true, red);
        in.run(1, 1, true, both);  // the old address and the new one, until the old one runs out
        in.run(30, 1, true, blue);
        check(in.dropped == 1 && in.moved == 2 && in.silent == 0, "listed at both addresses for a while: connected again until only the right one is left");
    }
    {
        Input in = start(red);
        in.run(20, 1, true, red);
        in.run(300, 0, false, none);
        check(in.made() == 1, "a source that is switched off isn't connected to over and over");
        in.run(60, 1, true, red);
        check(in.made() == 1, "and is left alone when it comes back at the same address");
        in.run(3600, 1, true, red);
        in.run(30, 1, true, blue);
        check(in.moved == 1, "however late discovery hears of the new address");
    }
    {
        Input in = start(red);
        in.run(20, 1, true, red);
        in.run(20, 1, true, otherCard);
        in.run(20, 1, true, red);
        check(in.made() == 0, "a source also listed on a second network adapter, without a drop: left alone");
        in.run(20, 1, true, blue);
        check(in.moved == 1 && in.made() == 1, "listed only somewhere else (a drop too short to notice): connected again");
    }
    {
        Input in = start(red);
        in.run(20, 1, true, red);
        in.run(9, 1, false, red);
        check(in.made() == 0, "connected but sending nothing for 9 s: left alone");
        in.run(171, 1, false, red);
        check(in.silent >= 3 && in.silent <= 5 && in.made() == in.silent, "for three minutes: connected again, less and less often (" + std::to_string(in.silent) + " times)");
        in = start(red);
        in.run(300, 1, false, red);
        check(in.made() == 0, "a source that has never sent anything (no sound in it, say): left alone");
    }
    std::cout << (failed ? "SOURCE WATCH SELF-TEST FAILED\n" : "source watch self-test: all passed\n");
    return failed ? 1 : 0;
}

}  // namespace mosaic
