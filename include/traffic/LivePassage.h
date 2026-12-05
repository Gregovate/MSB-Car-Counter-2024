#pragma once
#include "PassagePolicy.h"

// The live task owns physical feedback. The Arduino loop replays the same raw
// edges using their capture times for dated accounting, MQTT, alarms and SD.
bool livePassagesEnabled();
bool livePassageStartFailed();
unsigned long liveCountWindowMs();
void startLivePassages(const traffic::PassagePolicy& current);
void drainLivePassages();
void publishCurrentBeamLevels(bool force);
void resetLivePassageAfterLoss();
void resetAccountingPassageAfterLoss();
void consumeLiveSample(uint32_t now,bool a,bool b,const traffic::PassagePolicy& decision);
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
