#pragma once

#include <algorithm>
#include <cmath>

namespace LedgeGrab
{
// Distances in cm. The original jump window only applies to jumps from the ground.
constexpr double MinRise = 10.0;
// Stock jump speed 750 cm/s and gravity 1176 cm/s² put a 4 m wall
// about 161 cm above the feet at the apex. Allow for frame timing.
constexpr double MaxRise = 185.0;
constexpr double MaxGap = 48.0;
constexpr double MaxDropSpeed = 850.0;
constexpr double CatchTime = 0.075;
constexpr double CrossTime = 0.20;
constexpr double WallClearance = 10.0;

struct FJumpWindow
{
    bool Grounded = false;
    bool Armed = false;
    double AirTime = 0;

    bool Update(bool onFloor, bool falling, bool jumped, double vz, double dt)
    {
        if (onFloor || !falling)
        {
            *this = {};
            Grounded = onFloor;
            return false;
        }
        if (Grounded)
        {
            Armed = jumped && vz > 0;
            Grounded = false;
        }
        AirTime += dt;
        if (vz < -MaxDropSpeed || AirTime > 1.65)
            Armed = false;
        return Armed && vz <= 0;
    }
};

enum class EGrabTrigger { None, Jump, Airborne };

// Called only while falling or in a supported flight mode. A regular jump
// must reach its apex first. Powered flight can approach a lip from below.
inline EGrabTrigger SelectGrab(bool jumpReady, bool flying, double vz, bool steering, bool airborneEnabled)
{
    if (jumpReady && !flying) return EGrabTrigger::Jump;
    if (airborneEnabled && steering && (flying || vz <= 0)) return EGrabTrigger::Airborne;
    return EGrabTrigger::None;
}

inline bool Reachable(double rise, double gap, double faceZ, double facing)
{
    return rise >= MinRise && rise <= MaxRise && gap <= MaxGap && gap >= -6.0
        && std::abs(faceZ) < 0.3 && facing >= 0.65;
}

inline double Ease(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

struct FPath
{
    double Rise;
    double CrestTime() const { return CatchTime + 0.12 + Rise * 0.00155; }
    double EndTime() const { return CrestTime() + CrossTime; }
    double Lift(double t) const { return Ease((t - CatchTime) / (CrestTime() - CatchTime)); }
    double Across(double t) const { return Ease((t - CrestTime()) / CrossTime); }
    // Lower the view model in time with the lift, then bring it back as
    // the player crosses the rim. Cap the travel to keep the gesture visible.
    double HandDrop(double t) const
    {
        return std::min(Rise, 30.0) * Lift(t) * (1.0 - Across(t));
    }
    double Grip(double t) const
    {
        return Ease(t / CatchTime) * (1.0 - Ease((t - CrestTime() + 0.045) / 0.19));
    }
};
}
