#pragma once
#include "Orbit.h"
namespace cs {
// Only a forward next-morning sample corroborates an actual sleep-to-awake edge.
// Unknown clock ordering, external discontinuities and same-day manual wake fail open.
inline bool morningAfter(std::int64_t initial,std::int64_t current) noexcept {
 if(initial<0||current<0||current%24000>2000)return false;
 // A client may receive a wrapped time-of-day at the night-to-morning edge.
 if(initial<24000&&initial>=12000&&current<initial)return true;
 return current/24000==initial/24000+1;
}
// Each client owns its own session; no world-clock, input or bed mutation.
class SleepOrbit {
 std::uint64_t context_{}; bool awakeSeen_{},wasSleeping_{},active_{},cancelled_{},paused_{},pending_{},postWake_{};
 Pose previous_{},start_{},shown_{}; Vec anchor_{}; Settings cfg_{};
 double elapsed_{},last_{},theta_{},wakeAt_{},wakeSpeed_{},ramp_{},requestedHold_{};
 void endAwake(Pose live) noexcept {
  active_=postWake_=false;wasSleeping_=false;awakeSeen_=true;previous_=live;
  cancelled_=paused_=pending_=false;
 }
 // Integrated smoothstep velocity ramp: no angular-position discontinuity at wake.
 double postAngle(double t)const noexcept {
  if(ramp_<=0)return wakeSpeed_*t;
  double x=std::clamp(t/ramp_,0.,1.);
  double integrated=ramp_*(x*x*x-.5*x*x*x*x);
  if(t>ramp_)integrated+=t-ramp_;
  return cfg_.speed*t+(wakeSpeed_-cfg_.speed)*integrated;
 }
 Pose postPose(double t)const noexcept {
  constexpr double rad=std::numbers::pi/180.;
  double a=theta_+(cfg_.clockwise?1:-1)*(cfg_.speed*elapsed_+postAngle(t))*rad;
  auto target=orbit(anchor_,start_,cfg_,a,0);
  return blend(start_,target,cfg_.entry>0?smooth((elapsed_+t)/cfg_.entry):1.);
 }
public:
 bool active() const noexcept {return active_&&!paused_;}
 bool ownsShot() const noexcept {return active_&&!cancelled_;}
 bool postWake() const noexcept {return active_&&postWake_;}
 void reset() noexcept {*this=SleepOrbit{};}
 void cancel() noexcept {active_=postWake_=false;cancelled_=true;pending_=false;}
 void suspend(double now) noexcept {paused_=true;last_=now;}
 std::optional<Pose> frame(double now,std::uint64_t context,bool sleeping,bool allowed,Vec bed,Pose live,Settings s,
                           bool temporary=false,bool nativeBed=false,bool naturalWake=false,bool waitingForMorning=false) noexcept {
  if(!context||!std::isfinite(now)||!valid(live)||!finite(bed)){reset();return {};}
  if(context_!=context){reset();context_=context;}
  if(!sleeping){
   if(wasSleeping_&&waitingForMorning&&!naturalWake&&active_&&!cancelled_&&allowed){last_=now;paused_=false;return shown_;}
   if(wasSleeping_){
    wasSleeping_=false;awakeSeen_=true;previous_=live;
    s.normalize();cfg_.postWakeHold=s.postWakeHold;cfg_.complete360=s.complete360;
    if(active_&&!cancelled_&&allowed&&naturalWake&&cfg_.postWakeHold>0){
     postWake_=true;paused_=false;wakeAt_=now;wakeSpeed_=cfg_.speed;ramp_=std::min(1.,cfg_.postWakeHold*.5);requestedHold_=cfg_.postWakeHold;
     if(cfg_.complete360){
      auto remaining=360.-cfg_.speed*elapsed_;
      if(remaining>0)wakeSpeed_=std::clamp((remaining-cfg_.speed*ramp_*.5)/(cfg_.postWakeHold-ramp_*.5),cfg_.speed,30.);
     }
    }else{endAwake(live);return {};}
   }
   // A temporary native render recovery must not discard an otherwise valid
   // post-wake shot. Actual menu, escape and safety cancellations still end it.
   if(postWake_&&active_&&!cancelled_&&!allowed&&temporary){paused_=true;last_=now;return {};}
   if(!postWake_||!active_||cancelled_||!allowed){endAwake(live);return {};}
   paused_=false; // a transient render miss must not permanently disable a valid awake orbit
   double t=now-wakeAt_;if(!std::isfinite(t)||t<0){endAwake(live);return {};}
   double hold=sane(s.postWakeHold,0.,0.,60.);
   if(hold!=requestedHold_){
    if(t<cfg_.postWakeHold)cfg_.postWakeHold=std::max(t,hold);
    requestedHold_=hold;
   }
   if(t>=cfg_.postWakeHold+cfg_.exit){endAwake(live);return {};}
   if(t<cfg_.postWakeHold)shown_=postPose(t);
   else shown_=blend(postPose(cfg_.postWakeHold),live,cfg_.exit>0?smooth((t-cfg_.postWakeHold)/cfg_.exit):1.);
   if(!valid(shown_)){endAwake(live);return {};}
   return shown_;
  }
  if(postWake_){endAwake(live);}
  bool edge=!wasSleeping_;wasSleeping_=true;
  if(edge)pending_=awakeSeen_||nativeBed;
  else if(!awakeSeen_&&!active_&&!cancelled_&&nativeBed)pending_=true;
  if(!allowed){if(temporary)suspend(now);else cancel();return {};}
  if(cancelled_)return {};
  if(!active_&&pending_){s.normalize();cfg_=s;start_=awakeSeen_?previous_:live;anchor_=bed;theta_=std::atan2(start_.eye.z-bed.z,start_.eye.x-bed.x);elapsed_=0;last_=now;active_=true;pending_=false;}
  if(!active_)return {};
  if(paused_){last_=now;paused_=false;}
  double dt=now-last_;last_=now;
  if(!std::isfinite(dt)||dt<0){cancel();return {};}
  elapsed_+=std::min(dt,0.1);
  auto target=orbit(anchor_,start_,cfg_,theta_,elapsed_);
  shown_=blend(start_,target,cfg_.entry>0?smooth(elapsed_/cfg_.entry):1.);
  if(!valid(shown_)){cancel();return {};}
  return shown_;
 }
};
// Consecutive missing/mismatched final views trigger a bounded cooldown and
// retry. Successful sustained ownership restores the retry budget. No deadline
// exists for a healthy sleep session or for a temporary menu interruption.
class ViewRecovery {
 unsigned missed_{},good_{},retries_{};double retryAt_{};bool failed_{};
public:
 bool allowed(double now) const noexcept {return !failed_&&now>=retryAt_;}
 bool failed() const noexcept{return failed_;}
 void matched() noexcept {missed_=0;if(good_<120)++good_;if(good_>=120)retries_=0;}
 void interrupted() noexcept {missed_=good_=0;}
 void missed(double now) noexcept {
  good_=0;if(++missed_<8)return;missed_=0;
  if(++retries_>3){failed_=true;return;}retryAt_=now+.25;
 }
};
}
