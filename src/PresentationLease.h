#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
// Original code. No game types or pointers cross the DLL boundary.
// 24-bit provider-generated token, 8-bit margin, 32-bit monotonic deadline.
namespace cs_presentation {
inline constexpr std::uint32_t abi=1, dayLayout=1, chatHide=2, ttlMs=1500;
inline std::uint32_t nowMs() noexcept {return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
class Provider {
 std::atomic<std::uint64_t> state{0}; std::mutex mutex; bool enabled=false; std::uint32_t seq=0;
 static bool alive(std::uint64_t v,std::uint32_t now) noexcept {auto remaining=static_cast<std::uint32_t>(v)-now;return v&&remaining>0&&remaining<=ttlMs;}
 static std::uint32_t token(std::uint64_t v) noexcept {return static_cast<std::uint32_t>(v>>40);}
 static std::uint64_t pack(std::uint32_t t,std::uint32_t margin,std::uint32_t now) noexcept {return (std::uint64_t(t)<<40)|(std::uint64_t(margin)<<32)|std::uint32_t(now+ttlMs);}
public:
 void setEnabled(bool on) {std::lock_guard guard(mutex);enabled=on;state.store(0,std::memory_order_release);}
 void reset() {std::lock_guard guard(mutex);state.store(0,std::memory_order_release);}
 std::uint32_t acquire(std::uint32_t margin,std::uint32_t now) {std::lock_guard guard(mutex);if(!enabled||margin>20||alive(state.load(),now))return 0; if(seq==0xffffff)return 0; auto t=++seq;state.store(pack(t,margin,now),std::memory_order_release);return t;}
 bool renew(std::uint32_t t,std::uint32_t now) {std::lock_guard guard(mutex);auto v=state.load();if(!enabled||!t||token(v)!=t||!alive(v,now))return false;state.store(pack(t,static_cast<std::uint32_t>((v>>32)&255),now),std::memory_order_release);return true;}
 bool release(std::uint32_t t) {std::lock_guard guard(mutex);if(!t||token(state.load())!=t)return false;state.store(0,std::memory_order_release);return true;}
 // Idle path is one atomic load, no clock or lock.
 int margin() const noexcept {auto v=state.load(std::memory_order_acquire);return v&&alive(v,nowMs())?int((v>>32)&255):-1;}
 int marginAt(std::uint32_t now) const noexcept {auto v=state.load(std::memory_order_acquire);return alive(v,now)?int((v>>32)&255):-1;}
};
}
