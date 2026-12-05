#include "SleepOrbit.h"
#include "SleepScreen.h"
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
 auto run=[&](int fps){SleepOrbit s;s.frame(0,1,false,true,bed,p,cfg);s.frame(1,1,true,true,bed,p,cfg);std::optional<Pose> result;for(int i=1;i<=fps*2;++i)result=s.frame(1.+double(i)/fps,1,true,true,bed,p,cfg);return *result;};
 auto a=run(30);for(int fps:{60,120,144}){auto b=run(fps);assert(std::abs(a.eye.x-b.eye.x)<1e-8&&std::abs(a.eye.z-b.eye.z)<1e-8);}
 std::cout<<"PASS: independent simulated host/guest, 60-second wait, immediate local wake, same-day wake, cancel latch, context change, denied activation, equal-time orbit at 30/60/120/144 FPS\n";
}
