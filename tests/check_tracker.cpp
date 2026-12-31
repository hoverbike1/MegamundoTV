#include "../src/channel_tracker.h"
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { \
    std::cerr << "check_tracker:" << __LINE__ << " failed: " #expr << '\n'; \
    std::exit(1); } } while (false)

static void checkTracker() {
    constexpr uint32_t mega = 0x24E4D33F, weazel = 0xE7827E35, unknown = 1234;
    constexpr uint32_t ad = 0xADD06991, ad2 = 0x7FF26412, none = 0xFFFFFFFF;
    ChannelTracker tv;
    CHECK(tv.target() == -1 && !tv.isMega(none));
    tv.set(ad, 7);
    tv.update(1, 2, 7);
    CHECK(tv.target() == -1);
    tv.queue(7, mega, 3); // Incoming clip identifies the still-visible parent.
    CHECK(tv.target() == 7 && tv.isMega(3));
    tv.queue(3, unknown, 4);
    tv.queue(4, ad2, 6);
    tv.set(weazel, 3); // Parent slot reused, successors stay on their own chain.
    tv.queue(3, ad, 1);
    CHECK(!tv.isMega(3) && !tv.isMega(1) && tv.isMega(6));
    tv.update(1, 3, 1);
    tv.update(1, 3, none);
    CHECK(tv.target() == 7);
    tv.update(1, 2, 6);
    tv.update(2, 2, 7);
    CHECK(tv.target() == -1); // Multiple different on-air candidates.
    tv.update(2, 2, none);
    CHECK(tv.target() == 6);
    tv.update(1, 2, 1);
    CHECK(tv.target() == -1);
    tv.update(1, 2, 6);
    tv.queue(6, weazel, none); // Failed queue cannot change the active chain.
    CHECK(tv.target() == 6);
    tv.queue(6, weazel, 0);
    CHECK(tv.target() == -1 && !tv.isMega(0) && !tv.isMega(7));
    tv.queue(0, mega, 2);
    CHECK(!tv.isMega(2));
    tv.set(mega, 6);
    CHECK(tv.isMega(6) && tv.target() == -1);
    tv.update(1, 2, 6);
    CHECK(tv.target() == 6);
    tv.queue(none, mega, 6);
    CHECK(!tv.isMega(6) && tv.target() == -1);
    tv.set(mega, none);
    tv.set(mega, 8);
    tv.update(1, 2, 8);
    CHECK(!tv.isMega(8) && tv.target() == -1);
    tv.set(mega, 0);
    tv.update(1, 2, 0);
    CHECK(tv.target() == 0);
    tv.update(1, 2, none);
    CHECK(tv.target() == -1);
    // Both networks can show these clips. Neither route may be changed by
    // the adverts, even if a single slot is reused between two queues.
    for (uint32_t spot : {0x02142DF4u, 0x7AB3F926u, 0xAEF38BCAu,
                          0xD4F8679Bu, 0xB7CB85AEu, ad, ad2}) {
        ChannelTracker test;
        test.set(spot, 0); test.update(1, 2, 0);
        CHECK(test.target() == -1);
        test.set(mega, 1); test.queue(1, spot, 2); test.update(1, 2, 2);
        CHECK(test.target() == 2);
        test.set(weazel, 3); test.queue(3, spot, 2); test.update(1, 2, 2);
        CHECK(test.target() == -1);
    }
    ChannelTracker modes;
    modes.set(unknown, 7, 1); modes.update(1,2,7);
    CHECK(modes.target()==-1);
    modes.queue(7,ad,0,1);
    CHECK(modes.target()==7 && modes.isMega(0));
    modes.set(mega,3,0); modes.queue(3,ad,4,0);
    modes.update(1,2,4);
    CHECK(modes.target()==-1 && !modes.isMega(3));
    modes.update(1,2,0);
    CHECK(modes.target()==0);
    modes.queue(0, unknown, 3, 0);
    CHECK(modes.target()==-1 && !modes.isMega(7));
    modes.set(weazel,1,1); modes.queue(1,ad,2,1);
    CHECK(!modes.isMega(1));
    modes.set(unknown,0,0); modes.queue(0,mega,4,1);
    CHECK(!modes.isMega(4));
}

// Independently expected slot at each successful screen update. The first
// three captures include recorded viewer labels. The last two test the other
// root order, using the repeated clips to link each channel across traces.
static std::vector<int> expected(const std::string& path) {
    if (path.find("20261230-channel-cycle") != std::string::npos)
        return {-1, -1, 6, -1, -1, 6, 3, 4};
    if (path.find("20261230-megamundo-mark") != std::string::npos)
        return {-1, 5, 3, 4, 7};
    if (path.find("20261230-navigation") != std::string::npos)
        return {-1, 6, -1, 6, 3, 4};
    if (path.find("20261230-async-validation") != std::string::npos)
        return {-1, -1, -1, -1, 5, -1, -1, 5, 7, 4, 5};
    return {};
}

