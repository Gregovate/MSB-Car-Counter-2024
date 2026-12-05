#pragma once
#include <stdint.h>
#include <string.h>
namespace traffic {
// Pure sampled-beam policy. Durations use debounced levels and wrap-safe millis.
// A transaction stays locked until both beams clear; alarms never expire a car.
struct PassagePolicy {
    bool armed=false,active=false,started=false,finished=false,accepted=false;
    bool qualified=false,completed=false;
    // Remember a valid A-only approach for one short clear gap. A new A
    // starts independently; a lone B still needs A to return during B to count.
    static constexpr uint32_t approachGapMs = 100;
    bool recentApproach=false, resumedApproach=false;
    uint32_t approachClearedAt=0;
    bool a=false,b=false,sawB=false,overlap=false;
    uint32_t start=0,last=0,aMs=0,bMs=0,overlapMs=0,overlapRun=0,maxOverlap=0,followMs=0;
    uint32_t beamMinimum=100,detectDelay=500;
    const char* reason="IDLE";
    const char* order="NONE";
    void update(bool nextA,bool nextB,uint32_t now,uint32_t beamMin,uint32_t detectMin) {
        started=finished=false;
        if(!armed) {if(!nextA && !nextB) armed=true;return;}
        if(recentApproach && now-approachClearedAt>approachGapMs) recentApproach=false;
        if(!active) {
            if(!nextA && !nextB) return;
            resumedApproach=recentApproach && nextB && !nextA;
            recentApproach=false;
            active=started=true;accepted=qualified=completed=false;
            // Keep the original A clock across a recognized clear gap. Beam
            // duration accounting below starts at this fragment's first sample.
            last=now;
            if (!resumedApproach) {
                start=now;
                beamMinimum=beamMin;
                detectDelay=detectMin;
            }
            a=nextA;b=nextB;sawB=nextB;overlap=nextA && nextB;
            aMs=bMs=overlapMs=overlapRun=maxOverlap=followMs=0;
            if (resumedApproach) followMs=now-start;
            order=nextA && !nextB ? "A_THEN_B" : nextB && !nextA ? "B_FIRST":"SIMULTANEOUS";
            reason=nextA && !nextB ? "PENDING" : nextB && !nextA ? "REVERSE_B_FIRST":"AMBIGUOUS_START";
            if(resumedApproach) {
                order="A_GAP_THEN_B";
                reason="PENDING";
            }
            return;
        }
        // B-clear decides once; BOTH-clear is required only for rearming.
        if(completed) {a=nextA;b=nextB;if(!a && !b) active=false;return;}
        uint32_t elapsed=now-last;last=now;
        if(a) aMs+=elapsed;
        if(b) bMs+=elapsed;
        if(a && b) {overlapMs+=elapsed;overlapRun+=elapsed;if(overlapRun>maxOverlap) maxOverlap=overlapRun;}
        else overlapRun=0;
        if(strcmp(reason,"PENDING")==0) {
            // Keep the first A-to-B measurement across interruptions of B.
            if (!sawB && nextB) {
                sawB = true;
                followMs = now - start;
                overlap = nextA;
            }
            if (!nextA && !nextB && !sawB) {
                reason="A_ONLY";
                recentApproach=aMs>=beamMinimum;
                approachClearedAt=now;
            }
        }
        bool bCleared=b && !nextB;
        // 2025 FIRST_BEAM_HIGH: while B is blocked, both limits use
        // elapsed time since the initial A trip. A may already be clear.
        // In a delayed replay the deadline can fall between two samples.
        // At the exact B-clear timestamp the new B level is already low.
        const uint32_t age=now-start;
        const uint32_t delay=beamMinimum>detectDelay ? beamMinimum : detectDelay;
        // After a clear gap, require A to be seen again with B to distinguish
        // a split car from two isolated beam trips. No second hold timer.
        const bool forwardEvidence = !resumedApproach || maxOverlap>0 || (nextA && nextB);
        if (strcmp(reason,"PENDING")==0 && sawB && forwardEvidence &&
            ((nextB && age>=delay) || (bCleared && age>delay))) qualified=true;
        a=nextA;b=nextB;
        // In the 2025 FIRST_BEAM_HIGH state, an early B clear with A
        // still blocked keeps the original timer running for the next B rise.
        if ((a || b) && !(qualified && bCleared)) return;
        completed=finished=true;
        if(!a && !b) active=false;
        if(strcmp(reason,"PENDING")!=0) return;
        if(resumedApproach && !qualified && !maxOverlap) reason="GAP_WITHOUT_OVERLAP";
        else if(!qualified) reason="B_CLEAR_BEFORE_A_DELAY";
        else {reason="ACCEPTED_FORWARD";accepted=true;}
    }
};
}
