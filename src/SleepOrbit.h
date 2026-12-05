#pragma once
#include "Orbit.h"
namespace cs {
// One instance per primary client/renderer stream. No wall-clock sleep deadline.
class SleepOrbit {
 std::uint64_t context_{}; bool awakeSeen_{}, wasSleeping_{}, active_{};
 Pose previous_{}, start_{}; Vec anchor_{}; Settings cfg_{};
 double elapsed_{}, last_{}, theta_{};
public:
 bool active() const noexcept {return active_;}
 void reset() noexcept {*this=SleepOrbit{};}
 void cancel() noexcept {active_=false;}
 std::optional<Pose> frame(double now,std::uint64_t context,bool sleeping,bool allowed,Vec bed,Pose live,Settings s) noexcept {
  if (!context||!std::isfinite(now)||!valid(live)||!finite(bed)){reset();return {};}
  if(context_!=context){reset();context_=context;}
  if(!sleeping){active_=false;wasSleeping_=false;awakeSeen_=true;previous_=live;return {};}
  bool edge=!wasSleeping_;wasSleeping_=true;
  if(!allowed){cancel();return {};}
  if(edge&&awakeSeen_){s.normalize();cfg_=s;start_=previous_;anchor_=bed;theta_=std::atan2(start_.eye.z-bed.z,start_.eye.x-bed.x);elapsed_=0;last_=now;active_=true;}
  if(!active_)return {};
  double dt=now-last_;last_=now;
  if(!std::isfinite(dt)||dt<0){cancel();return {};}
  // Resume smoothly after a paused/minimized render loop, without ending a valid sleep.
  elapsed_+=std::min(dt,0.1);
  auto target=orbit(anchor_,start_,cfg_,theta_,elapsed_);
  auto shown=blend(start_,target,cfg_.entry>0?smooth(elapsed_/cfg_.entry):1.);
  if(!valid(shown)){cancel();return {};}
  return shown;
 }
};
}
