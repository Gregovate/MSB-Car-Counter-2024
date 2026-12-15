#pragma once
#include <stdint.h>

namespace traffic {
// Car level detector based on 5a01aec, src/main.cpp, detectCar(). One call is one
// loop iteration. No remembered owner of A, direction veto or rearm delay.
// Keep publishing, file I/O and OLED work out of the decision itself.
struct CarDetector {
    enum Phase : uint8_t { Waiting, FirstHigh, BothHigh, Detected };
    Phase phase=Waiting;
    bool a=false,b=false,started=false,finished=false,accepted=false,qualified=false;
    bool sawB=false;
    uint32_t start=0,last=0,followMs=0,aMs=0,bMs=0,overlapMs=0,maxOverlap=0,overlapRun=0;
    uint32_t bSince=0;
    // X can still occupy B after A clears and then rises for Y.
    // Keep Y's own clock without changing X's qualification or lamp.
    bool secondA=false;
    uint32_t secondAt=0;
    unsigned secondWait=0;
    unsigned beamMinimum=100,detectDelay=950;
    const char* reason="IDLE";
    const char* order="NONE";

    bool active() const {return phase!=Waiting;}
    // A lone blocked B still needs its stuck-beam alarm. This clock is
    // diagnostic only and never enters the qualification decision.
    bool blocked(uint32_t now,unsigned timeout) const {
        return active() ? now-start>=timeout : b && now-bSince>=timeout;
    }
    // The archived loop sampled the current levels even in CAR_DETECTED.
    // The following WAITING_FOR_CAR iteration tests A again, including HIGH.
    void update(bool first,bool second,uint32_t now,unsigned minimum,unsigned wait) {
        Phase next=phase;
        switch(phase){
        case Waiting:
            if(first) next=FirstHigh;
            break;
        case FirstHigh:
            // The two comparisons use elapsed time from A. There is
            // no second timer on B and no required overlap duration.
            if(second){
                if(now-start>=beamMinimum && now-start>=detectDelay) next=BothHigh;
            } else if(!first || (b && (secondA || !a))) {
                // If X left too early, never credit its elapsed time to Y.
                next=Waiting;
            }
            break;
        case BothHigh:
            if(!second) next=Detected;
            break;
        case Detected:
            next=Waiting;
            break;
        }
        observe(first,second,now,minimum,wait,next);
    }

    // Record levels and clocks for this phase. There is a single decision above,
    // regardless of when storage or MQTT get to process its result.
    void observe(bool first,bool second,uint32_t now,unsigned minimum,unsigned wait,Phase next) {
        started=finished=accepted=false;
        const uint32_t dt=now-last;
        last=now;
        if(active()){
            if(a && !secondA) aMs+=dt;
            if(b) bMs+=dt;
            if(a && b && !secondA){
                overlapMs+=dt;
                overlapRun+=dt;
                if(overlapRun>maxOverlap) maxOverlap=overlapRun;
            } else overlapRun=0;
        }
        if(second && !b) bSince=now;
        if(!first) secondA=false;
        const bool finishingX=phase==Detected || (b && (phase==FirstHigh || phase==BothHigh));
        if(first && !a && finishingX){
            // A has gone LOW and HIGH again. Preserve the second trip
            // even on the exact scan that releases B or counts X.
            secondA=true;
            secondAt=now;
            secondWait=wait;
        }
        a=first;b=second;
        if(phase==Waiting && next==FirstHigh){
            // A real second trip keeps its time. If no A gap was sampled,
            // use the original 2025 HIGH-level test and start a fresh timer.
            start=secondA ? secondAt : now;
            beamMinimum=minimum;
            detectDelay=secondA ? secondWait : wait;
            aMs=now-start;
            followMs=bMs=overlapMs=maxOverlap=overlapRun=0;
            started=true;sawB=false;
            order=secondA ? "A_RETRIGGER_THEN_B" : second ? "A_WITH_B" : "A_THEN_B";
            secondA=false;
            reason="PENDING";
        }
        if(phase==FirstHigh && second){
            if(!sawB){followMs=now-start;sawB=true;}
        }
        if(phase!=Waiting && next==Waiting){
            finished=true;
            accepted=phase==Detected;
            reason=accepted?"ACCEPTED_FORWARD":sawB?"B_CLEAR_BEFORE_A_DELAY":"A_ONLY";
        }
        phase=next;
        qualified=phase==BothHigh || phase==Detected;
    }
};

// Preserve the original last-matching-sample debounce per input. These
// values belong to the polling task alone, never to an interrupt callback.
struct CarPins {
    bool a=false,b=false;
    uint32_t lastA=0,lastB=0;
    static void sample(bool raw,bool& stable,uint32_t& last,uint32_t now,unsigned debounce){
        if(raw==stable) last=now;
        else if(now-last>debounce){stable=raw;last=now;}
    }
    void read(bool first,bool second,uint32_t now,unsigned debounce){
        sample(first,a,lastA,now,debounce);
        sample(second,b,lastB,now,debounce);
    }
};
}

// Only the Car loop polls the pins for qualification. The ISR is an
// independent observer for raw MQTT reporting and capture diagnostics.
bool livePassagesEnabled();
bool livePassageStartFailed();
unsigned long liveCountWindowMs();
void startLivePassages(const traffic::CarDetector& current,const traffic::CarPins& pins);
void drainLivePassages();
void publishCurrentBeamLevels(bool force);
void resetLivePassageAfterLoss();
void resetAccountingPassageAfterLoss();
void consumeLiveSample(uint32_t now,bool a,bool b,const traffic::CarDetector& decision);
void syncLiveDetectorSettings(unsigned waitMs,unsigned alarmMs);
void settleLiveDisplay();
int liveDisplayCount(int saved);
void setLiveIdleOwnership(bool occupied);
void lockCounterDisplay();
void unlockCounterDisplay();
struct CounterDisplayLock {
    CounterDisplayLock(){lockCounterDisplay();}
    ~CounterDisplayLock(){unlockCounterDisplay();}
};
