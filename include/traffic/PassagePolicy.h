#pragma once
#include <stdint.h>
#include <string.h>
namespace traffic {
// Pure sampled-beam policy. Durations use debounced levels and wrap-safe millis.
// Require a known clear lane at boot or after loss. During normal operation
// a qualified B release completes the car even when A is already occupied.
struct PassagePolicy {
    bool armed=false,active=false,started=false,finished=false,accepted=false;
    bool qualified=false,completed=false;
    // A may clear and rise again while B still belongs to the lead car.
    // Keep the following vehicle's own start and settings until B is free.
    bool fromQueuedA=false,queuedA=false;
    uint32_t nextStart=0,nextMinimum=0,nextDelay=0;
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
    // A second timer belongs to Y. X can finish while Y waits at A.
    bool rearmOnA() const {return completed && queuedA;}

    void begin(bool first,bool second,uint32_t at,uint32_t beamMin,uint32_t detectMin,bool queued) {
        fromQueuedA=queued;
        queuedA=false;
        resumedApproach=recentApproach && second && !first;
        recentApproach=false;
        active=started=true;accepted=qualified=completed=false;
        last=at;
        if(!resumedApproach) {
            start=at;
            beamMinimum=beamMin;
            detectDelay=detectMin;
        }
        a=first;b=second;sawB=second;overlap=first && second;
        aMs=bMs=overlapMs=overlapRun=maxOverlap=0;
        followMs=resumedApproach ? at-start : 0;
        order=queued ? "A_RETRIGGER_THEN_B" : first && !second ? "A_THEN_B" :
              resumedApproach ? "A_GAP_THEN_B" : !first ? "B_FIRST" : "SIMULTANEOUS";
        reason=(first && !second) || resumedApproach ? "PENDING" :
               !first ? "REVERSE_B_FIRST" : "AMBIGUOUS_START";
    }
    void update(bool nextA,bool nextB,uint32_t now,uint32_t beamMin,uint32_t detectMin) {
        started=finished=false;
        if(!armed) {if(!nextA && !nextB) armed=true;return;}
        if(recentApproach && now-approachClearedAt>approachGapMs) recentApproach=false;
        if(rearmOnA()) {
            // The first result is consumed before the next sample. Restore
            // the second A clock even if the delayed reader now sees B high.
            begin(true,false,nextStart,nextMinimum,nextDelay,true);
        } else if(!active) {
            if(!nextA && !nextB) {a=b=false;return;}
            // A continuing level after a counted release is the same
            // activation. Watch for a stuck input, never spend it twice.
            const bool stillOccupied=completed && accepted && a;
            begin(nextA,nextB,now,beamMin,detectMin,false);
            if(stillOccupied && nextA) {
                reason="A_ALREADY_USED";
                order="A_HELD";
            }
            return;
        }
        uint32_t elapsed=now-last;last=now;
        if(a && !queuedA) aMs+=elapsed;
        if(b) bMs+=elapsed;
        if(a && b && !queuedA) {overlapMs+=elapsed;overlapRun+=elapsed;if(overlapRun>maxOverlap) maxOverlap=overlapRun;}
        else overlapRun=0;
        const bool forward=!strcmp(reason,"PENDING");
        if(forward) {
            // Keep the first A-to-B measurement across interruptions of B.
            if (!sawB && nextB) {
                sawB = true;
                followMs = now - start;
                overlap = nextA;
            }
            if (!nextA && !nextB && !sawB) {
                reason="A_ONLY";
                // A trailing A release alone ends the handoff. Never carry
                // that remainder into a B-first crossing across a clear lane.
                recentApproach=!fromQueuedA && aMs>=beamMinimum;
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
        if (forward && sawB && forwardEvidence &&
            ((nextB && age>=delay) || (bCleared && age>delay))) qualified=true;
        // B still belongs to the lead vehicle here. Only a distinct A
        // transition can prepare a follower. Include the case where A
        // rises on the same debounced tick that the first B clears. When
        // resuming a split approach, the first return of A belongs to X.
        // A repeat B pulse from a used A cannot count. If A later clears
        // and rises during that pulse, keep the fresh start for the next B.
        const bool canQueue=forward ? (!resumedApproach || maxOverlap>0) : !strcmp(reason,"A_ALREADY_USED");
        if(b && !a && nextA && canQueue) {
            queuedA=true;
            nextStart=now;
            nextMinimum=beamMin;
            nextDelay=detectMin;
        }
        if(!nextA) queuedA=false;
        a=nextA;b=nextB;
        // An early B clear with the original A still blocked keeps its
        // timer. With a fresh A, finish X on its own merits. Y cannot
        // inherit X's elapsed time or use X's B to qualify.
        if ((a || b) && !(bCleared && (qualified || queuedA))) return;
        completed=finished=true;
        active=false;
        if(!forward) return;
        if(resumedApproach && !qualified && !maxOverlap) reason="GAP_WITHOUT_OVERLAP";
        else if(!qualified) reason="B_CLEAR_BEFORE_A_DELAY";
        else {reason="ACCEPTED_FORWARD";accepted=true;}
    }
};
}
