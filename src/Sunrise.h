#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace cs {
// Inputs come from the local level. The result is supplied only to the sky renderer.
class Sunrise {
    double began_{},duration_{};
    int startPhase_{};
    std::int64_t morning_{};
public:
    bool active() const noexcept {return duration_>0;}
    void stop() noexcept {duration_=0;}
    void begin(std::int64_t before,std::int64_t morning,double now,double seconds,double sleepElapsed) noexcept {
        if(before<0||morning<0||!std::isfinite(now))return;
        startPhase_=int(before%24000);morning_=morning;began_=now;
        duration_=seconds>0?std::clamp(seconds,1.,60.):std::clamp(sleepElapsed,1.,5.);
    }
    std::optional<int> sample(std::int64_t real,double now) noexcept {
        if(!active())return {};
        double elapsed=now-began_;
        if(!std::isfinite(elapsed)||elapsed<0||elapsed>=duration_||real<morning_||
           real-morning_>static_cast<std::int64_t>(elapsed*40.)+80){stop();return {};}
        double t=elapsed/duration_;
        double progress=t*t*(3.-2.*t);
        double end=24000.+double(morning_%24000)+double(real-morning_);
        return int(std::lround(startPhase_+(end-startPhase_)*progress))%24000;
    }
};
}
