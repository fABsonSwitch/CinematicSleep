#include "Orbit.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <limits>
using namespace cs;
struct Mock:Lease{int acquired=0,released=0,applied=0;bool allow=true,write=true;bool acquire(std::uint64_t)override{if(!allow)return false;++acquired;return true;}bool apply(Pose p)override{assert(valid(p));++applied;return write;}void release()noexcept override{++released;}};
int main(){Settings s; Vec bed{0,64,0};Pose live{{0,65,1},179,0,70};
 auto run=[&](int fps){Mock m;Session a(m);a.frame(0,1,false,true,bed,live,s);a.frame(1,1,true,true,bed,live,s);for(int i=1;i<=fps*2;++i)a.frame(1.+double(i)/fps,1,true,true,bed,live,s);auto pose=a.current();a.cancel();a.cancel();assert(m.acquired==1&&m.released==1);return pose;};
 auto p=run(30);for(int fps:{60,120,144}){auto q=run(fps);assert(std::abs(q.eye.x-p.eye.x)<1e-8&&std::abs(q.eye.z-p.eye.z)<1e-8);}
 assert(std::abs(angleMix(179,-179,.5)-180)<1e-9);s.radius=std::numeric_limits<double>::quiet_NaN();s.normalize();assert(s.radius==35);
 {Mock m;Session a(m);a.frame(0,1,true,true,bed,live,s);assert(!a.active());a.frame(.1,1,false,true,bed,live,s);a.frame(.2,1,true,true,bed,live,s);assert(a.active());a.frame(.3,2,true,true,bed,live,s);assert(!a.active()&&m.released==1);}
 {Mock m;Session a(m);m.allow=false;a.frame(0,1,false,true,bed,live,s);a.frame(.1,1,true,true,bed,live,s);assert(!a.active());m.allow=true;a.frame(.2,1,true,true,bed,live,s);assert(!a.active());}
 {Mock m;Session a(m);a.frame(0,1,false,true,bed,live,s);a.frame(.1,1,true,true,bed,live,s);a.frame(2,1,true,true,bed,live,s);assert(!a.active()&&m.released==1);}
 {Mock m;Session a(m);a.frame(0,1,false,true,bed,live,s);a.frame(.1,1,true,true,bed,live,s);for(int i=1;i<=300;++i)a.frame(.1+i*.02,1,false,true,bed,live,s);assert(!a.active()&&m.released==1);}
 {Mock m;Session a(m);a.frame(0,1,false,true,bed,live,s);a.frame(.1,1,true,true,bed,live,s);m.write=false;a.frame(.2,1,true,true,bed,live,s);assert(!a.active()&&m.released==1);}
 std::cout<<"PASS: equal-time paths at 30/60/120/144 FPS; angle wrap; config; initial sleep; context change; refused lease; long gap; wake; apply failure; exactly-once release\n";
}
