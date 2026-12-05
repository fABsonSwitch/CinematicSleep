#pragma once
#include <array>
#include <cstdint>
namespace cs {
// Providers live longer than the transaction. Native loader must hold a DLL reference.
struct PresentationEndpoint {
 virtual ~PresentationEndpoint()=default;
 virtual std::uint32_t acquire(std::uint32_t margin) noexcept=0;
 virtual bool renew(std::uint32_t token) noexcept=0;
 virtual void release(std::uint32_t token) noexcept=0;
};
class PresentationTransaction {
 struct Held {PresentationEndpoint* endpoint{};std::uint32_t token{};};
 std::array<Held,2> held{};
public:
 PresentationTransaction()=default;
 PresentationTransaction(PresentationTransaction const&)=delete;
 PresentationTransaction& operator=(PresentationTransaction const&)=delete;
 ~PresentationTransaction(){release();}
 bool acquire(PresentationEndpoint* day,PresentationEndpoint* chat,unsigned margin) noexcept {
  release(); if(!day||!chat||margin>20)return false;
  auto token=day->acquire(margin);if(!token)return false;held[0]={day,token};
  token=chat->acquire(0);if(!token){release();return false;}held[1]={chat,token};return true;
 }
 bool renew() noexcept {if(!held[0].token||!held[1].token)return false;for(auto& h:held)if(!h.endpoint->renew(h.token)){release();return false;}return true;}
 void release() noexcept {for(auto i=held.rbegin();i!=held.rend();++i){if(i->token){auto h=*i;*i={};h.endpoint->release(h.token);}}}
};
}
