#pragma once
#include <stdint.h>
// GPIO interrupts and direct readbacks share one ordered input history.
// BeamTimeline applies the same debounce to both sources for each reader.
using BeamSampleSink=void(*)(uint32_t,bool,bool);
void startPresentationReader(unsigned wait);
void captureWaitSetting(unsigned wait);
unsigned capturedWaitSetting(bool liveReader);
void servicePresentationCapture(uint32_t debounceMs,BeamSampleSink sink);
void initializeBeamCapture(int aPin,int bPin);
void serviceBeamCapture(uint32_t debounceMs,BeamSampleSink sink);
uint32_t beamCaptureDropped();
uint32_t beamCaptureMaxGapMs();
void publishBeamCaptureHealth();

// Foreground telemetry has its own read position in the capture ring. A and B
// occupy bits 0 and 1. Timestamps are microseconds since boot, before debounce.
struct RawBeamSample {
    uint64_t us;
    uint32_t levels;
    uint32_t skippedSlots;
    const char* source;
};
bool nextRawBeamSample(RawBeamSample& sample, bool newSession);
void resetBeamDetectorAfterLoss();
void setCountEventMillis(uint32_t eventMs);
void clearCountEventTime();
DateTime countEventTime();
bool countEventClockValid();

const char* beamCaptureHealth();

bool recordingBeamsQuiet();
bool recordingDecisionsIdle();
