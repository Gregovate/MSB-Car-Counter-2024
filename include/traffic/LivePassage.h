#pragma once
#include <stdint.h>

namespace traffic {
// One count needs A-first direction, its own continuous A hold and a
// distinct B cycle. Only the pin task decides. The foreground mirrors
// transitions for accounting without resampling GPIO or retiming a vehicle.
struct CarDetector {
    enum Phase : uint8_t { Waiting, FirstHigh, BothHigh, Detected };
    Phase phase=Waiting;
    bool a=false,b=false,started=false,finished=false,accepted=false,qualified=false;
    bool sawB=false;
    uint32_t start=0,last=0,followMs=0,aMs=0,bMs=0,overlapMs=0,maxOverlap=0,overlapRun=0;
    uint32_t aSince=0,bSince=0;
    // A split approach can leave BOTH beams clear just before B. Preserve
    // direction only, never any milliseconds of the interrupted hold.
    // Dec 16 screen gaps were 67 and 200 ms, with A back by 1200 ms.
    static constexpr uint32_t maxClearToBMs=250, maxClearToAMs=1250;
    bool recentA=false,fromQueue=false,resumed=false;
    bool slowPoll=false; // Diagnostics only. Never used to grant a count.
    uint32_t aClearedAt=0,holdStart=0;
    // A brief clear/rebreak on B can split a single vehicle even when A
    // also flickered. Measure separation from the actual qualified release,
    // before the display/accounting scan. Never delay that first count.
    // Independent of the configurable A hold. This is a separation
    // boundary for a second B cycle, not a delay on the first release.
    static constexpr uint32_t minBClearMs=100;
    bool checkBGap=false,splitB=false;
    uint32_t releasedAt=0,bGapMs=0;
    // X can still occupy B after A clears and then rises for Y.
    // Keep Y's own clock without changing X's qualification or lamp.
    bool secondA=false;
    uint32_t secondAt=0;
    unsigned secondWait=0,secondMinimum=0;
    unsigned beamMinimum=100,detectDelay=950;
    const char* reason="IDLE";
    const char* order="NONE";

    bool active() const {return phase!=Waiting;}
    // A consumed HIGH can remain stuck indefinitely without a new approach.
    bool blocked(uint32_t now,unsigned timeout) const {
        return (active() && now-start>=timeout) ||
               (a && now-aSince>=timeout) || (b && now-bSince>=timeout);
    }

    bool briefReturn(bool second,uint32_t now) const {
        return second && !b && checkBGap && now-releasedAt<minBClearMs;
    }

