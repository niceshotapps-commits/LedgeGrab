#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class ACharacter;
class USkeletalMeshComponent;
class USceneComponent;

namespace LedgeGrab
{
struct FLedge;
struct FPath;
UObject* ObjectField(UObject& Owner, FName Name);

class FReach
{
    struct FBinding
    {
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        FDelegateHandle Handle;
    };
    TArray<FBinding> Bindings;
    TWeakObjectPtr<USkeletalMeshComponent> FirstPerson;
    TWeakObjectPtr<USceneComponent> Camera;
    TArray<int32> ArmBones;
    FVector Applied = FVector::ZeroVector;
    FVector Wrist, Inward;
    double Weight = 0;
    double Drop = 0;
    void Pose(TWeakObjectPtr<USkeletalMeshComponent> Mesh);
    void LowerArms(USkeletalMeshComponent& Mesh, bool FreshPose);

public:
    void Update(const FPath& Path, double Time);
    void Attach(ACharacter& Player, const FLedge& Ledge);
    void Detach();
};
}
