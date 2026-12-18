#pragma once
#include <stdint.h>

#include "PassagePolicy.h"

namespace traffic {
// Gate owns every acceptance rule. Only translate its result for the Car
// display, alarm and diagnostic fields. No lamp state enters update().
struct CarDetector : PassagePolicy {
    enum Phase : uint8_t { Waiting, FirstHigh, BothHigh, Detected };
    Phase phase=Waiting;
    bool slowPoll=false,rawA=false,rawB=false;
    uint32_t aSince=0,bSince=0,bGapMs=0,lastRelease=0;
    bool haveRelease=false;
    bool active() const {return PassagePolicy::active;}
    bool blocked(uint32_t now,unsigned timeout) const {
        return (active() && qualified && now-start>=timeout) ||
               (rawA && now-aSince>=timeout) || (rawB && now-bSince>=timeout);
    }
    void update(bool first,bool second,uint32_t now,unsigned minimum,unsigned wait) {
        if(first && !rawA)aSince=now;
        if(second && !rawB){
            bSince=now;
            bGapMs=haveRelease ? now-lastRelease : 0;
        }
        if(!second && rawB){lastRelease=now;haveRelease=true;}
        rawA=first;rawB=second;
        PassagePolicy::update(first,second,now,minimum,wait);
        phase=finished && accepted ? Detected : !active() ? Waiting :
              qualified ? BothHigh : FirstHigh;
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

// The shared captured timeline supplies Car qualification and Gate input.
// Raw MQTT reporting has its own cursor and never controls acceptance.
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
