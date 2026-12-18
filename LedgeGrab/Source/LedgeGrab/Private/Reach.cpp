#include "Reach.h"
#include "Ledge.h"
#include "Mantle.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "UObject/UnrealType.h"

namespace LedgeGrab
{
UObject* ObjectField(UObject& Owner, FName Name)
{
    const auto* Field = FindFProperty<FObjectPropertyBase>(Owner.GetClass(), Name);
    UObject* Value = Field ? Field->GetObjectPropertyValue_InContainer(&Owner) : nullptr;
    return IsValid(Value) ? Value : nullptr;
}

void FReach::Attach(ACharacter& Player, const FLedge& Ledge)
{
    Weight = 0;
    Inward = Ledge.Inward;
    const FVector Left = FVector::CrossProduct(Inward, FVector::UpVector);
    Wrist = Ledge.Lip + Left * 20.0 - Inward * 6.0 + FVector::UpVector * 5.0;
    // The first-person mesh also contains the legs. Move only the arm
    // chains and tool anchors, preserving the equipped item's animation.
    FirstPerson = Player.GetMesh();
    Camera = Cast<USceneComponent>(ObjectField(Player, TEXT("mCameraComponent")));
    if (auto* Mesh = FirstPerson.Get())
    {
        for (int32 Index = 0; Index < Mesh->GetNumBones(); ++Index)
        {
            const FName Bone = Mesh->GetBoneName(Index);
            if (Bone == TEXT("ArmBase") || Bone == TEXT("buildgun_Socket")
                || Mesh->BoneIsChildOf(Bone, TEXT("ArmBase")))
                ArmBones.Add(Index);
        }
    }
    auto* ThirdPerson = Cast<USkeletalMeshComponent>(ObjectField(Player, TEXT("mMesh3P")));
    for (auto* Mesh : {Player.GetMesh(), ThirdPerson})
    {
        if (!Mesh || Mesh->GetBoneIndex(TEXT("hand_l")) == INDEX_NONE) continue;
        const TWeakObjectPtr<USkeletalMeshComponent> Weak(Mesh);
        const auto Delegate = FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateRaw(
            this, &FReach::Pose, Weak);
        Bindings.Add(FBinding{Weak, Mesh->RegisterOnBoneTransformsFinalizedDelegate(Delegate)});
    }
}

void FReach::Update(const FPath& Path, double Time)
{
    Weight = Path.Grip(Time);
    Drop = Path.HandDrop(Time);
    if (auto* Mesh = FirstPerson.Get()) LowerArms(*Mesh, false);
}

void FReach::LowerArms(USkeletalMeshComponent& Mesh, bool FreshPose)
{
    // A freshly evaluated pose has no offset. Between evaluations, apply
    // only the difference so stalled animation frames never accumulate drift.
    const FVector Up = Camera.IsValid() ? Camera->GetUpVector() : FVector::UpVector;
    const FVector Desired = Mesh.GetComponentTransform().InverseTransformVector(-Up * Drop);
    const FVector Delta = FreshPose ? Desired : Desired - Applied;
    Applied = Desired;
    if (Delta.IsNearlyZero()) return;

    auto& Bones = const_cast<TArray<FTransform>&>(Mesh.GetComponentSpaceTransforms());
    for (int32 Index : ArmBones)
        if (Bones.IsValidIndex(Index)) Bones[Index].AddToTranslation(Delta);
    // Unreal updates socket attachments after its finalize callback. Our
    // post-tick update also needs to move them in the current frame.
    if (!FreshPose)
    {
        Mesh.UpdateChildTransforms(EUpdateTransformFlags::OnlyUpdateIfUsingSocket);
        Mesh.MarkRenderDynamicDataDirty();
    }
}

void FReach::Detach()
{
    Drop = 0;
    if (auto* Mesh = FirstPerson.Get()) LowerArms(*Mesh, false);
    FirstPerson.Reset();
    Camera.Reset();
    Applied = FVector::ZeroVector;
    ArmBones.Reset();
    for (const auto& Binding : Bindings)
        if (auto* Mesh = Binding.Mesh.Get())
            Mesh->UnregisterOnBoneTransformsFinalizedDelegate(Binding.Handle);
    Bindings.Reset();
    Weight = 0;
}

void FReach::Pose(TWeakObjectPtr<USkeletalMeshComponent> Weak)
{
    if (!IsInGameThread()) return;
    auto* Mesh = Weak.Get();
    if (!Mesh) return;
    if (Mesh == FirstPerson.Get())
    {
        LowerArms(*Mesh, true);
        return;
    }
    if (Weight <= 0 || !Mesh->IsVisible()) return;

    // FinalizeBoneTransform has already swapped the buffers. The editable
    // buffer is now next frame's. Adjust this non-const component's current
    // pose here, after parallel evaluation and before it goes to the renderer.
    auto& Bones = const_cast<TArray<FTransform>&>(Mesh->GetComponentSpaceTransforms());
    const int32 Arm = Mesh->GetBoneIndex(TEXT("upperarm_l"));
    const int32 Elbow = Mesh->GetBoneIndex(TEXT("lowerarm_l"));
    const int32 Hand = Mesh->GetBoneIndex(TEXT("hand_l"));
    if (!Bones.IsValidIndex(Arm) || !Bones.IsValidIndex(Elbow) || !Bones.IsValidIndex(Hand)) return;

    const FTransform& World = Mesh->GetComponentTransform();
    auto Point = [&Bones](int32 Index) { return Bones[Index].GetTranslation(); };
    const FVector Shoulder = Point(Arm);
    const double A = FVector::Distance(Shoulder, Point(Elbow));
    const double B = FVector::Distance(Point(Elbow), Point(Hand));
    if (A < 2 || B < 2) return;

    // Two-link inverse kinematics. Keep the elbow out and below the wrist.
    // Clamp at full extension so low ledges never stretch the arm.
    const FVector Offset = World.InverseTransformPosition(Wrist) - Shoulder;
    const FVector Axis = Offset.GetSafeNormal();
    if (Axis.IsNearlyZero()) return;
    const double Distance = FMath::Clamp(Offset.Size(), FMath::Abs(A - B) + 1.0, A + B - 1.0);
    const double Along = (A*A - B*B + Distance*Distance) / (2.0 * Distance);
    const FVector Left = FVector::CrossProduct(Inward, FVector::UpVector);
    const FVector Pole = World.InverseTransformVectorNoScale(Left * 0.8 - FVector::UpVector);
    const FVector Bend = FVector::VectorPlaneProject(Pole, Axis).GetSafeNormal();
    if (Bend.IsNearlyZero()) return;
    const FVector Joint = Shoulder + Axis * Along + Bend * FMath::Sqrt(FMath::Max(0.0, A*A - Along*Along));
    const FVector Target = Shoulder + Axis * Distance;

    auto RotateChain = [&](int32 Root, const FQuat& Change)
    {
        const FQuat Turn = FQuat::Slerp(FQuat::Identity, Change, Weight).GetNormalized();
        const FVector Pivot = Point(Root);
        const FName Parent = Mesh->GetBoneName(Root);
        for (int32 i = Root; i < Bones.Num(); ++i)
        {
            if (i != Root && !Mesh->BoneIsChildOf(Mesh->GetBoneName(i), Parent)) continue;
            Bones[i].SetTranslation(Pivot + Turn.RotateVector(Point(i) - Pivot));
            Bones[i].SetRotation((Turn * Bones[i].GetRotation()).GetNormalized());
        }
    };
    RotateChain(Arm, FQuat::FindBetweenVectors(Point(Elbow) - Shoulder, Joint - Shoulder));
    RotateChain(Elbow, FQuat::FindBetweenVectors(Point(Hand) - Point(Elbow), Target - Point(Elbow)));

    // Point the fingers over the rim and put the thumb toward the center.
    const int32 Index = Mesh->GetBoneIndex(TEXT("index_01_l"));
    const int32 Pinky = Mesh->GetBoneIndex(TEXT("pinky_01_l"));
    if (!Bones.IsValidIndex(Index) || !Bones.IsValidIndex(Pinky)) return;
    const FVector Across = Point(Index) - Point(Pinky);
    const FVector Fingers = (Point(Index) + Point(Pinky)) * 0.5 - Point(Hand);
    if (FVector::CrossProduct(Fingers, Across).IsNearlyZero()) return;
    const FQuat Palm = FRotationMatrix::MakeFromXY(Fingers, Across).ToQuat();
    const FQuat Flat = FRotationMatrix::MakeFromXY(
        World.InverseTransformVectorNoScale(Inward),
        World.InverseTransformVectorNoScale(-Left)).ToQuat();
    RotateChain(Hand, Flat * Palm.Inverse());
}
}