static bool replay(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        std::cerr << "Cannot open " << path << '\n';
        return false;
    }
    ChannelTracker tv;
    std::vector<int> observed;
    std::string line;
    uint64_t firstSet = 0;
    unsigned queued = 0;
    while (std::getline(input, line)) {
        // The native-audio log is a single TV. Ignore the old plugin's own
        // identification and target fields, including its false positives.
        if (line.rfind("TV ",0)==0) {
            char event[16]{};
            unsigned clip{};
            int parent, slot;
            if (sscanf_s(line.c_str(),"TV %15s clip=%x parent=%d slot=%d",
                         event,16u,&clip,&parent,&slot)!=4) continue;
            int option=-1;
            auto pos=line.find(" option=");
            if(pos!=std::string::npos) option=std::stoi(line.substr(pos+8));
            if (std::string(event)=="set") tv.set(clip,slot,option);
            if (std::string(event)=="queue") {
                tv.queue(parent,clip,slot,option);
                ++queued;
                if (path.find("20261231-native-audio")!=std::string::npos) {
                    if (clip==0xFF8EF8CB && parent==0) CHECK(tv.target()==0);
                    if (clip==0x7AB3F926 && parent==0) CHECK(tv.target()==0 && tv.isMega(slot));
                    if (clip==0x02142DF4 || clip==0xAEF38BCA) CHECK(!tv.isMega(slot));
                }
            }
            if (std::string(event)=="update") {
                tv.update(1,2,slot);
                observed.push_back(tv.target());
            }
            continue;
        }
        std::istringstream row(line);
        std::string kind, arrow;
        uint64_t tick, a, b, c, d;
        int result;
        if (!(row >> tick >> kind)) continue;
        if (kind != "set" && kind != "queue" && kind != "update") continue;
        if (!(row >> std::hex >> a >> b >> c >> d >> arrow >> std::dec >> result)
            || arrow != "->") return false;
        if (kind == "set") {
            if (!firstSet) firstSet = tick;
            tv.set(uint32_t(a), uint32_t(result));
        } else if (kind == "queue") {
            tv.queue(uint32_t(a), uint32_t(b), uint32_t(result));
        } else if (!uint32_t(c) && result) {
            tv.update(a, b, uint32_t(d));
            observed.push_back(tv.target());
        }
    }
    auto wanted = expected(path);
    if (path.find("20261231-native-pair") != std::string::npos) {
        // Tester confirmed Megamundo only. The first four updates are
        // Weazel. Subsequent on-air slots all belong to the same station.
        wanted = {-1,-1,-1,-1,5,7,7,3,3,0,0};
    }
    if (path.find("20261231-native-option") != std::string::npos)
        wanted = {-1,-1,-1,-1,-1,3,-1,-1,3,-1,3,-1,-1,-1,-1,3,-1,-1,3,-1};
    if (path.find("20261231-native-audio") != std::string::npos) {
        // The first station is unknown until FF8EF8CB is queued. The
        // 4AA66B47 chain is the Weazel false positive reported in this run.
        CHECK(queued==17);
        wanted = {-1,-1,1,1,-1,1,6,6,0,0,1,1,2,2,-1,-1,-1,-1,2,-1,-1,2,
                  -1,-1,-1,-1,0,-1,-1,-1,-1,0,-1,-1,0,-1,-1,0,-1,-1,0,
                  -1,-1,0,-1,-1,-1,-1,-1,-1,4,-1,-1};
    }
    // The scratch trace is overwritten each run. Its last two updates are
    // for a different screen and must not detach the first screen's slot 0.
    if (firstSet == 205263093)
        wanted = {-1, 3, 5, 4, 0, 6, 7, 3, 1, -1, -1, 1, -1, -1, 1, 7, 0, -1, 0, -1, 0, 0, 0};
    std::cout << path << (wanted.empty() ? " (unlabelled)" : " (checked)") << ":";
    for (int slot : observed) std::cout << ' ' << slot;
    std::cout << '\n';
    return !observed.empty() && (wanted.empty() || observed == wanted);
}

int main(int argc, char** argv) {
    checkTracker();
    for (int i = 1; i < argc; ++i)
        if (!replay(argv[i])) return 1;
    std::cout << "Channel tracker checks passed.\n";
}
