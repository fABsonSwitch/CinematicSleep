#include "PresentationLease.h"
#include "PresentationTransaction.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using cs_presentation::Provider;
struct Endpoint:cs::PresentationEndpoint{Provider p;unsigned now=100,releases=0;bool reject=false;Endpoint(){p.setEnabled(true);}std::uint32_t acquire(std::uint32_t margin)noexcept override{return reject?0:p.acquire(margin,now);}bool renew(std::uint32_t t)noexcept override{return p.renew(t,now);}void release(std::uint32_t t)noexcept override{if(p.release(t))++releases;}};
int main(){Provider p;assert(!p.acquire(5,100));p.setEnabled(true);assert(!p.acquire(21,100));auto t=p.acquire(5,100);assert(t&&p.marginAt(100)==5);assert(!p.acquire(7,110));assert(!p.release(t+1));assert(p.renew(t,200));assert(p.marginAt(1699)==5&&p.marginAt(1700)==-1);assert(!p.renew(t,1700));auto u=p.acquire(10,1700);assert(u!=t&&!p.release(t));p.reset();assert(p.marginAt(1700)==-1&&!p.renew(u,1700));p.setEnabled(false);assert(!p.acquire(5,1800));p.setEnabled(true);auto v=p.acquire(5,0xffffff00);assert(v&&p.marginAt(20)==5&&p.marginAt(1300)==-1);
 Endpoint a,b;cs::PresentationTransaction txn;assert(!txn.acquire(nullptr,&b,5));b.reject=true;assert(!txn.acquire(&a,&b,5)&&a.releases==1);b.reject=false;assert(txn.acquire(&a,&b,5));assert(a.p.marginAt(100)==5&&b.p.marginAt(100)==0);assert(txn.renew());b.p.reset();assert(!txn.renew());assert(a.p.marginAt(100)==-1);txn.release();assert(a.releases==2);std::cout<<"PASS: disabled/missing provider, invalid margin, duplicate lease, expiry, stale token, rollover, reset, partial rollback, renew failure, exactly-once release\n";}
