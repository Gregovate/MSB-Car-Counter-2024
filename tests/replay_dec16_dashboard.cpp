// Host-only experiment. Run from the Car checkout using the command in
// docs/incident-2026-12-16-car.md. There are no Arduino or video dependencies.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
#include "traffic/LivePassage.h"
#include "traffic/BeamTimeline.h"
#include "traffic/PassagePolicy.h"

namespace {
// Zero-based 30 fps frame numbers from the dashboard's text labels.
// The first two fields are the displayed total before this window and
// the frame of its next increment (zero means none in this window).
// Next two fields are the first red and first following green frames
// for the Car arch. Zeroes indicate no visible red or no arch (Gate).
// A window groups screen activity separated by >1 s of both-clear.
// This groups the output for review only. Neither detector is reset
// between windows. One window can include multiple vehicles.
enum Levels { Clear=0, A=1, B=2, Both=3 };
struct Edge { unsigned frame; Levels levels; };
struct Window { unsigned before, increment, redStart, redEnd; std::vector<Edge> changes; };

const std::vector<Window> earlyCar = {
    {31, 186, 75, 189, {{41,A}, {55,Both}, {164,B}, {182,Clear}}},
    {32, 699, 581, 702, {{547,A}, {572,Both}, {675,B}, {694,Clear}}},
    {33, 1047, 928, 1050, {{896,A}, {908,Both}, {1014,B}, {1045,Clear}}},
    {34, 1325, 1193, 1329, {{1158,A}, {1174,Both}, {1286,B}, {1321,Clear}}},
    {35, 1764, 1623, 1766, {{1523,A}, {1617,Both}, {1735,B}, {1764,Clear}}},
    {36, 2059, 1944, 2063, {{1909,A}, {1927,Both}, {2037,B}, {2055,Clear}}},
    {37, 2337, 2214, 2339, {{2179,A}, {2201,Both}, {2314,B}, {2333,Clear}}},
    {38, 2701, 2557, 2704, {{2521,A}, {2545,Both}, {2678,B}, {2698,Clear}}},
    {39, 3266, 2885, 3269, {{2848,A}, {2873,Both}, {3241,B}, {3262,Clear}}},
    {40, 4123, 4019, 4125, {{3686,A}, {4013,Both}, {4104,B}, {4118,Clear}}},
    {41, 4356, 4256, 4357, {{4221,A}, {4246,Both}, {4343,B}, {4353,Clear}}},
    {42, 4664, 4548, 4667, {{4513,A}, {4532,Both}, {4643,B}, {4660,Clear}}},
    {43, 4877, 4807, 4880, {{4772,A}, {4783,Both}, {4852,B}, {4873,Clear}}},
    {44, 5545, 5436, 5547, {{5392,A}, {5430,Both}, {5526,B}, {5540,Clear}}},
    {45, 6265, 5682, 6270, {{5646,A}, {5672,Both}, {6247,B}, {6263,Clear}}},
    {46, 6667, 6581, 6668, {{6547,A}, {6566,Both}, {6648,B}, {6663,Clear}}},
    {47, 7001, 6806, 7004, {{6773,A}, {6786,Both}, {6975,B}, {6997,Clear}}},
    {48, 7289, 7226, 7292, {{7191,A}, {7205,Both}, {7269,B}, {7285,Clear}}},
    {49, 7600, 7501, 7603, {{7466,A}, {7479,Both}, {7577,B}, {7596,Clear}}},
    {50, 7896, 7824, 7900, {{7790,A}, {7804,Both}, {7878,B}, {7891,Clear}}},
    {51, 8119, 8050, 8117, {{8015,A}, {8026,Both}, {8092,B}, {8109,Clear}}},
    {52, 8338, 8261, 8340, {{8226,A}, {8240,Both}, {8315,B}, {8334,Clear}}},
    {53, 8753, 8571, 8756, {{8535,A}, {8553,Both}, {8691,B}, {8749,Clear}}},
    {54, 0, 0, 0, {{8966,A}, {8983,Clear}, {8985,B}, {8995,Both}, {9004,A}, {9013,Both}, {9060,B}, {9103,Clear}}},
    {54, 9653, 9609, 9656, {{9575,A}, {9587,Both}, {9640,B}, {9649,Clear}}},
    {55, 9803, 9764, 9805, {{9730,A}, {9740,Both}, {9789,B}, {9800,Clear}}},
};

const std::vector<Window> laterCar = {
    {71, 194, 88, 200, {{54,A}, {69,Both}, {166,B}, {194,Clear}}},
    {72, 511, 385, 513, {{350,A}, {367,Both}, {489,B}, {507,Clear}}},
    {73, 875, 758, 878, {{725,A}, {737,Both}, {854,B}, {872,Clear}}},
    {74, 1220, 1158, 1220, {{1115,A}, {1121,Clear}, {1125,A}, {1131,Both}, {1134,A}, {1142,Both}, {1202,B}, {1215,Clear}}},
    {75, 1534, 1485, 1538, {{1449,A}, {1460,Both}, {1520,B}, {1532,Clear}}},
    {76, 2119, 2025, 2123, {{1993,A}, {2007,Both}, {2097,B}, {2115,Clear}}},
    {77, 2393, 2318, 2395, {{2284,A}, {2298,Both}, {2370,B}, {2390,Clear}}},
    {78, 2782, 2682, 2786, {{2648,A}, {2662,Both}, {2766,B}, {2780,Clear}}},
    {79, 3018, 2910, 3021, {{2876,A}, {2893,Both}, {2999,B}, {3015,Clear}}},
    {80, 3510, 3307, 3513, {{3274,A}, {3297,Both}, {3489,B}, {3507,Clear}}},
    {81, 0, 0, 0, {{3832,A}, {3847,Clear}, {3848,A}, {3850,Both}, {3905,B}, {3918,Clear}}},
    {81, 4455, 4104, 4432, {{4062,A}, {4098,Both}, {4407,B}, {4455,Clear}}},
    {82, 4934, 4864, 4932, {{4829,A}, {4840,Both}, {4917,B}, {4927,Clear}}},
    {83, 5106, 5046, 5110, {{5011,A}, {5023,Both}, {5089,B}, {5106,Clear}}},
    {84, 5473, 5469, 5478, {{5268,A}, {5464,Both}, {5471,A}, {5490,Both}, {5597,B}, {5787,Clear}}},
    {85, 6211, 6113, 6215, {{6078,A}, {6092,Both}, {6192,B}, {6209,Clear}}},
    {86, 6600, 6509, 6603, {{6478,A}, {6494,Both}, {6578,B}, {6595,Clear}}},
    {87, 0, 0, 0, {{6744,A}, {6762,Both}, {6797,B}, {6808,Clear}}},
    {87, 7102, 6966, 7105, {{6931,A}, {6945,Both}, {7046,B}, {7098,Clear}}},
    {88, 7434, 7317, 7436, {{7284,A}, {7303,Both}, {7414,B}, {7430,Clear}}},
    {89, 7761, 7684, 7764, {{7660,A}, {7666,Both}, {7669,A}, {7676,Both}, {7740,B}, {7758,Clear}}},
    {90, 0, 0, 0, {{7960,A}, {7970,Clear}, {7972,A}, {7973,Clear}, {7976,B}, {8006,Both}, {8037,B}, {8087,Clear}}},
    {90, 8310, 8291, 8314, {{8257,A}, {8265,Both}, {8299,B}, {8308,Clear}}},
};

const std::vector<Window> laterGate = {
    {0, 805, 0, 0, {{687,A}, {710,Both}, {788,B}, {802,Clear}}},
    {1, 1660, 0, 0, {{1551,A}, {1589,Both}, {1646,B}, {1657,Clear}}},
    {2, 1957, 0, 0, {{1878,A}, {1909,Both}, {1945,B}, {1955,Clear}}},
    {3, 2560, 0, 0, {{2470,A}, {2483,Both}, {2546,B}, {2557,Clear}}},
    {4, 3410, 0, 0, {{3315,A}, {3332,Both}, {3395,B}, {3409,Clear}}},
    {5, 3594, 0, 0, {{3530,A}, {3541,Both}, {3582,B}, {3593,Clear}}},
    {6, 3785, 0, 0, {{3719,A}, {3734,Both}, {3770,B}, {3780,Clear}}},
    {7, 4099, 0, 0, {{4004,A}, {4026,Both}, {4086,B}, {4096,Clear}}},
    {8, 4264, 0, 0, {{4202,A}, {4213,Both}, {4253,B}, {4261,Clear}}},
    {9, 4695, 0, 0, {{4609,A}, {4632,Both}, {4678,B}, {4698,Clear}}},
    {10, 4923, 0, 0, {{4849,A}, {4861,Both}, {4916,B}, {4921,Clear}}},
    {11, 5661, 0, 0, {{5549,A}, {5570,Both}, {5645,B}, {5659,Clear}}},
    {12, 6105, 0, 0, {{6019,A}, {6034,Both}, {6093,B}, {6101,Clear}}},
    {13, 6663, 0, 0, {{6542,A}, {6561,Both}, {6644,B}, {6658,Clear}}},
    {14, 6858, 0, 0, {{6762,A}, {6774,Both}, {6841,B}, {6859,Clear}}},
    {15, 7326, 0, 0, {{7194,A}, {7208,Both}, {7312,B}, {7324,Clear}}},
    {16, 7660, 0, 0, {{7543,A}, {7561,Both}, {7638,B}, {7660,Clear}}},
    {17, 8006, 0, 0, {{7891,A}, {7897,Clear}, {7898,A}, {7916,Both}, {7986,B}, {7987,Both}, {7988,B}, {8003,Clear}}},
    {18, 8391, 0, 0, {{8301,A}, {8314,Both}, {8378,B}, {8388,Clear}}},
    {19, 8779, 0, 0, {{8680,A}, {8692,Both}, {8764,B}, {8775,Clear}}},
};

// Treat display changes as hypothetical pin changes. Use both real
// input filters and both real policies. No attempt to model dashboard,
// MQTT, task jitter, camera latency or the count/storage path here.
constexpr unsigned debounce=50, minimum=100;
constexpr unsigned ms(unsigned frame) { return (frame*1000U+15U)/30U; }

struct Replay {
    traffic::CarPins pins;
    traffic::CarDetector car;
    traffic::BeamTimeline timeline;
    traffic::PassagePolicy gate;
    unsigned now=0, carCount=0, gateCount=0;
    Levels raw=Clear;
    const char* carReason="NO_START";

