#include "FramePresentationPolicy.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
int main(){
 using namespace cs;
 assert(presentationFrame(true,true,true,true,true,false,true));
 for(unsigned i=0;i<7;++i){
  bool flags[]={true,true,true,true,true,false,true};flags[i]=!flags[i];
  assert(!presentationFrame(flags[0],flags[1],flags[2],flags[3],flags[4],flags[5],flags[6]));
 }
 assert(sleepFadeMatches(true,16.f/255,16.f/255,32.f/255,.863f));
 assert(!sleepFadeMatches(false,16.f/255,16.f/255,32.f/255,.863f));
 assert(!sleepFadeMatches(true,0,0,0,.863f));
 assert(!sleepFadeMatches(true,16.f/255,16.f/255,32.f/255,0));
 assert(!sleepFadeMatches(true,16.f/255,16.f/255,32.f/255,2));
 assert(gameplayHudView("hud_screen")&&gameplayHudView("crosshair_screen"));
 assert(!gameplayHudView("sleep_screen")&&!gameplayHudView("in_bed_screen")&&!gameplayHudView("chat_screen")&&!gameplayHudView("pause_screen")&&!gameplayHudView("unknown"));
 std::cout<<"PASS: presentation only on verified active render frame, wake/cancel/failure gates, stock fade identity, exact HUD-only names\n";
}
