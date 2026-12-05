#pragma once
#include <atomic>
#include <cstdint>
namespace cs {
// Single render producer. Consumers observe a short-lived frame serial, never pointers
// or persisted options. The deadline protects against suspended rendering and unload.
class PresentationFrame {
 std::atomic<std::uint64_t> sample{0};
public:
 static constexpr std::uint32_t ttl=250;
 void publish(std::uint32_t serial,std::uint32_t now) noexcept {
  if(!serial){clear();return;}
  sample.store((std::uint64_t(serial)<<32)|std::uint32_t(now+ttl),std::memory_order_release);
 }
 void clear() noexcept {sample.store(0,std::memory_order_release);}
 std::uint32_t at(std::uint32_t now) const noexcept {
  auto v=sample.load(std::memory_order_acquire);
  if(!v)return 0;
  auto remaining=std::uint32_t(v)-now;
  return remaining&&remaining<=ttl?std::uint32_t(v>>32):0;
 }
};
inline bool presentationAllowed(bool configured,bool poseApplied,bool matched,bool failed,
 bool localSleeping,bool safeScreen,bool escape) noexcept {
 return configured&&poseApplied&&matched&&!failed&&localSleeping&&safeScreen&&!escape;
}
}