    auto gateSink(unsigned wait) {
        return [this,wait](uint32_t at, bool a, bool b) {
            gate.update(a,b,at,minimum,wait);
            if(gate.finished && gate.accepted) ++gateCount;
        };
    }
    void advance(unsigned until, unsigned wait) {
        auto sample=gateSink(wait);
        if(!now) timeline.edge(0,false,false,debounce,sample);
        while(now<until) {
            pins.read(raw&A,raw&B,now,debounce);
            car.update(pins.a,pins.b,now,minimum,wait);
            if(car.finished) {
                carReason=car.reason;
                if(car.accepted) ++carCount;
            }
            timeline.finish(now,debounce,sample);
            ++now;
        }
    }
    void edge(Edge change, unsigned wait) {
        advance(ms(change.frame),wait);
        raw=change.levels;
        timeline.edge(now,raw&A,raw&B,debounce,gateSink(wait));
    }
};

void run(const char* clip, const std::vector<Window>& windows, unsigned wait) {
    Replay r;
    unsigned shown=0, red=0;
    unsigned previousEnd=0;
    for(const auto& w:windows) {
        // Validate fixture order and spacing before running the models.
        assert(w.before==windows.front().before+shown);
        assert(w.changes.front().frame>previousEnd);
        assert(w.changes.back().levels==Clear);
        previousEnd=w.changes.back().frame;
        if(w.redStart) {
            assert(w.redStart>=w.changes.front().frame && w.redStart<w.redEnd);
            ++red;
        }
        const auto priorCar=r.carCount, priorGate=r.gateCount;
        r.carReason="NO_START";
        for(auto e:w.changes) {
            assert(ms(e.frame)>=r.now);
            r.edge(e,wait);
        }
        r.advance(ms(w.changes.back().frame)+250,wait);
        const unsigned delta=w.increment ? 1U : 0U;
        shown+=delta;
        if(!delta || w.changes.size()!=4 ||
           r.carCount-priorCar!=delta || r.gateCount-priorGate!=delta) {
            std::printf("%-11s %3u %8.2f %5u %4u %5u  %s\n",clip,w.before,
                        w.changes.front().frame/30.0,delta,
                        r.carCount-priorCar,r.gateCount-priorGate,r.carReason);
        }
    }
    std::printf("%-11s  %2zu complete windows, shown %u, Car %u, Gate %u",
                clip,windows.size(),shown,r.carCount,r.gateCount);
    if(red) std::printf(", red intervals %u",red);
    std::puts("");
}

// The recording cannot tell a split B pulse from two vehicles on its own.
// Give the synthetic cases explicit ground truth and keep them separate
// from the screen observations. Times are milliseconds, end exclusive.
struct Pulse {
    unsigned from, until;
    bool high(unsigned t) const { return from<=t && t<until; }
};

bool checkCarControls() {
    struct Case {
        const char* name;
        Pulse a1, a2, b1, b2;
        unsigned expected;
    };
    const Case cases[] = {
        {"B first", {900,3150}, {}, {500,2900}, {}, 0},
        {"one vehicle, held A and split B", {500,5500}, {}, {900,2100}, {2700,4600}, 1},
        {"A short by 1 ms", {500,1449}, {}, {900,2100}, {}, 0},
        {"A exactly 950 ms", {500,1450}, {}, {900,2100}, {}, 1},
        {"two distinct A and B cycles", {500,1800}, {2350,4000}, {900,2100}, {2700,4600}, 2},
    };
    bool passed=true;
    std::puts("\nSynthetic Car controls at 950 ms (independent of screen totals)");
    for(const auto& c:cases) {
        traffic::CarPins pins;
        traffic::CarDetector car;
        unsigned count=0;
        for(unsigned t=0;t<6100;++t) {
            pins.read(c.a1.high(t)||c.a2.high(t),c.b1.high(t)||c.b2.high(t),t,debounce);
            car.update(pins.a,pins.b,t,minimum,950);
            if(car.finished && car.accepted) ++count;
        }
        std::printf("%-34s expected %u, got %u\n",c.name,c.expected,count);
        if(count!=c.expected) passed=false;
    }
    return passed;
}
} // namespace

int main() {
    // Same hold on both sides to isolate differences in the algorithms.
    // The December 16 Car detector requires a continuous interval.
    for(unsigned wait : {950U,500U,100U}) {
        std::printf("\nSimulated delay %u ms\n",wait);
        std::puts("source      pre   offset shown  Car  Gate  last Car result (simulation)");
        run("early-Car",earlyCar,wait);
        run("later-Car",laterCar,wait);
        run("later-Gate",laterGate,wait);
    }
    return checkCarControls() ? 0 : 1;
}
