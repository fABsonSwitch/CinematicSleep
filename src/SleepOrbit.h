#pragma once
#include "Orbit.h"
namespace cs {
// Each client owns its own session. Suspension does not consume the sleep edge,
// advance orbit time, or override an explicit cancellation. A native-confirmed
// bed permits a late observation to start without a previous awake frame.
class SleepOrbit {
 std::uint64_t context_{}; bool awakeSeen_{},wasSleeping_{},active_{},cancelled_{},paused_{},pending_{};
 Pose previous_{},start_{}; Vec anchor_{}; Settings cfg_{};
 double elapsed_{},last_{},theta_{};
public:
 bool active() const noexcept {return active_&&!paused_;}
 void reset() noexcept {*this=SleepOrbit{};}
 void cancel() noexcept {active_=false;cancelled_=true;pending_=false;}
 void suspend(double now) noexcept {paused_=true;last_=now;}
 std::optional<Pose> frame(double now,std::uint64_t context,bool sleeping,bool allowed,Vec bed,Pose live,Settings s,
                           bool temporary=false,bool nativeBed=false) noexcept {
  if(!context||!std::isfinite(now)||!valid(live)||!finite(bed)){reset();return {};}
  if(context_!=context){reset();context_=context;}
  if(!sleeping){active_=false;wasSleeping_=false;awakeSeen_=true;previous_=live;cancelled_=paused_=pending_=false;return {};}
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
  auto shown=blend(start_,target,cfg_.entry>0?smooth(elapsed_/cfg_.entry):1.);
  if(!valid(shown)){cancel();return {};}
  return shown;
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
