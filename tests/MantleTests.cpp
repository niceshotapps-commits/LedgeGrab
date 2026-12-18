#include "Mantle.h"

#include <cassert>
#include <cstdio>
#include <random>

using namespace LedgeGrab;

int main()
{
    FJumpWindow jump;
    auto land = [&] { assert(!jump.Update(true, false, false, 0, .016)); };
    land();
    assert(!jump.Update(false, true, false, -80, .016)); // step off a roof
    assert(!jump.Update(false, true, true, 80, .016));   // thrust mid-fall
    assert(!jump.Update(false, true, true, -80, .016));
    land();
    assert(!jump.Update(false, true, true, 600, .016));
    assert(jump.Update(false, true, true, 0, .016));
    assert(jump.Update(false, true, true, -300, .016));
    assert(!jump.Update(false, true, true, -900, .016));
    assert(!jump.Update(false, true, true, -100, .016));
    land();
    assert(!jump.Update(false, true, true, 400, .016));
    assert(!jump.Update(false, false, false, 0, .016)); // ladder or pipe
    assert(!jump.Update(false, true, true, -20, .016));
    land();
    assert(!jump.Update(false, true, true, 400, .016));
    assert(!jump.Update(false, true, true, -20, 1.7));

    assert(Reachable(MinRise, 0, 0, 1));
    assert(Reachable(MaxRise, MaxGap, 0, .65));
    assert(!Reachable(MinRise - .01, 10, 0, 1));
    assert(!Reachable(MaxRise + .01, 10, 0, 1));
    assert(!Reachable(70, MaxGap + .01, 0, 1));
    assert(!Reachable(70, 10, .45, 1));
    assert(!Reachable(70, 10, 0, .5));

    std::mt19937 rng(4701);
    std::uniform_real_distribution<double> heights(MinRise, MaxRise);
    std::uniform_real_distribution<double> frames(1.0/240, .17);
    for (int i = 0; i < 10000; ++i)
    {
        FPath path{heights(rng)};
        assert(path.Lift(CatchTime) == 0 && path.Grip(CatchTime) == 1);
        const double drop = std::min(path.Rise, 30.0);
        assert(path.HandDrop(CatchTime) == 0);
        assert(path.HandDrop(path.CrestTime()) == drop);
        assert(path.HandDrop(path.EndTime()) == 0);
        assert(path.Grip(path.EndTime()) == 0);
        double t = 0;
        while (t < path.EndTime())
        {
            const double next = t + frames(rng);
            assert(path.Lift(next) >= path.Lift(t));
            assert(path.Across(next) >= path.Across(t));
            const double expected = next < path.CrestTime() ? path.Lift(next) : 1 - path.Across(next);
            assert(std::abs(path.HandDrop(next) - drop * expected) < 1e-8);
            assert(path.Grip(t) >= 0 && path.Grip(t) <= 1);
            assert(path.Across(next) == 0 || path.Lift(next) == 1);
            t = next;
        }
        assert(path.Lift(t) == 1 && path.Across(t) == 1);
    }
    std::puts("Jump, reach and 10000 randomized pull-up trajectories passed.");
}
