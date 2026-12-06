#include "PresentationFrame.h"
#include "SleepOrbit.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace cs;
int main(){
 assert(cs::sleepOwnedFade(true,.5f));assert(!cs::sleepOwnedFade(false,.5f));assert(!cs::sleepOwnedFade(true,0.f));assert(!cs::sleepOwnedFade(true,1.1f));
 PresentationFrame a,b;
 assert(!revealAfterRelease(false,true)&&!revealAfterRelease(false,false));
 assert(!revealAfterRelease(true,false)&&revealAfterRelease(true,true));
 assert(cinematicHud("hud_screen")&&cinematicHud("hud.hud_screen")&&!cinematicHud("pause_screen"));
 assert(exactBedScreen("in_bed_screen")&&exactBedScreen("bed.in_bed_screen"));
 assert(hbuiSleepSurface("ui://./hbui/gameplay.html"));
 assert(!hbuiSleepSurface("ui://./hbui/pause.html")&&!hbuiSleepSurface("hud_screen"));
 assert(!exactBedScreen("sleep_settings")&&!exactBedScreen("hud_screen"));
 constexpr float r=16.f/255.f, z=32.f/255.f;
 assert(sleepCover(0,0,200,100,200,100,0,0,0,.5f));
 assert(sleepCover(0,0,200,100,200,100,r,r,z,.8f));
 assert(!sleepCover(3,0,200,100,200,100,0,0,0,.5f));
 assert(!sleepCover(0,0,200,100,200,100,0,.4f,0,.5f));
 assert(stockSleepFade(true,r,r,z,.8f));
 assert(!stockSleepFade(false,r,r,z,.8f)&&!stockSleepFade(true,0,0,0,.8f));
 assert(!stockSleepFade(true,r,r,z,0)&&!stockSleepFade(true,r,r,z,1.1f));
 assert(!stockSleepFade(true,r,r,z,NAN));
 assert(restoreSleepFade(true,r,r,z,.8f,0,1.f,1.f));
 assert(!restoreSleepFade(true,r,r,z,.8f,.2f,1.f,1.f));
 assert(!restoreSleepFade(true,r,r,z,.8f,0,1.f,2.f));
 assert(!restoreSleepFade(false,r,r,z,.8f,0,1.f,1.f));
 assert(!a.at(10));a.publish(1,10);assert(a.at(10)==1&&a.at(259)==1&&!a.at(260));assert(!b.at(10));
 a.publish(2,100);assert(a.at(100)==2);a.clear();assert(!a.at(101));
 a.publish(9,0xfffffff0u);assert(a.at(0xfffffff0u)==9&&a.at(0x10u)==9&&!a.at(0xeau));
 a.publish(0,1);assert(!a.at(1));
 assert(presentationAllowed(true,true,true,false,true,true,false));
 assert(!presentationAllowed(false,true,true,false,true,true,false));
 assert(!presentationAllowed(true,false,true,false,true,true,false));
 assert(!presentationAllowed(true,true,false,false,true,true,false));
 assert(!presentationAllowed(true,true,true,true,true,true,false));
 assert(!presentationAllowed(true,true,true,false,false,true,false));
 assert(!presentationAllowed(true,true,true,false,true,false,false));
 assert(!presentationAllowed(true,true,true,false,true,true,true));
 SleepOrbit orbit;Settings cfg;Pose p{{0,65,1},0,0,70};Vec bed{0,64,0};
 orbit.frame(0,1,false,true,bed,p,cfg);
 for(unsigned i=1;i<=3600;++i){
  auto pose=orbit.frame(i/60.,1,true,true,bed,p,cfg);
  assert(pose);a.publish(i,i*16);assert(a.at(i*16)==i&&!b.at(i*16));
 }
 assert(!orbit.frame(61,1,false,true,bed,p,cfg));a.clear();assert(!a.at(61000));
 orbit.frame(62,1,true,true,bed,p,cfg);orbit.cancel();assert(!orbit.frame(63,1,true,true,bed,p,cfg));a.clear();
 std::cout<<"PASS: opt-in presentation, expiry/wrap, failed camera and wake rollback, independent sessions and extended sleep\n";
}
