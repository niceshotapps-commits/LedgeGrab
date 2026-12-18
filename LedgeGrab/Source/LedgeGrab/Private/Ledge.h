#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "Mantle.h"

class ACharacter;
class UPrimitiveComponent;

namespace LedgeGrab
{
enum class EGrabResult
{
    Ready, NoEdge, TooHigh, TooFar, NoFooting, Blocked, Direction, Movement
};

struct FLedge
{
    FVector Start, Catch, Crest, End, Lip, Inward, Footing;
    TWeakObjectPtr<UPrimitiveComponent> Support;
    FPath Path{0.0};
    bool Narrow = false;

    bool StillSupported(ACharacter& Player) const;
    bool Advance(ACharacter& Player, double From, double To) const;
    FVector Position(double Time) const;
};

EGrabResult ProbeLedge(ACharacter& Player, const FVector& Direction, FLedge& Out, bool StandingJump);
}
