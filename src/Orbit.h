#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
namespace cs {
struct Vec { double x{},y{},z{}; Vec operator+(Vec b) const{return {x+b.x,y+b.y,z+b.z};} Vec operator-(Vec b)const{return{x-b.x,y-b.y,z-b.z};} Vec operator*(double s)const{return{x*s,y*s,z*s};} };
inline bool finite(Vec a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
inline double sane(double x,double def,double lo,double hi){return std::isfinite(x)?std::clamp(x,lo,hi):def;}
struct Pose {Vec eye; double yaw{},pitch{},fov{65};};
inline bool valid(Pose p){return finite(p.eye)&&std::isfinite(p.yaw)&&std::isfinite(p.pitch)&&std::isfinite(p.fov)&&p.fov>0&&p.fov<180;}
struct Settings {double radius=35,height=20,duration=8,speed=5,fov=65,entry=1,exit=1,hold=3,targetOffset=0; bool clockwise=true,inheritFov=false; double postWakeHold=0; bool complete360=false;
 void normalize(){radius=sane(radius,35,10,100);height=sane(height,20,5,80);duration=sane(duration,8,3,30);speed=sane(speed,5,1,30);fov=sane(fov,65,30,110);entry=sane(entry,1,0,duration/3);exit=sane(exit,1,0,duration/3);hold=sane(hold,3,0,3);targetOffset=sane(targetOffset,0,-20,20);postWakeHold=sane(postWakeHold,0,0,60);}
};
inline double smooth(double t){t=std::clamp(t,0.,1.);return t*t*t*(10+t*(-15+6*t));}
inline double angleMix(double a,double b,double t){return a+std::remainder(b-a,360.)*t;}
inline Pose blend(Pose a,Pose b,double t){return{a.eye+(b.eye-a.eye)*t,angleMix(a.yaw,b.yaw,t),a.pitch+(b.pitch-a.pitch)*t,a.fov+(b.fov-a.fov)*t};}
inline Pose orbit(Vec anchor,Pose start,Settings s,double theta,double t){constexpr double rad=std::numbers::pi/180.;double a=theta+(s.clockwise?1:-1)*s.speed*rad*t;Vec eye=anchor+Vec{s.radius*std::cos(a),s.height,s.radius*std::sin(a)};Vec d=anchor+Vec{0,s.targetOffset,0}-eye;return {eye,std::atan2(-d.x,d.z)/rad,-std::atan2(d.y,std::hypot(d.x,d.z))/rad,s.inheritFov?start.fov:s.fov};}
// Lease must be a validated non-destructive camera override supplied by the platform.
// It must not change perspective preferences or retain raw engine entity pointers.
struct Lease {virtual ~Lease()=default; virtual bool acquire(std::uint64_t context)=0;virtual bool apply(Pose)=0;virtual void release() noexcept=0;};
enum class Phase {Idle,Entering,Orbiting,WakingHold,Restoring};
class Session {
 Lease& lease; Settings cfg{}; Phase phase_=Phase::Idle; std::uint64_t ctx{}; bool acquired=false; double elapsed{},end{},theta{},last{}; Vec anchor{}; Pose start{},shown{},returnFrom{}; bool awakeSeen=false,previousSleep=false; std::optional<Pose> pre; std::uint64_t preCtx{};
 void finish() noexcept {if(acquired){acquired=false;lease.release();}phase_=Phase::Idle;}
public:
 explicit Session(Lease& l):lease(l){} ~Session(){finish();} Session(Session const&)=delete; Session& operator=(Session const&)=delete;
 Phase phase()const{return phase_;} bool active()const{return acquired;} Pose current()const{return shown;}
 void reset() noexcept {finish();awakeSeen=false;previousSleep=false;pre.reset();preCtx=0;}
 void cancel() noexcept {finish();} // retain edge latch: no retrigger while still in bed
 // now is monotonic seconds. live is unmodified owner pose, not this session's output.
 void frame(double now,std::uint64_t context,bool sleeping,bool safe,Vec bed,Pose live,Settings s){
  if(!safe||!context||!std::isfinite(now)||!valid(live)||!finite(bed)){reset();return;}
  if((acquired&&ctx!=context)||(preCtx&&preCtx!=context)){reset();}
  bool edge=awakeSeen&&!previousSleep&&sleeping; previousSleep=sleeping;
  if(!sleeping){awakeSeen=true;pre=live;preCtx=context;}
  if(!acquired){if(!edge||!pre||preCtx!=context)return; s.normalize(); if(!lease.acquire(context))return; acquired=true;cfg=s;ctx=context;anchor=bed;start=shown=*pre;theta=std::atan2(start.eye.z-bed.z,start.eye.x-bed.x);elapsed=0;end=cfg.duration;last=now;phase_=Phase::Entering;return;}
  double dt=now-last;last=now;if(dt<0||dt>0.5){cancel();return;}elapsed+=dt;
  if(!sleeping&&phase_!=Phase::Restoring&&phase_!=Phase::WakingHold){end=std::min(end,elapsed+cfg.hold);phase_=Phase::WakingHold;}
  if(phase_!=Phase::Restoring&&elapsed>=end-cfg.exit){phase_=Phase::Restoring;returnFrom=shown;end=elapsed+cfg.exit;}
  if(phase_==Phase::Restoring){if(elapsed>=end||cfg.exit==0){finish();return;}shown=blend(returnFrom,live,smooth(1-(end-elapsed)/cfg.exit));}
  else {auto target=orbit(anchor,start,cfg,theta,elapsed);shown=blend(start,target,cfg.entry>0?smooth(elapsed/cfg.entry):1.);if(phase_!=Phase::WakingHold)phase_=elapsed<cfg.entry?Phase::Entering:Phase::Orbiting;}
  if(!lease.apply(shown))cancel();
 }
};
}