    void update(bool first,bool second,uint32_t now,unsigned minimum,unsigned wait) {
        Phase next=phase;
        switch(phase){
        case Waiting:
            // A held across a count is spent. A queued rise belongs to the
            // following vehicle, which still needs a distinct B interruption.
            if(first && !second && (!a || secondA)) next=FirstHigh;
            // B must already have risen by itself after a real A-only
            // approach. No initial B-first or simultaneous start qualifies.
            else if(recentA && first && !a && second && b &&
                    bSince-aClearedAt<=maxClearToBMs && now-aClearedAt<=maxClearToAMs)
                next=FirstHigh;
            break;
        case FirstHigh: {
            // The interval ending on this scan belongs to the PREVIOUS
            // levels. A falling at exactly the limit is sufficient if B
            // was already high. No time with A clear can qualify a passage.
            const bool originalA=a && !secondA;
            if(briefReturn(second,now)) next=Waiting;
            else if(second && originalA && (first || b) &&
                    now-holdStart>=beamMinimum && now-holdStart>=detectDelay) next=BothHigh;
            // Keep a failed X until B releases so a real second A rise can
            // queue Y. An early B pulse alone cannot consume a sustained A.
            else if(!second && (!first || !originalA)) next=Waiting;
            break;
        }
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
        // A release of the intervening B cancels recovery. Neither an
        // unrelated later B nor a B split immediately after a count can
        // use the old direction. Also expire the record while idle.
        if(recentA && (first || now-aClearedAt>maxClearToAMs || (b && !second) ||
            (second && !b && (now-aClearedAt>maxClearToBMs || briefReturn(second,now)))))
            recentA=false;
        if(active()){
            if(a && !secondA) aMs+=dt;
            if(b) bMs+=dt;
            if(a && b && !secondA){
                overlapMs+=dt;
                overlapRun+=dt;
                if(overlapRun>maxOverlap) maxOverlap=overlapRun;
            } else overlapRun=0;
        }
        if(first && !a) aSince=now;
        if(second && !b) {
            bSince=now;
            if(phase==FirstHigh && !sawB) {
                splitB=briefReturn(second,now);
                bGapMs=checkBGap ? now-releasedAt : 0;
            }
            checkBGap=false;
        }
        if(phase==BothHigh && next==Detected) {
            releasedAt=now;
            checkBGap=true;
        }
        if(!first) secondA=false;
        const bool finishingX=phase==Detected || (b && (phase==FirstHigh || phase==BothHigh));
        if(first && !a && finishingX){
            // A has gone LOW and HIGH again. Preserve the second trip
            // even on the exact scan that releases B or counts X.
            secondA=true;
            secondAt=now;
            secondWait=wait;
            secondMinimum=minimum;
        }
        a=first;b=second;
        if(phase==Waiting && next==FirstHigh){
            // Mirror the live decision even if the foreground drains later.
            // Recovery preserves the original settings and A-to-B times
            // for the log. Only the NEW A interval can turn the arch red.
            resumed=second;
            fromQueue=secondA;
            recentA=false;
            if(!resumed){
                start=secondA ? secondAt : now;
                beamMinimum=secondA ? secondMinimum : minimum;
                detectDelay=secondA ? secondWait : wait;
            }
            holdStart=resumed ? now : start;
            aMs=now-holdStart;
            followMs=resumed ? bSince-start : 0;
            bMs=resumed ? now-bSince : 0;
            overlapMs=maxOverlap=overlapRun=0;
            started=true;sawB=resumed;splitB=false;bGapMs=0;
            order=resumed ? "A_GAP_THEN_B" : secondA ? "A_RETRIGGER_THEN_B" : "A_THEN_B";
            secondA=false;
            reason="PENDING";
        }
        if(phase==FirstHigh && second){
            if(!sawB){followMs=now-start;sawB=true;}
        }
        if(phase!=Waiting && next==Waiting){
            finished=true;
            accepted=phase==Detected;
            if(accepted) reason="ACCEPTED_FORWARD";
            else if(splitB) reason="B_REBREAK_TOO_SOON";
            else if(!sawB) {
                reason="A_ONLY";
                // A queued behind an earlier car is not a new approach
                // through a clear lane. Never let it authorize a reverse B.
                recentA=!fromQueue && !first && !second && aMs>=beamMinimum;
                aClearedAt=now;
            }
            else if(now-holdStart<detectDelay) reason="B_CLEAR_BEFORE_A_DELAY";
            else if(aMs<detectDelay || aMs<beamMinimum) reason="A_CLEAR_BEFORE_DELAY";
            else reason="NO_B_AT_QUALIFICATION";
        }
        phase=next;
        qualified=phase==BothHigh || phase==Detected;
    }
};

// Measure debounce from the first observation of a changed level. Time
// spent off the CPU before that sample is not evidence of a stable input.
struct CarPins {
    bool a=false,b=false,pendingA=false,pendingB=false;
    uint32_t sinceA=0,sinceB=0;
    static void sample(bool raw,bool& stable,bool& pending,uint32_t& since,
                       uint32_t now,unsigned debounce){
        if(raw==stable){pending=false;return;}
        if(!pending){pending=true;since=now;}
        if(now-since>=debounce){stable=raw;pending=false;}
    }
    void read(bool first,bool second,uint32_t now,unsigned debounce){
        sample(first,a,pendingA,sinceA,now,debounce);
        sample(second,b,pendingB,sinceB,now,debounce);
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
