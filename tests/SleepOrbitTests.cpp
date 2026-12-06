#include "SleepOrbit.h"
#include "SleepScreen.h"
#include "Sunrise.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace cs;
int main(){
 for(auto screen:{"hud_screen","sleep_screen","in_bed_screen","bed.sleep_screen","custom_sleep_overlay","sleep_progress_screen",""})assert(sleepScreenAllows(screen));
 for(auto screen:{"pause_screen","chat_screen","inventory_screen","settings_screen","loading_screen","custom_form","progress_screen"})assert(!sleepScreenAllows(screen));Settings cfg;Pose p{{0,65,1},179,0,70};Vec bed{0,64,0};SleepOrbit host,guest;
 assert(!host.frame(0,1,false,true,bed,p,cfg));assert(!guest.frame(0,2,false,true,bed,p,cfg));
 assert(host.frame(.01,1,true,true,bed,p,cfg));assert(!guest.frame(.01,2,false,true,bed,p,cfg));
 for(int i=1;i<=3600;++i)assert(host.frame(.01+i/60.,1,true,true,bed,p,cfg));
 assert(guest.frame(60.02,2,true,true,bed,p,cfg));assert(host.frame(60.02,1,true,true,bed,p,cfg));
 assert(!host.frame(60.03,1,false,true,bed,p,cfg));assert(guest.frame(60.03,2,true,true,bed,p,cfg));
 assert(!guest.frame(60.04,2,false,true,bed,p,cfg));assert(!host.active()&&!guest.active());
 assert(host.frame(61,1,true,true,bed,p,cfg));host.cancel();assert(!host.frame(62,1,true,true,bed,p,cfg));
 assert(!host.frame(63,1,false,true,bed,p,cfg));assert(host.frame(64,1,true,true,bed,p,cfg));assert(!host.frame(65,3,true,true,bed,p,cfg));
 assert(!host.frame(66,3,false,true,bed,p,cfg));assert(!host.frame(67,3,true,false,bed,p,cfg));assert(!host.frame(68,3,true,true,bed,p,cfg));
 // A guest can observe a native-confirmed bed before an awake camera frame.
 SleepOrbit lateBed;assert(!lateBed.frame(1,7,true,true,bed,p,cfg));assert(lateBed.frame(2,7,true,true,bed,p,cfg,false,true));
 SleepOrbit delayed;assert(delayed.frame(1,5,true,true,bed,p,cfg,false,true));
 auto first=delayed.frame(2,5,true,true,bed,p,cfg);
 assert(!delayed.frame(3,5,true,false,bed,p,cfg,true,true));
 assert(delayed.frame(100,5,true,true,bed,p,cfg,true,true));
 delayed.cancel();assert(!delayed.frame(101,5,true,true,bed,p,cfg,true,true));
 assert(!delayed.frame(102,5,false,true,bed,p,cfg));
 assert(!delayed.frame(103,5,true,false,bed,p,cfg,true,true));
 assert(delayed.frame(104,5,true,true,bed,p,cfg,true,true));
 ViewRecovery verify;for(int i=0;i<8;++i)verify.missed(1);assert(!verify.allowed(1.1)&&verify.allowed(1.3));
 for(int j=0;j<3;++j)for(int i=0;i<8;++i)verify.missed(2+j);
 assert(verify.failed());
 ViewRecovery stable;for(int round=0;round<30;++round){for(int i=0;i<8;++i)stable.missed(round);for(int i=0;i<120;++i)stable.matched();}assert(!stable.failed());
 auto run=[&](int fps){SleepOrbit s;s.frame(0,1,false,true,bed,p,cfg);s.frame(1,1,true,true,bed,p,cfg);std::optional<Pose> result;for(int i=1;i<=fps*2;++i)result=s.frame(1.+double(i)/fps,1,true,true,bed,p,cfg);return *result;};
 auto a=run(30);for(int fps:{60,120,144}){auto b=run(fps);assert(std::abs(a.eye.x-b.eye.x)<1e-8&&std::abs(a.eye.z-b.eye.z)<1e-8);}
 // Post-wake hold requires corroboration and a positive configured duration.
 Sunrise sky;sky.begin(18000,24000,0,10,4.9);
 assert(sky.sample(24000,0)==18000);assert(sky.sample(24100,5)==21050);
 assert(!sky.sample(24200,10));assert(!sky.active());
 sky.begin(23960,5,0,0,5);assert(sky.sample(5,0)==23960);assert(!sky.sample(105,5));
 sky.begin(18000,24000,0,60,5);assert(!sky.sample(36000,1));assert(!sky.active());
 assert(morningAfter(22750,10));assert(morningAfter(9*24000+8000,10*24000+1));
 assert(!morningAfter(22750,8000));assert(!morningAfter(8*24000+17000,10*24000+1));
 assert(morningAfter(9*24000+13000,10*24000));assert(!morningAfter(9*24000+13000,9*24000+14000));assert(!morningAfter(9*24000+13000,11*24000));assert(!morningAfter(-1,24000));
 Settings ext=cfg;ext.postWakeHold=10;ext.complete360=true;ext.exit=1;ext.entry=0;ext.speed=20;
 SleepOrbit shot;shot.frame(0,1,false,true,bed,p,ext);assert(shot.frame(1,1,true,true,bed,p,ext));
 for(int i=1;i<=120;++i)assert(shot.frame(1.+i/60.,1,true,true,bed,p,ext));
 auto w=shot.frame(3.,1,false,true,bed,p,ext,false,false,true);assert(w&&shot.postWake());
 auto end=shot.frame(12.99,1,false,true,{99,64,99},p,ext);assert(end&&shot.postWake());
 Pose moved{{10,65,20},0,0,70};auto returning=shot.frame(13.5,1,false,true,bed,moved,ext);assert(returning&&shot.postWake());
 assert(!shot.frame(14.01,1,false,true,bed,moved,ext)&&!shot.active());
 Settings partial=ext;partial.complete360=false;partial.speed=5;partial.postWakeHold=6;
 SleepOrbit partialShot;assert(!partialShot.frame(0,1,false,true,bed,p,partial));
 assert(partialShot.frame(1,1,true,true,bed,p,partial));
 assert(partialShot.frame(2,1,false,true,bed,p,partial,false,false,true)&&partialShot.postWake());
 assert(!partialShot.frame(2.2,1,false,false,bed,p,partial,true)&&partialShot.postWake());
 assert(partialShot.frame(2.5,1,false,true,bed,p,partial)&&partialShot.postWake());
 assert(partialShot.frame(7.9,1,false,true,bed,p,partial));
 assert(!partialShot.frame(9.1,1,false,true,bed,p,partial)&&!partialShot.active());
 SleepOrbit cancel;cancel.frame(0,1,false,true,bed,p,ext);cancel.frame(1,1,true,true,bed,p,ext);assert(!cancel.frame(2,1,false,true,bed,p,ext));
 SleepOrbit interrupted;interrupted.frame(0,1,false,true,bed,p,ext);interrupted.frame(1,1,true,true,bed,p,ext);assert(interrupted.frame(2,1,false,true,bed,p,ext,false,false,true));assert(!interrupted.frame(3,1,false,false,bed,p,ext));
 SleepOrbit context;context.frame(0,1,false,true,bed,p,ext);context.frame(1,1,true,true,bed,p,ext);assert(context.frame(2,1,false,true,bed,p,ext,false,false,true));assert(!context.frame(3,2,false,true,bed,p,ext));
 // A sufficient extension with low original angular speed reaches exactly one full rotation.
 Settings full=ext;full.speed=5;full.postWakeHold=30;
 SleepOrbit circle;circle.frame(0,1,false,true,bed,p,full);auto begin=circle.frame(1,1,true,true,bed,p,full);assert(begin);
 for(int i=1;i<=120;++i)assert(circle.frame(1.+i/60.,1,true,true,bed,p,full));
 assert(circle.frame(3,1,false,true,bed,p,full,false,false,true));
 circle.suspend(3.1);assert(circle.postWake());assert(circle.frame(3.2,1,false,true,bed,p,full)&&circle.postWake());
 auto complete=circle.frame(33,1,false,true,bed,p,full);assert(complete);
 assert(std::abs(complete->eye.x-begin->eye.x)<1e-6&&std::abs(complete->eye.z-begin->eye.z)<1e-6);
 auto runExtended=[&](int fps){SleepOrbit q;q.frame(0,1,false,true,bed,p,full);q.frame(1,1,true,true,bed,p,full);for(int i=1;i<=fps*2;++i)q.frame(1.+double(i)/fps,1,true,true,bed,p,full);q.frame(3,1,false,true,bed,p,full,false,false,true);std::optional<Pose> v;for(int i=1;i<=fps*15;++i)v=q.frame(3.+double(i)/fps,1,false,true,bed,p,full);return *v;};
 auto e30=runExtended(30);for(int fps:{60,120,144}){auto e=runExtended(fps);assert(std::abs(e.eye.x-e30.eye.x)<1e-6&&std::abs(e.eye.z-e30.eye.z)<1e-6);}
 SleepOrbit delayedLiveSettings;Settings late=cfg;late.postWakeHold=0;delayedLiveSettings.frame(0,1,false,true,bed,p,late);assert(delayedLiveSettings.frame(1,1,true,true,bed,p,late));late.postWakeHold=20;
 assert(delayedLiveSettings.frame(2,1,false,true,bed,p,late,false,false,false,true));
 assert(delayedLiveSettings.frame(2.4,1,false,true,bed,p,late,false,false,true)&&delayedLiveSettings.postWake());
 assert(delayedLiveSettings.frame(10,1,false,true,bed,p,late));
 SleepOrbit resized;late.postWakeHold=3;
 resized.frame(0,1,false,true,bed,p,late);resized.frame(1,1,true,true,bed,p,late);
 resized.suspend(1.5);assert(resized.ownsShot());
 assert(resized.frame(2,1,false,true,bed,p,late,false,false,true));
 late.postWakeHold=12;assert(resized.frame(3,1,false,true,bed,p,late));
 assert(resized.frame(7,1,false,true,bed,p,late));
 late.postWakeHold=0;assert(resized.frame(7.1,1,false,true,bed,p,late));
 assert(!resized.frame(8.2,1,false,true,bed,p,late));
 std::cout<<"PASS: live duration at wake and delayed authoritative morning sample\n";
 std::cout<<"PASS: full orbit with sufficient duration, transient post-wake recovery, equal-time extended paths\n";
 std::cout<<"PASS: verified morning-edge model, post-wake hold, return, cancellation and context cleanup\n";
 std::cout<<"PASS: independent simulated host/guest, 60-second wait, immediate local wake, same-day wake, cancel latch, context change, denied activation, equal-time orbit at 30/60/120/144 FPS\n";
}
