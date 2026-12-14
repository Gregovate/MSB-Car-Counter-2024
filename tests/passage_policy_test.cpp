#include "traffic/PassagePolicy.h"
#include <cassert>
#include <cstring>
#include <iostream>
using traffic::PassagePolicy;
void update(PassagePolicy& p,bool a,bool b,uint32_t t){p.update(a,b,t,100,500);}
void forward(PassagePolicy& p,uint32_t t) {
 update(p,false,false,t);update(p,true,false,t+100);
 update(p,true,true,t+300);update(p,false,true,t+1000);update(p,false,false,t+1200);
 assert(p.finished && p.accepted && p.aMs==900 && p.bMs==900 && p.maxOverlap==700);
}
int main(){
 PassagePolicy p;forward(p,0);forward(p,6000); // six-second arrivals, no cooldown
 for(int i=0;i<2;++i){uint32_t t=12000+i*6000;
  update(p,false,true,t);update(p,true,true,t+200);update(p,true,false,t+1000);
  update(p,false,false,t+1300);assert(p.finished && !p.accepted);
  assert(!strcmp(p.reason,"REVERSE_B_FIRST"));
 }
 forward(p,24000);
 // One and two non-overlapping walkers never create one combined vehicle.
 for(int i=0;i<2;++i){uint32_t t=30000+i*2000;
  update(p,true,false,t);update(p,false,false,t+200);assert(!p.accepted);
  update(p,false,true,t+500);update(p,false,false,t+700);assert(!p.accepted);
 }
 // Compare the 2025 predicate at every millisecond with sparse edge replay.
 // A starts at 0. An A-clear/B-rise handoff on the same tick is forward.
 for(uint32_t wait : {50U,500U,950U}) {
  for(uint32_t rise : {50U,100U,300U,499U,500U,700U,950U}) {
   for(uint32_t hold : {50U,99U,100U,199U,200U,201U,499U,500U}) {
    for(uint32_t overlapTime : {0U,30U,600U}) {
     PassagePolicy q;q.update(false,false,0,100,wait);q.update(true,false,10,100,wait);
     q.update(overlapTime>0,true,10+rise,100,wait);
     if(overlapTime && overlapTime<hold) q.update(false,true,10+rise+overlapTime,100,wait);
     q.update(overlapTime>hold,false,10+rise+hold,100,wait);
     bool expected=false;
     for(uint32_t age=rise;age<rise+hold;++age)
      if(age>=100 && age>=wait) expected=true;
     // With A still occupied, an early B clear keeps the attempt pending.
     if (!expected && overlapTime > hold) {
      assert(q.active && !q.finished && !q.qualified);
      q.update(false,false,11+rise+hold,100,wait);
     }
     assert(q.finished && q.accepted==expected);
    }
   }
  }
 }
 // Multiple short B pulses may precede qualification. A held alone
 // across the deadline does not qualify; B rising later does.
 PassagePolicy pulses;
 auto pulse = [&](bool a, bool b, uint32_t t){ update(pulses,a,b,t); };
 pulse(false,false,0);pulse(true,false,10);
 pulse(true,true,110);pulse(true,false,220);
 pulse(true,true,320);pulse(true,false,510);
 pulse(true,false,610);
 assert(!pulses.qualified && !pulses.finished && pulses.active);
 pulse(true,true,710);pulse(true,false,810);
 assert(pulses.finished && pulses.accepted && pulses.followMs==100);
 pulse(true,true,910);pulse(false,false,1010);
 assert(pulses.finished && !pulses.accepted && !pulses.fromQueuedA);
 assert(!strcmp(pulses.reason,"A_ALREADY_USED"));
 // Clearing both before qualification separates the next B-first passage.
 pulse(true,false,2010);pulse(true,true,2210);pulse(true,false,2310);
 pulse(false,false,2410);assert(pulses.finished && !pulses.accepted);
 pulse(false,true,2610);pulse(false,false,3810);
 assert(pulses.finished && !pulses.accepted);
 // Hold longer than alarm timeout: still pending, then one final acceptance.
 update(p,true,false,60000);update(p,true,true,60200);update(p,true,true,180000);
 assert(p.active && !p.finished);update(p,false,true,180100);update(p,false,false,180300);
 assert(p.finished && p.accepted);update(p,false,false,180400);assert(!p.finished);
 update(p,true,true,190000);update(p,false,false,191000);assert(!p.accepted);
 // Forward vehicle at 17:33:44 holds for 582 s; A may clear/rebreak
 // while B remains occupied. Qualification and the one eventual count survive.
 PassagePolicy truck;update(truck,false,false,0);update(truck,true,false,100);
 update(truck,true,true,400);update(truck,true,true,1200);
 update(truck,false,true,60000);update(truck,true,true,120000);
 update(truck,true,true,582000);assert(truck.active && truck.qualified && !truck.finished);
 update(truck,false,true,582100);update(truck,false,false,582200);
 assert(truck.finished && truck.accepted);update(truck,false,false,582300);assert(!truck.finished);
 // Repeated close arrivals with 100 ms both-clear intervals: no cooldown.
 PassagePolicy queue;
 for(unsigned i=0;i<100;++i) forward(queue,i*1300U);
 // A re-breaks before the first B release. B can break again before
 // the next service call. No simultaneous all-clear is required.
 for(uint32_t base : {0U,0xfffffa00U}) {
  PassagePolicy pair;
  auto sample=[&](uint32_t dt,bool a,bool b,unsigned delay=500){
   pair.update(a,b,base+dt,100,delay);
  };
  sample(0,0,0);sample(100,1,0);sample(350,1,1);sample(1000,0,1);
  sample(1200,1,1);sample(1300,1,0,950);
  assert(pair.finished && pair.accepted && pair.rearmOnA());
  // Settings changed at B release. Y already started on A at 1200.
  sample(1400,1,1,950);
  assert(pair.started && pair.fromQueuedA && pair.start==base+1200 && !pair.qualified);
  assert(pair.followMs==200 && pair.detectDelay==500);
  sample(1699,1,1);assert(!pair.qualified);
  sample(1700,1,1);assert(pair.qualified);sample(1800,0,1);
  sample(1900,0,0);
  assert(pair.finished && pair.accepted && pair.aMs==600 && pair.bMs==500);
  sample(2000,0,0);assert(!pair.finished);
 }
 // Stopped traffic: every A except the first begins while the prior
 // vehicle still occupies B. No two-beam clear or idle tick until the end.
 for(unsigned delay : {500U,925U,950U}) {
  PassagePolicy line;
  unsigned count=0;
  auto level=[&](uint32_t t,bool a,bool b){
   line.update(a,b,t,100,delay);
   if(line.finished && line.accepted) ++count;
  };
  level(0,0,0);level(100,1,0);
  for(unsigned n=0;n<100;++n){
   unsigned t=100+n*2000;
   level(t+1200,1,1);
   assert(line.qualified && line.start==t && line.followMs==1200 && count==n);
   level(t+1650,0,1);
   if(n<99) level(t+2000,1,1);
   assert(line.qualified && count==n);
   level(t+3020,n<99,0);
   assert(count==n+1 && line.aMs==1650 && line.bMs==1820 && line.maxOverlap==450);
  }
  assert(!line.active && !line.rearmOnA());
 }
 // An early, unqualified X release cannot lend its timer to Y.
 PassagePolicy early;
 update(early,0,0,0);update(early,1,0,100);update(early,1,1,200);
 update(early,0,1,300);update(early,1,1,400);update(early,1,0,500);
 assert(early.finished && !early.accepted && early.rearmOnA());
 update(early,1,1,650);assert(!early.qualified && early.start==400);
 update(early,1,1,900);assert(early.qualified);
 update(early,0,0,1200);assert(early.finished && early.accepted);
 // A second B pulse cannot reuse X's A. A fresh start during the
 // rejected pulse is valid only for the B block after it.
 PassagePolicy used;
 update(used,0,0,0);update(used,1,0,100);update(used,1,1,700);
 update(used,1,0,1100);assert(used.accepted && !used.rearmOnA());
 update(used,1,1,1600);update(used,0,1,1700);update(used,1,1,1900);
 update(used,1,0,3200);assert(used.finished && !used.accepted && used.rearmOnA());
 update(used,1,1,3350);assert(used.qualified && used.start==1900);
 update(used,0,0,3600);assert(used.finished && used.accepted);
 // Startup with a blocked beam cannot count a partial event.
 PassagePolicy boot;update(boot,true,false,0);update(boot,true,true,1000);
 update(boot,false,false,2000);assert(!boot.finished);forward(boot,3000);
 // A alone, a short clear gap and B alone still do not qualify a walker.
 PassagePolicy walker;
 update(walker,false,false,0);update(walker,true,false,1);
 update(walker,false,false,472);update(walker,false,true,522);
 update(walker,false,false,1000);
 assert(walker.finished && !walker.accepted && !strcmp(walker.reason,"GAP_WITHOUT_OVERLAP"));
 // A resumed passage uses the original deadline, even across millis rollover.
 // B clears exactly at 500 ms: it was never blocked at or past the deadline.
 for(uint32_t base : {1U,0xffffff00U}) {
  for(uint32_t clearAge : {500U,501U}) {
   PassagePolicy boundary;
   update(boundary,false,false,base-1);update(boundary,true,false,base);
   update(boundary,false,false,base+380);update(boundary,false,true,base+410);
   update(boundary,true,true,base+425);update(boundary,false,false,base+clearAge);
   assert(boundary.finished && boundary.accepted==(clearAge>500));
  }
 }
 // Millis rollover and threshold boundary.
 PassagePolicy wrap;forward(wrap,0xfffffd00U);
 PassagePolicy edge;update(edge,false,false,0);update(edge,true,false,100);
 update(edge,true,true,200);update(edge,false,true,700);update(edge,false,false,800);assert(edge.accepted);
 std::cout<<"PASS: forward/reverse pairs, walkers, overlap, six-second arrivals, long stops, rearming and millis wrap\n";
}
