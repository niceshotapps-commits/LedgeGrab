#include "Ledge.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace LedgeGrab
{
namespace
{
constexpr double Clearance = 5.0;
// Allow trim and slopes underfoot, but never a full step up a second wall.
constexpr double TrimHeight = 25.0;
// Center the feet on a 25 cm strip, such as a console or a narrow cap.
constexpr double RimCenter = 12.5;

struct FProbe
{
    UWorld& World;
    const UCharacterMovementComponent& Movement;
    FCollisionQueryParams Query;
    FCollisionResponseParams Response;
    ECollisionChannel Channel;
    double Radius;
    double Half;

    explicit FProbe(ACharacter& Player)
        : World(*Player.GetWorld()), Movement(*Player.GetCharacterMovement()),
          Query(SCENE_QUERY_STAT(LedgeGrab), false, &Player),
          Response(Player.GetCapsuleComponent()->GetCollisionResponseToChannels()),
          Channel(Player.GetCapsuleComponent()->GetCollisionObjectType()),
          Radius(Player.GetCapsuleComponent()->GetScaledCapsuleRadius()),
          Half(Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) {}

    static bool Stable(const FHitResult& Hit)
    {
        if (!Hit.IsValidBlockingHit() || !Hit.GetComponent()) return false;
        const auto* Component = Hit.GetComponent();
        return !Cast<APawn>(Hit.GetActor()) && !Component->IsSimulatingPhysics()
            && Component->GetComponentVelocity().IsNearlyZero(1.0);
    }

    bool Surface(const FVector& A, const FVector& B, FHitResult& Hit) const
    {
        return World.LineTraceSingleByChannel(Hit, A, B, Channel, Query, Response) && Stable(Hit);
    }

    bool Floor(const FVector& Point, double Margin, FHitResult& Hit) const
    {
        const FVector Delta(0, 0, Margin);
        return Surface(Point + Delta, Point - Delta, Hit) && Movement.IsWalkable(Hit);
    }

    bool Clear(const FVector& A, const FVector& B, double Skin = 0.0) const
    {
        const FCollisionShape Body = FCollisionShape::MakeCapsule(Radius - Skin, Half);
        return !World.SweepTestByChannel(A, B, FQuat::Identity, Channel, Body, Query, Response);
    }

    bool CanStand(const FVector& End) const
    {
        FFindFloorResult Ground;
        Movement.FindFloor(End, Ground, false);
        return Ground.IsWalkableFloor() && Stable(Ground.HitResult)
            && Ground.GetDistanceToFloor() <= TrimHeight + Clearance;
    }

    bool Footprint(const FVector& Point, const FVector& Inward, double Depth, FHitResult& Center) const
    {
        if (!Floor(Point, TrimHeight, Center)) return false;
        // Keep the full lateral stance. On narrow tops leave 2 cm at each
        // edge for collision tolerances. Even a landing near the front
        // must have solid footing behind it, so a thin rail won't qualify.
        const double PatchDepth = FMath::Max(Depth, RimCenter);
        const FVector Patch = Center.ImpactPoint + Inward * (PatchDepth - Depth);
        const FVector Across = FVector::CrossProduct(FVector::UpVector, Inward) * (Radius * .4);
        const FVector Along = Inward * FMath::Min(Radius * .3, PatchDepth - 2.0);
        for (const FVector& Offset : {Across, -Across, Along, -Along})
        {
            FHitResult Foot;
            if (!Floor(Patch + Offset, TrimHeight, Foot)) return false;
        }
        return true;
    }

    double RestHeight(const FVector& Center) const
    {
        // A round capsule can rest higher than the floor directly beneath
        // its axis, e.g. against a raised strip on the inner edge of a rim.
        const FVector Base = Center + FVector::UpVector * Half;
        FHitResult Hit;
        if (World.SweepSingleByChannel(Hit, Base + FVector::UpVector * (TrimHeight + Clearance),
                Base - FVector::UpVector, FQuat::Identity, Channel,
                FCollisionShape::MakeCapsule(Radius, Half), Query, Response) && Stable(Hit))
            return FMath::Max(Hit.Location.Z - Half, Center.Z);
        return Center.Z;
    }
};

EGrabResult TryLanding(const FProbe& Probe, const FVector& Start, const FVector& Lip,
                       const FVector& Inward, double Gap, bool StandingJump, FLedge& Out)
{
    FVector Catch = Start + Inward * (Gap - WallClearance);
    // A tangent sweep at takeoff can hit the wall itself. Allow 5 mm of
    // skin here and on the vertical probe only. All motion uses the full body.
    constexpr double Skin = 0.5;
    if (!Catch.Equals(Start) && !Probe.Clear(Start, Catch, Skin))
    {
        if (Gap <= WallClearance) return EGrabResult::Blocked;
        // A lower shelf can prevent closing the gap to a higher lip.
        // Lift from the current position if the entire path is clear.
        Catch = Start;
    }

    EGrabResult Miss = EGrabResult::NoFooting;
    const FVector Side = FVector::CrossProduct(FVector::UpVector, Inward);
    const double FeetZ = Start.Z - Probe.Half;
    // Prefer a broad platform, then the center of a wall or a thinner rim.
    // Probe just past trim and slightly to either side of seams as fallbacks.
    const double Broad = Probe.Radius + 6.0;
    const FVector2D Candidates[] = {
        {Broad, 0}, {25, 0}, {16, 0}, {RimCenter, 0}, {4, 0},
        {Broad + 24, 0}, {Broad, 24}, {Broad, -24}
    };
    for (const FVector2D& Offset : Candidates)
    {
        FHitResult Landing;
        if (!Probe.Footprint(Lip + Inward * Offset.X + Side * Offset.Y, Inward, Offset.X, Landing)) continue;
        const bool Narrow = Offset.X < Broad;
        if (StandingJump && !Narrow) return EGrabResult::Direction;

        const FVector Center = Landing.ImpactPoint;
        const double Height = FMath::Max(Probe.RestHeight(Center), Lip.Z);
        if (Height - FeetZ > MaxRise)
        {
            if (Miss == EGrabResult::NoFooting) Miss = EGrabResult::TooHigh;
            continue;
        }
        if (Center.Z - FeetZ < MinRise) continue;
        const FVector Crest(Catch.X, Catch.Y, Height + Probe.Half + Clearance);
        const FVector End(Center.X, Center.Y, Crest.Z);
        if (!Probe.Clear(Catch, Crest, Skin) || !Probe.Clear(Crest, End))
        {
            Miss = EGrabResult::Blocked;
            continue;
        }
        if (Probe.CanStand(End))
        {
            Out = {Start, Catch, Crest, End, Lip, Inward, Center, Landing.GetComponent(),
                   {Crest.Z - Start.Z}, Narrow};
            return EGrabResult::Ready;
        }
    }
    return Miss;
}
}

EGrabResult ProbeLedge(ACharacter& Player, const FVector& Direction, FLedge& Out, bool StandingJump)
{
    const FProbe Probe(Player);
    const FVector Start = Player.GetActorLocation();
    const FVector Feet = Start - FVector::UpVector * Probe.Half;
    EGrabResult Miss = EGrabResult::NoEdge;
    TOptional<FVector> PreviousLip;
    // Spacing is smaller than the narrowest supported rim. Keep looking
    // after a failed candidate, as the first surface may be a low shelf.
    for (double Beyond : {12.0, 32.0, 52.0, 72.0, 92.0, 112.0})
    {
        const FVector Point = Feet + Direction * (Probe.Radius + Beyond);
        FHitResult Top;
        if (!Probe.Surface(Point + FVector::UpVector * (MaxRise + 3.0),
                           Point + FVector::UpVector * (MinRise - 1.0), Top)
            || !Probe.Movement.IsWalkable(Top)) continue;
        FHitResult Face;
        // On a chamfer, the first horizontal ray may hit the sloping top.
        // Look a little lower for an upright face without relaxing its angle.
        for (double Below : {5.0, 35.0})
        {
            const FVector Under = Top.ImpactPoint - FVector::UpVector * Below;
            if (!Probe.Surface(FVector(Start.X, Start.Y, Under.Z), Under, Face)
                || FMath::Abs(Face.ImpactNormal.Z) >= 0.3) continue;
            const FVector Inward = -Face.ImpactNormal.GetSafeNormal2D();
            const double Gap = FVector::DotProduct(Face.ImpactPoint - Start, Inward) - Probe.Radius;
            const double Facing = FVector::DotProduct(Direction, Inward);
            if (Gap > MaxGap && Miss == EGrabResult::NoEdge) Miss = EGrabResult::TooFar;
            if (!Reachable(Top.ImpactPoint.Z - Feet.Z, Gap, Face.ImpactNormal.Z, Facing)) break;
            if (StandingJump && (Gap > 12.0 || Facing < 0.86))
            {
                Miss = EGrabResult::Direction;
                break;
            }
            const FVector Lip(Face.ImpactPoint.X, Face.ImpactPoint.Y, Top.ImpactPoint.Z);
            if (PreviousLip.IsSet() && PreviousLip->Equals(Lip, 1.0)) break;
            PreviousLip = Lip;
            const auto Result = TryLanding(Probe, Start, Lip, Inward, Gap, StandingJump, Out);
            if (Result == EGrabResult::Ready) return Result;
            if (Miss != EGrabResult::Blocked) Miss = Result;
            break;
        }
    }
    if (Miss == EGrabResult::NoEdge)
    {
        FHitResult Face;
        const FVector High = Feet + FVector::UpVector * MaxRise;
        if (Probe.Surface(High, High + Direction * (Probe.Radius + MaxGap + 1.0), Face))
            return EGrabResult::TooHigh;
    }
    return Miss;
}

bool FLedge::StillSupported(ACharacter& Player) const
{
    // The capsule can touch nearby trim even after the landing is removed.
    // Recheck the original point underfoot as well as the game floor.
    const FProbe Probe(Player);
    FHitResult Hit;
    return Support.IsValid() && Probe.Floor(Footing, 7.0, Hit)
        && Hit.GetComponent() == Support.Get() && Probe.CanStand(End);
}

FVector FLedge::Position(double Time) const
{
    return FMath::Lerp(Start, Catch, Ease(Time / CatchTime))
        + (Crest - Catch) * Path.Lift(Time) + (End - Crest) * Path.Across(Time);
}

bool FLedge::Advance(ACharacter& Player, double From, double To) const
{
    if (!Player.GetActorLocation().Equals(Position(From), 2.0) || !StillSupported(Player))
        return false;
    auto Move = [&Player](const FVector& Target)
    {
        FHitResult Hit;
        Player.SetActorLocation(Target, true, &Hit, ETeleportType::None);
        return !Hit.bBlockingHit && Player.GetActorLocation().Equals(Target, 0.5);
    };
    // A long frame must still go around the corner, never diagonally through it.
    if (From < CatchTime && To > CatchTime && !Move(Catch)) return false;
    if (From < Path.CrestTime() && To > Path.CrestTime() && !Move(Crest)) return false;
    return Move(Position(To));
}
}
