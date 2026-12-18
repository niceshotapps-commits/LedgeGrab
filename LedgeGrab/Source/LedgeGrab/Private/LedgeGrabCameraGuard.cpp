#include "LedgeGrabCameraGuard.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

ULedgeGrabCameraGuard::ULedgeGrabCameraGuard(const FObjectInitializer& Init)
    : Super(Init)
{
    Priority = 250; // after head bob and camera shakes
}

bool ULedgeGrabCameraGuard::ModifyCamera(float DeltaTime, FMinimalViewInfo& View)
{
    ACharacter* Player = Pioneer.Get();
    if (Player && CameraOwner && CameraOwner->GetViewTarget() == Player)
        Protect(*Player, View);
    return false; // allow any later camera modifiers to run
}

bool ULedgeGrabCameraGuard::Protect(ACharacter& Player, FMinimalViewInfo& View)
{
    auto* Capsule = Player.GetCapsuleComponent();
    if (!Capsule || !Capsule->IsQueryCollisionEnabled() || View.ProjectionMode != ECameraProjectionMode::Perspective)
        return false;
    const FVector Body = Capsule->GetComponentLocation();
    const FVector Offset = View.Location - Body;
    const double Radius = Capsule->GetScaledCapsuleRadius();
    if (Offset.SizeSquared2D() > FMath::Square(Radius * 1.5)
        || FMath::Abs(Offset.Z) > Capsule->GetScaledCapsuleHalfHeight()) return false;
    UFunction* Check = Player.FindFunction(TEXT("IsFirstPerson"));
    if (!Check || Check->ParmsSize != sizeof(bool)) return false;
    bool FirstPerson = false;
    Player.ProcessEvent(Check, &FirstPerson);
    if (!FirstPerson) return false;

    // Enclose the near-plane corners, not just the camera origin. The stock
    // eye is 29 cm forward in a 40 cm capsule with a 10 cm near plane.
    const double Near = View.GetFinalPerspectiveNearClipPlane();
    const double Width = Near * FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(View.FOV, 30.f, 140.f) * 0.5));
    const double Height = Width / FMath::Max(View.AspectRatio, 1.f);
    const double Guard = FMath::Min(Radius - 1.0, FVector(Near, Width, Height).Size() + 2.0);
    if (Offset.Size2D() + Guard < Radius) return false;
    const FVector Start(Body.X, Body.Y, View.Location.Z);
    FHitResult Hit;
    if (!Player.GetWorld()->SweepSingleByChannel(Hit, Start, View.Location, FQuat::Identity,
            Capsule->GetCollisionObjectType(), FCollisionShape::MakeSphere(Guard),
            FCollisionQueryParams(SCENE_QUERY_STAT(LedgeGrabCamera), false, &Player),
            FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()))
        || Hit.bStartPenetrating || FMath::Abs(Hit.ImpactNormal.Z) > 0.7) return false;

    // Only the final rendered eye moves. Never change the spring arm, global
    // near plane, collision settings, or the actor's location.
    View.Location = Hit.Location;
    return true;
}
