// Only copied into the isolated -SmokeTest build, never into the release DLL.
#define LEDGE_GRAB_SMOKE 1
#include "Engine/Engine.h"
#include "Engine/AssetManager.h"
#include "GameFramework/GameUserSettings.h"
#include "Blueprint/UserWidget.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectIterator.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformMisc.h"

static void RunLedgeSmoke(const FActorsInitializedParams& Params)
{
    using namespace LedgeGrab;
    auto FindLedge = [](ACharacter& Player, const FVector& Direction, FLedge& Out)
    {
        return ProbeLedge(Player, Direction, Out, false) == EGrabResult::Ready;
    };
    UWorld& World = *Params.World;
    if (!FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabTest"))) return;
    static bool Done = false;
    if (Done || !World.IsGameWorld() || !World.GetMapName().Contains(TEXT("Menu")) || !World.GetPhysicsScene()) return;
    Done = true; UE_LOG(LogLedgeGrab, Display, TEXT("Smoke test starting"));
    int32 Failures = 0;
    auto Expect = [&](bool Pass, const TCHAR* Label)
    {
        if (!Pass) Failures++;
        UE_LOG(LogLedgeGrab, Display, TEXT("Test %s: %s"), Pass ? TEXT("PASS") : TEXT("FAIL"), Label);
    };

    auto* Manager = GEngine->GetGameUserSettings();
    auto* Interface = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGOptionInterface"));
    auto* Item = UAssetManager::Get().GetPrimaryAssetObject(
        FPrimaryAssetId(TEXT("FGUserSetting"), TEXT("US_LedgeGrab")));
    auto OptionEvent = [&](FName Method, void* Args = nullptr)
    {
        if (Interface && Manager && Manager->GetClass()->ImplementsInterface(Interface))
            if (auto* Fn = Interface->FindFunctionByName(Method)) Manager->ProcessEvent(Fn, Args);
    };
    struct FBoolOption { FString Name = TEXT("LedgeGrab.Enabled"); bool Value = false; };
    auto Checked = [&]()
    {
        FBoolOption Args;
        OptionEvent(TEXT("GetBoolUIDisplayValue"), &Args);
        return Args.Value;
    };

    auto ApplyEnabled = [&](bool Value)
    {
        FBoolOption Change;
        Change.Value = Value;
        OptionEvent(TEXT("SetBoolOptionValue"), &Change);
        OptionEvent(TEXT("ApplyChanges"));
        return Checked() == Value && IsEnabled() == Value;
    };

    const bool Reload = FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabReload"));
    if (Reload)
    {
        Expect(Item && !Checked() && !IsEnabled(), TEXT("disabled option survives a game restart"));
        Expect(ApplyEnabled(true), TEXT("Gameplay option can re-enable after a restart"));
        UE_LOG(LogLedgeGrab, Display, TEXT("Reload complete, %d failures"), Failures);
        GLog->Flush();
        FPlatformMisc::RequestExit(true);
        return;
    }
    Expect(Item && IsEnabled() && Checked(), TEXT("Ledge Grab defaults to enabled in Options"));

    // Ask the native menu to build the actual settings rows in the test world.
    auto FindRow = [&]() -> UUserWidget*
    {
        auto* Settings = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGOptionsSettings"));
        auto* Prop = Settings ? FindFProperty<FSoftClassProperty>(Settings, TEXT("mOptionRowWidgetClass")) : nullptr;
        auto* Fn = Interface ? Interface->FindFunctionByName(TEXT("GetCategorizedSettingWidgets")) : nullptr;
        if (!Item || !Prop || !Fn) return nullptr;
        auto* RowClass = Cast<UClass>(Prop->GetPropertyValue_InContainer(Settings->GetDefaultObject()).LoadSynchronous());
        auto* OwnerWidget = RowClass ? CreateWidget<UUserWidget>(&World, RowClass) : nullptr;
        auto* WorldArg = FindFProperty<FObjectPropertyBase>(Fn, TEXT("worldContext"));
        auto* OwnerArg = FindFProperty<FObjectPropertyBase>(Fn, TEXT("owningWidget"));
        if (!OwnerWidget || !WorldArg || !OwnerArg) return nullptr;
        FStructOnScope Scope(Fn);
        auto* Buffer = Scope.GetStructMemory();
        WorldArg->SetObjectPropertyValue_InContainer(Buffer, &World);
        OwnerArg->SetObjectPropertyValue_InContainer(Buffer, OwnerWidget);
        Manager->ProcessEvent(Fn, Buffer);
        UUserWidget* Found = nullptr;
        for (TObjectIterator<UUserWidget> Row; Row; ++Row)
        {
            if (!Row->IsA(RowClass) || ObjectField(**Row, TEXT("mUserSetting")) != Item) continue;
            if (Found) return nullptr;
            Found = *Row;
        }
        return Found;
    };
    auto* Row = FindRow();
    Expect(Row && ObjectField(*Row, TEXT("mValueControllerWidget")), TEXT("one native option row with a value control"));
    FBoolOption Off;
    OptionEvent(TEXT("SetBoolOptionValue"), &Off);
    Expect(!Checked() && IsEnabled(), TEXT("pending checkbox leaves gameplay active"));
    OptionEvent(TEXT("RevertUnsavedChanges"));
    Expect(Checked() && IsEnabled(), TEXT("cancel restores the checkbox"));
    Expect(ApplyEnabled(false), TEXT("applying the menu disables grabbing"));
    Expect(ApplyEnabled(true), TEXT("applying the menu re-enables grabbing"));

    UClass* Pioneer = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGCharacterPlayer"));
    auto* Defaults = Pioneer ? Pioneer->GetDefaultObject<ACharacter>() : nullptr;
    Expect(Defaults && Defaults->FindFunction(TEXT("IsAliveAndWell"))
        && Defaults->FindFunction(TEXT("IsRagdolled")), TEXT("Pioneer movement guards"));

    const FVector Origin(21000, 21000, 36000);
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Pawn = World.SpawnActor<ACharacter>(ACharacter::StaticClass(), Origin, FRotator::ZeroRotator, Spawn);
    Expect(Pawn != nullptr, TEXT("character spawned"));
    if (Pawn)
    {
        auto Box = [&](FVector Center, FVector Extent)
        {
            auto* Obstacle = World.SpawnActor<AActor>();
            auto* Shape = NewObject<UBoxComponent>(Obstacle);
            Obstacle->SetRootComponent(Shape);
            Shape->SetBoxExtent(Extent);
            Shape->SetCollisionProfileName(TEXT("BlockAll"));
            Shape->SetWorldLocation(Origin + Center);
            Shape->RegisterComponent();
            return Shape;
        };
        auto* Capsule = Pawn->GetCapsuleComponent();
        Capsule->SetCapsuleSize(40, 90);
        Pawn->GetCharacterMovement()->DisableMovement();
        auto* Platform = Box({160, 0, -50}, {100, 160, 50});
        const FVector Forward = FVector::ForwardVector;
        FLedge Ledge{};
        bool Found = FindLedge(*Pawn, Forward, Ledge);
        Expect(Found, TEXT("reachable 90 cm platform with 20 cm gap"));
        if (Found)
        {
            Expect(Ledge.Advance(*Pawn, 0, CatchTime) && Pawn->GetActorLocation().Equals(Origin + FVector(10,0,0)),
                   TEXT("brief catch closes gap at arm height"));
            Expect(Ledge.Advance(*Pawn, CatchTime, 0.19) && Pawn->GetActorLocation().X == Ledge.Catch.X,
                   TEXT("vertical lift"));
            Expect(Ledge.Advance(*Pawn, .19, 1) && Pawn->GetActorLocation().Equals(Ledge.End, .1),
                   TEXT("swept finish across crest during long frame"));
            Pawn->SetActorLocation(Origin);
            auto* Ceiling = Box({60, 0, 155}, {120, 120, 10});
            FLedge Blocked{};
            Expect(!FindLedge(*Pawn, Forward, Blocked), TEXT("low ceiling rejected"));
            Expect(!Ledge.Advance(*Pawn, 0, 1) && Pawn->GetActorLocation().Z <= Origin.Z + 56,
                   TEXT("new obstacle interrupts pull without clipping"));
            Ceiling->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Pawn->SetActorLocation(Origin);
            Platform->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Expect(!Ledge.Advance(*Pawn, 0, .1), TEXT("missing support cancels pull"));
            Platform->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Platform->SetBoxExtent({100, 10, 50});
            Expect(!FindLedge(*Pawn, Forward, Blocked), TEXT("thin rail rejected"));
            Platform->SetBoxExtent({8, 160, 50});
            Platform->SetWorldLocation(Origin + FVector(68, 0, -50));
            Expect(ProbeLedge(*Pawn, Forward, Blocked, false) == EGrabResult::NoFooting,
                   TEXT("a thin lip with nothing behind it is not a landing"));
            // A short raised strip, a lower deck and a seam straight ahead.
            // The landing needs an offset both sideways and down from the lip.
            auto* Left = Box({156, -84, -65}, {80, 80, 50});
            auto* Right = Box({156, 84, -65}, {80, 80, 50});
            FLedge Offset{};
            Expect(FindLedge(*Pawn, Forward, Offset) && FMath::Abs(Offset.End.Y - Origin.Y) > 10
                   && Offset.Advance(*Pawn, 0, 1), TEXT("find a walkable spot beside a seam behind raised trim"));
            Left->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Right->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Expect(!Offset.StillSupported(*Pawn), TEXT("a remaining lip cannot replace a missing landing"));
            Pawn->SetActorLocation(Origin);
            Platform->SetWorldLocation(Origin + FVector(160, 0, -50));
            Platform->SetBoxExtent({100, 160, 50});
            Pawn->SetActorLocation(Origin + FVector(20,0,0));
            Expect(FindLedge(*Pawn, Forward, Blocked) && Blocked.Advance(*Pawn, 0, 1)
                && Pawn->GetActorLocation().Equals(Blocked.End, .5),
                TEXT("capsule touching wall can catch and finish"));
            Pawn->SetActorLocation(Origin - FVector(60,0,0));
            Expect(!FindLedge(*Pawn, Forward, Blocked), TEXT("large horizontal miss rejected"));
            Pawn->SetActorLocation(Origin - FVector(0,0,100));
            Expect(!FindLedge(*Pawn, Forward, Blocked), TEXT("high wall rejected"));
            Pawn->SetActorLocation(Origin);
            auto* Mesh = Pawn->GetMesh();
            auto* Asset = LoadObject<USkeletalMesh>(nullptr,
                TEXT("/Game/FactoryGame/Character/Player/Mesh/SK_Pioneer_1P_01.SK_Pioneer_1P_01"));
            Expect(Asset != nullptr, TEXT("first person mesh loaded"));
            if (Asset)
            {
                Mesh->SetSkeletalMesh(Asset);
                Mesh->RefreshBoneTransforms();
                const int32 Hand = Mesh->GetBoneIndex(TEXT("hand_l"));
                if (Mesh->GetComponentSpaceTransforms().IsValidIndex(Hand))
                {
                    auto* Tool = NewObject<USceneComponent>(Pawn);
                    Tool->SetupAttachment(Mesh, TEXT("equipmentSocket"));
                    Tool->RegisterComponent();
                    const FVector LeftHand = Mesh->GetSocketLocation(TEXT("hand_l"));
                    const FVector RightHand = Mesh->GetSocketLocation(TEXT("hand_r"));
                    const FVector Grip = Tool->GetComponentLocation();
                    const FVector Foot = Mesh->GetSocketLocation(TEXT("foot_l"));
                    FReach Reach;
                    Reach.Attach(*Pawn, Ledge);
                    const double Crest = Ledge.Path.CrestTime();
                    auto CheckPose = [&](double Drop)
                    {
                        const FVector Offset = FVector::UpVector * Drop;
                        return Mesh->GetSocketLocation(TEXT("hand_l")).Equals(LeftHand - Offset, .01)
                            && Mesh->GetSocketLocation(TEXT("hand_r")).Equals(RightHand - Offset, .01)
                            && Tool->GetComponentLocation().Equals(Grip - Offset, .01)
                            && Mesh->GetSocketLocation(TEXT("foot_l")).Equals(Foot, .01);
                    };
                    Reach.Update(Ledge.Path, (CatchTime + Crest) / 2);
                    Expect(CheckPose(15), TEXT("both hands and equipped tool lower together halfway through lift"));
                    Mesh->RefreshBoneTransforms();
                    Expect(CheckPose(15), TEXT("arm offset survives animation refresh without drifting"));
                    Reach.Update(Ledge.Path, Crest);
                    Expect(CheckPose(30), TEXT("hands and tool reach full drop at crest"));
                    Reach.Update(Ledge.Path, Crest + CrossTime / 2);
                    Expect(CheckPose(15), TEXT("hands and tool rise on crossing"));
                    Reach.Update(Ledge.Path, Ledge.Path.EndTime());
                    Expect(CheckPose(0), TEXT("pull-up ends in the equipped pose"));
                    Reach.Update(Ledge.Path, Crest);
                    Reach.Detach();
                    Expect(CheckPose(0), TEXT("interruption restores both hands and tool without waiting for animation"));
                    Tool->DestroyComponent();
                }
                else Expect(false, TEXT("left hand bone"));
            }
        }
        Pawn->Destroy();
        Platform->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        auto* Foundation = LoadObject<UStaticMesh>(nullptr,
            TEXT("/Game/FactoryGame/Buildable/Building/Foundation/FicsitSet/SM_Foundation_FicsitSet_8x2_01.SM_Foundation_FicsitSet_8x2_01"));
        Expect(Foundation != nullptr, TEXT("2 m FICSIT foundation mesh loaded"));
        if (Foundation)
        {
            auto* Actor = World.SpawnActor<AActor>();
            auto* Surface = NewObject<UStaticMeshComponent>(Actor);
            Actor->SetRootComponent(Surface);
            Surface->SetStaticMesh(Foundation);
            Surface->SetCollisionProfileName(TEXT("BlockAll"));
            const FBox Bounds = Foundation->GetBoundingBox();
            Surface->SetWorldLocation(Origin + FVector(60 - Bounds.Min.X, 0, -Bounds.Max.Z));
            Surface->RegisterComponent();
        }
        auto* Class = LoadClass<ACharacter>(nullptr,
            TEXT("/Game/FactoryGame/Character/Player/Char_Player.Char_Player_C"));
        auto* Test = Class ? World.SpawnActor<ACharacter>(Class, Origin, FRotator::ZeroRotator, Spawn) : nullptr;
        Expect(Test && Test->IsA(Pioneer), TEXT("spawn Pioneer blueprint"));
        if (Test)
        {
            FClimber Climber;
            auto* Move = Test->GetCharacterMovement();
            auto* Body = Test->GetCapsuleComponent();
            UE_LOG(LogLedgeGrab, Display, TEXT("Pioneer radius %.1f half-height %.1f"),
                Body->GetScaledCapsuleRadius(), Body->GetScaledCapsuleHalfHeight());
            Expect(CanClimb(*Test), TEXT("Pioneer is eligible for climbing"));
            FLedge FoundationLedge{};
            Expect(FindLedge(*Test, Forward, FoundationLedge), TEXT("Pioneer detects FICSIT foundation"));
            Move->SetMovementMode(MOVE_Walking);
            Climber.Tick(Test, .016);
            Test->bPressedJump = true;
            Test->CheckJumpInput(.016f);
            const double Height = Move->GetMaxJumpHeight();
            UE_LOG(LogLedgeGrab, Display, TEXT("Default jump VZ %.2f G %.2f apex %.2f hold %.2f"),
                   Move->Velocity.Z, Move->GetGravityZ(), Height, Test->GetJumpMaxHoldTime());
            if (auto* Camera = Cast<UCameraComponent>(ObjectField(*Test, TEXT("mCameraComponent"))))
                UE_LOG(LogLedgeGrab, Display, TEXT("Camera at %s relative %s near clip %.1f"),
                       *(Camera->GetComponentLocation() - Origin).ToString(),
                       *Camera->GetRelativeLocation().ToString(), GNearClippingPlane);
            if (auto* Arm = Cast<USpringArmComponent>(ObjectField(*Test, TEXT("mSpringArmComponent"))))
                UE_LOG(LogLedgeGrab, Display, TEXT("Arm at %s length %.1f socket %s target %s"),
                       *(Arm->GetComponentLocation() - Origin).ToString(), Arm->TargetArmLength,
                       *Arm->SocketOffset.ToString(), *Arm->TargetOffset.ToString());
            Expect(Move->IsFalling() && Move->Velocity.Z > 0 && Test->JumpCurrentCount > 0,
                   TEXT("real jump arms the rescue window"));
            Test->StopJumping();
            Climber.Tick(Test, .016);
            Move->Velocity.Z = -50;
            Climber.Tick(Test, .016);
            Expect(Move->IsFalling(), TEXT("no catch with no input"));
            Test->AddMovementInput(Forward, 1, true);
            Test->ConsumeMovementInputVector();
            Climber.Tick(Test, .016);
            Expect(Move->MovementMode == MOVE_None, TEXT("forward input starts a catch"));
            for (int Frame = 0; Frame < 55; Frame++)
                Climber.Tick(Test, 1.0 / 60.0);
            Expect(Move->IsFalling() && Test->GetActorLocation().X > Origin.X + 60
                && Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                TEXT("Pioneer clears ledge and returns to normal physics"));
            Test->SetActorLocation(Origin);
            Move->SetMovementMode(MOVE_Walking);
            Climber.Tick(Test, .016);
            Move->SetMovementMode(MOVE_Falling);
            Test->JumpCurrentCount = 1;
            Move->Velocity.Z = 400;
            Climber.Tick(Test, .016);
            Move->Velocity.Z = -50;
            Climber.Tick(Test, .016);
            Expect(Move->MovementMode == MOVE_None, TEXT("second jump can catch again"));
            Move->bWantsToCrouch = true;
            Climber.Tick(Test, .016);
            Expect(Move->IsFalling(), TEXT("crouch releases movement lock"));
            Climber.Reset();
            Move->bWantsToCrouch = false;
            // A spawned, unpossessed Pioneer starts with ECM_None. Exercise the
            // same guard that the real controller runs in first-person mode.
            auto SetView = [&](const TCHAR* Name)
            {
                auto* Field = FindFProperty<FEnumProperty>(Class, TEXT("mCurrentCameraMode"));
                if (!Field) return false;
                const int64 Value = Field->GetEnum()->GetValueByNameString(Name);
                if (Value == INDEX_NONE) return false;
                Field->GetUnderlyingProperty()->SetIntPropertyValue(
                    Field->ContainerPtrToValuePtr<void>(Test), Value);
                return true;
            };
            auto JumpAt = [&](FVector Start, bool Walking, double Speed = 0, float Step = 1.f / 30.f)
            {
                Climber.Reset();
                Test->SetActorLocation(Start);
                Move->SetMovementMode(MOVE_Walking);
                Test->ConsumeMovementInputVector();
                Climber.Tick(Test, .016);
                Test->bPressedJump = true;
                Test->CheckJumpInput(.016f);
                Test->StopJumping();
                Move->Velocity.X = Speed;
                Climber.Tick(Test, .016);
                // Use the game's falling physics, including collision response.
                Move->bRunPhysicsWithNoController = true;
                for (int Frame = 0; Frame * Step < 1.8 && Move->IsFalling(); Frame++)
                {
                    Move->StartNewPhysics(Step, 0);
                    if (Walking) Test->AddMovementInput(Forward, 1, true);
                    Test->ConsumeMovementInputVector();
                    Climber.Tick(Test, Step);
                }
            };
            // A disabled mod must not latch, even on a previously verified jump.
            Expect(ApplyEnabled(false), TEXT("turn off through Gameplay options"));
            JumpAt(Origin, true);
            Expect(Move->MovementMode != MOVE_None, TEXT("disabled grab leaves jump under game control"));
            Expect(ApplyEnabled(true), TEXT("turn back on"));
            JumpAt(Origin, true);
            Expect(Move->MovementMode == MOVE_None, TEXT("re-enabled jump can grab again"));
            Climber.Tick(Test, .2);
            Expect(ApplyEnabled(false), TEXT("disable through Options while climbing"));
            Climber.Tick(Test, .016);
            Expect(Move->IsFalling() && !IsEnabled(), TEXT("disabling in Options releases an active pull-up"));
            Expect(ApplyEnabled(true), TEXT("restore the option for remaining checks"));
            Climber.Reset();
            const TCHAR* WallPaths[] = {
                TEXT("/Game/FactoryGame/Buildable/Building/Wall/FicsitWallSet/SM_WallSet_Orange_8x4.SM_WallSet_Orange_8x4"),
                TEXT("/Game/FactoryGame/Buildable/Building/Wall/ConcreteWallSet/SM_WallSet_Concrete_8x4.SM_WallSet_Concrete_8x4")
            };
            for (const auto* WallPath : WallPaths)
            {
                auto* Wall = LoadObject<UStaticMesh>(nullptr, WallPath);
                Expect(Wall != nullptr, TEXT("4 m wall mesh loaded"));
                if (!Wall) continue;
                auto* Actor = World.SpawnActor<AActor>();
                auto* Surface = NewObject<UStaticMeshComponent>(Actor);
                Actor->SetRootComponent(Surface);
                Surface->SetStaticMesh(Wall);
                Surface->SetCollisionProfileName(TEXT("BlockAll"));
                const FBox Bounds = Wall->GetBoundingBox();
                const FVector Ground = Origin + FVector(0,2000,0);
                const FRotator Rotation(0, Bounds.GetSize().X > Bounds.GetSize().Y ? 90 : 0, 0);
                const double Depth = FMath::Min(Bounds.GetSize().X, Bounds.GetSize().Y);
                Surface->SetWorldRotation(Rotation);
                Surface->SetWorldLocation(Ground + FVector(Depth / 2, 0, 200) - Rotation.RotateVector(Bounds.GetCenter()));
                Surface->RegisterComponent();
                FHitResult Front, Back, Top;
                const FVector Mid = Ground + FVector(0,0,200);
                auto Trace = [&](FHitResult& Hit, FVector A, FVector B)
                {
                    return World.LineTraceSingleByChannel(Hit,A,B,ECC_Pawn,FCollisionQueryParams(NAME_None,false,Test));
                };
                Trace(Front, Mid - Forward * 100, Mid + Forward * 150);
                Trace(Back, Mid + Forward * 150, Mid - Forward * 100);
                Trace(Top, Ground + FVector(Depth/2,0,500), Mid + Forward * Depth/2);
                UE_LOG(LogLedgeGrab, Display, TEXT("Wall %s size %s collision X %.1f..%.1f top Z %.1f"),
                    *Wall->GetName(), *Bounds.GetSize().ToString(), Front.ImpactPoint.X - Ground.X,
                    Back.ImpactPoint.X - Ground.X, Top.ImpactPoint.Z - Ground.Z);
                const FVector Start = Ground + FVector(Front.ImpactPoint.X - Ground.X - Body->GetScaledCapsuleRadius() - .2,0,Body->GetScaledCapsuleHalfHeight());
                Test->SetActorLocation(Start);
                FMinimalViewInfo Eye;
                Eye.Location = Start + FVector(29,0,64);
                Eye.Rotation = FRotator::ZeroRotator;
                Eye.FOV = 100;
                Expect(SetView(TEXT("ECM_ThirdPerson")) && !ULedgeGrabCameraGuard::Protect(*Test, Eye),
                    TEXT("third-person mode ignores guard even close to a wall"));
                Expect(SetView(TEXT("ECM_FirstPerson")), TEXT("first-person camera mode set"));
                const bool Adjusted = ULedgeGrabCameraGuard::Protect(*Test, Eye);
                UE_LOG(LogLedgeGrab, Display, TEXT("Guard adjusted %d camera X now %.1f"), Adjusted, Eye.Location.X - Start.X);
                Expect(Adjusted && Eye.Location.X < Start.X + 24 && Start.Equals(Test->GetActorLocation()),
                    TEXT("first person near plane clears wall without moving player"));
                Eye.Location = Start + FVector(45,0,64);
                Expect(ULedgeGrabCameraGuard::Protect(*Test, Eye) && Eye.Location.X < Front.ImpactPoint.X - 15,
                    TEXT("camera extending through the face moves back to the clear side"));
                Eye.Location = Start + FVector(-300,0,64);
                Expect(!ULedgeGrabCameraGuard::Protect(*Test, Eye), TEXT("distant camera unchanged"));
                Test->SetActorLocation(Start - Forward * 100);
                Eye.Location = Test->GetActorLocation() + FVector(29,0,64);
                Expect(!ULedgeGrabCameraGuard::Protect(*Test, Eye), TEXT("clear camera unchanged"));

                Test->SetActorLocation(Start + FVector::UpVector * Height);
                FLedge WallLedge{};
                Expect(FindLedge(*Test, Forward, WallLedge) && WallLedge.Narrow, TEXT("ordinary jump reaches a single wall"));
                Test->SetActorLocation(Start + FVector::UpVector * Height - Forward * 24);
                Expect(ProbeLedge(*Test, Forward, WallLedge, true) == EGrabResult::Direction,
                       TEXT("standing jump cannot pull a distant player forward"));
                Test->SetActorLocation(Start + FVector::UpVector * Height);
                auto* Stacked = Box(Ground - Origin + FVector(25,0,600), FVector(25,400,200));
                Expect(ProbeLedge(*Test, Forward, WallLedge, false) == EGrabResult::TooHigh,
                       TEXT("stacked wall reports out of reach"));
                Stacked->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                for (double Gap : {0.0, 10.0, 30.0, 47.0})
                {
                    Test->SetActorLocation(Start + FVector::UpVector * Height - Forward * Gap);
                    Expect(FindLedge(*Test, Forward, WallLedge) && WallLedge.Narrow &&
                           WallLedge.Advance(*Test, 0, 1) &&
                           FMath::Abs(Test->GetActorLocation().X - Ground.X - Depth / 2) < 1.0,
                           TEXT("variable approach gap lands at center of wall"));
                }
                for (bool Walking : {false, true})
                {
                    JumpAt(Start, Walking, 0, Walking ? 1.f / 30.f : 1.f / 60.f);
                    Expect(Move->MovementMode == MOVE_None, Walking ? TEXT("forward jump grabs wall") : TEXT("standing jump grabs wall"));
                    for (int Frame = 0; Frame < 55; Frame++)
                        Climber.Tick(Test, 1.0 / 60.0);
                    Expect(Move->IsFalling() && Test->GetActorLocation().Z > Ground.Z + 495
                           && FMath::Abs(Test->GetActorLocation().X - Ground.X - Depth / 2) < 1.0,
                           TEXT("wall pull-up completes and releases movement"));
                    FFindFloorResult Floor;
                    Move->FindFloor(Test->GetActorLocation(), Floor, false);
                    Expect(Floor.IsWalkableFloor() && Floor.HitResult.GetComponent() == Surface,
                           TEXT("game finds a walkable floor on top of wall"));
                    Climber.Reset();
                }
                Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            // Load the shipped collision geometry in isolation. From each side
            // sweep the real Pioneer inward to determine the approach position.
            const TCHAR* Machines[] = {
                TEXT("/Game/FactoryGame/Buildable/Factory/CentralStorage/Mesh/SM_CentralStorage_01.SM_CentralStorage_01"),
                TEXT("/Game/FactoryGame/Buildable/Factory/StorageContainerMk1/Mesh/StorageContainerMk1_static.StorageContainerMk1_static"),
                TEXT("/Game/FactoryGame/Buildable/Factory/CA_Splitter/Mesh/SM_Splitter_01.SM_Splitter_01")
            };
            for (const auto* MachinePath : Machines)
            {
                auto* Machine = LoadObject<UStaticMesh>(nullptr, MachinePath);
                Expect(Machine != nullptr, TEXT("machine loaded"));
                if (!Machine) continue;
                auto* Actor = World.SpawnActor<AActor>();
                auto* Surface = NewObject<UStaticMeshComponent>(Actor);
                Actor->SetRootComponent(Surface);
                Surface->SetStaticMesh(Machine);
                Surface->SetCollisionProfileName(TEXT("BlockAll"));
                const FBox Bounds = Machine->GetBoundingBox();
                const FVector Center = Origin + FVector(0,4000,0);
                Surface->SetWorldLocation(Center - Bounds.GetCenter());
                Surface->RegisterComponent();
                const bool Depot = MachinePath == Machines[0];
                const bool Container = MachinePath == Machines[1];
                for (const FVector& Dir : {Forward, -Forward, FVector::RightVector, -FVector::RightVector})
                {
                    const FVector Side = FVector::CrossProduct(FVector::UpVector, Dir);
                    for (double Fraction : {0., .45, -.45, .8, -.8})
                    {
                        const FVector Aim = Center + Side * Fraction * FMath::Abs(Side.Dot(Bounds.GetExtent()));
                        auto Approach = [&](double FeetHeight, double Gap, bool ExpectGrab = true)
                        {
                            const FString Label = FString::Printf(TEXT("%s dir %.0f,%.0f offset %+.2f feet %.1f gap %.1f"),
                                *Machine->GetName(), Dir.X, Dir.Y, Fraction, FeetHeight, Gap);
                            const FVector Target = Aim + FVector::UpVector *
                                (FeetHeight - Bounds.GetCenter().Z + Body->GetScaledCapsuleHalfHeight());
                            FHitResult Contact;
                            if (!World.SweepSingleByChannel(Contact, Target - Dir * 1200, Target, FQuat::Identity,
                                    ECC_Pawn, Body->GetCollisionShape(), FCollisionQueryParams(NAME_None, false, Test))
                                || Contact.GetComponent() != Surface)
                            {
                                Expect(false, *Label);
                                return;
                            }
                            Test->SetActorLocation(Contact.Location - Dir * Gap);
                            FLedge Attempt{};
                            const auto Result = ProbeLedge(*Test, Dir, Attempt, false);
                            if (!ExpectGrab)
                            {
                                Expect(Result == EGrabResult::Blocked || Result == EGrabResult::TooFar, *Label);
                                return;
                            }
                            const bool Finished = Result == EGrabResult::Ready && Attempt.Advance(*Test, 0, 1);
                            FFindFloorResult Floor;
                            Move->FindFloor(Test->GetActorLocation(), Floor, false);
                            FHitResult Land;
                            if (Finished) Test->AddActorWorldOffset(-FVector::UpVector * 35, true, &Land);
                            Expect(Finished && Floor.IsWalkableFloor() && Floor.HitResult.GetComponent() == Surface
                                   && Move->IsWalkable(Land) && Land.GetComponent() == Surface, *Label);
                        };
                        // A reachable upper edge from a raised approach.
                        for (double Gap : {.3, 22.}) Approach(Bounds.Max.Z - 130, Gap);
                        if (Depot)
                        {
                            // At the normal jump apex and a little later on descent.
                            for (double Feet : {Height, Height - 9})
                            {
                                Approach(Feet, .3);
                                Approach(Feet, 12.);
                                // The recessed top behind the input projects another
                                // 30 cm inward. From 22 cm out it exceeds MaxGap.
                                const bool Recessed = Dir.Y > .9 && FMath::Abs(Fraction) < .5;
                                Approach(Feet, 22., !Recessed);
                            }
                        }
                        if (Container && Fraction == 0) Approach(Height, .3);
                    }
                    if (Depot)
                    {
                        // The unpossessed Pioneer always looks along +X. Turn
                        // the machine instead, then jump toward it at 4 m/s.
                        const FRotator Rotation(0, -Dir.Rotation().Yaw, 0);
                        Surface->SetWorldLocationAndRotation(Center - Rotation.RotateVector(Bounds.GetCenter()), Rotation);
                        const FVector Ground = Center + FVector::UpVector *
                            (Body->GetScaledCapsuleHalfHeight() - Bounds.GetCenter().Z);
                        const FVector Apex = Ground + FVector::UpVector * Height;
                        FHitResult Contact;
                        const bool Hit = World.SweepSingleByChannel(Contact, Apex - Forward * 1200, Apex,
                            FQuat::Identity, ECC_Pawn, Body->GetCollisionShape(), FCollisionQueryParams(NAME_None, false, Test));
                        Expect(Hit && Contact.GetComponent() == Surface, TEXT("found Depot face for jump"));
                        const double Speed = 400;
                        const double RunUp = Speed * Move->JumpZVelocity / -Move->GetGravityZ();
                        JumpAt(Contact.Location - FVector::UpVector * Height - Forward * RunUp, true, Speed);
                        Expect(Move->MovementMode == MOVE_None, TEXT("normal forward jump catches the Depot"));
                        for (int Frame = 0; Frame < 55; Frame++) Climber.Tick(Test, 1.0 / 60.0);
                        FFindFloorResult Floor;
                        Move->FindFloor(Test->GetActorLocation(), Floor, false);
                        Expect(Move->IsFalling() && Floor.IsWalkableFloor() && Floor.HitResult.GetComponent() == Surface
                               && Test->GetActorLocation().Z > Ground.Z + 390, TEXT("jump finishes on upper Depot rim"));
                        for (int Frame = 0; Frame < 30; Frame++) Move->StartNewPhysics(1.f / 60.f, 0);
                        Expect(Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor()
                               && Move->CurrentFloor.HitResult.GetComponent() == Surface
                               && Test->GetActorLocation().Z > Ground.Z + 390,
                               TEXT("Pioneer settles on the upper rim after control returns"));
                        Climber.Reset();
                        Surface->SetWorldLocationAndRotation(Center - Bounds.GetCenter(), FRotator::ZeroRotator);
                    }
                }
                Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            // The terminal faces inward. Rotate the outside of its placed mesh
            // toward the unpossessed Pioneer's +X view, preserving height and scale.
            auto* Designer = LoadClass<AActor>(nullptr,
                TEXT("/Game/FactoryGame/Buildable/Factory/BlueprintDesigner/Build_BlueprintDesigner.Build_BlueprintDesigner_C"));
            auto* Terminal = Designer ? Cast<UStaticMeshComponent>(
                ObjectField(*Designer->GetDefaultObject<AActor>(), TEXT("mTerminalMesh"))) : nullptr;
            Expect(Terminal && Terminal->GetStaticMesh(), TEXT("Blueprint Designer console loaded"));
            if (Terminal && Terminal->GetStaticMesh())
            {
                auto* Actor = World.SpawnActor<AActor>();
                auto* Surface = NewObject<UStaticMeshComponent>(Actor);
                Actor->SetRootComponent(Surface);
                Surface->SetStaticMesh(Terminal->GetStaticMesh());
                Surface->SetCollisionProfileName(TEXT("BlockAll"));
                const FVector Ground = Origin + FVector(0, 6000, 0);
                const FVector Up = FVector::UpVector;
                Surface->SetWorldLocationAndRotation(Ground + Up * Terminal->GetRelativeLocation().Z, FRotator(0, -90, 0));
                Surface->SetWorldScale3D(Terminal->GetRelativeScale3D());
                Surface->RegisterComponent();

                const double TopZ = Surface->Bounds.GetBox().Max.Z;
                const FVector NearTop(Ground.X, Ground.Y, TopZ - 5);
                const FCollisionQueryParams Query(NAME_None, false, Test);
                FHitResult Front, Back;
                const FVector Outside = NearTop - Forward * 200;
                const FVector Inside = NearTop + Forward * 200;
                const bool Hit = World.LineTraceSingleByChannel(Front, Outside, Inside, ECC_Pawn, Query)
                    && World.LineTraceSingleByChannel(Back, Inside, Outside, ECC_Pawn, Query);
                const double Depth = Back.ImpactPoint.X - Front.ImpactPoint.X;
                Expect(Hit && Depth > 24 && Depth < 26, TEXT("console has a 25 cm walkable strip"));
                const double Middle = Front.ImpactPoint.X + Depth / 2;
                const double Contact = Front.ImpactPoint.X - Body->GetScaledCapsuleRadius();
                const double Half = Body->GetScaledCapsuleHalfHeight();
                for (double Gap : {.3, 12., 24., 36., 47.})
                {
                    Test->SetActorLocation(FVector(Contact - Gap, Ground.Y, TopZ - 75 + Half));
                    FLedge Attempt{};
                    Expect(FindLedge(*Test, Forward, Attempt) && Attempt.Narrow
                           && FMath::Abs(Attempt.End.X - Middle) < 1 && Attempt.Advance(*Test, 0, 1),
                           TEXT("outside approach lands at center of console strip"));
                }

                // Reproduce the airborne part of a slide-jump with the game's
                // sprint speed, boost and vertical launch. Arrive on descent.
                auto Scalar = [&](const TCHAR* Name)
                {
                    const auto* Field = FindFProperty<FFloatProperty>(Move->GetClass(), Name);
                    return Field ? Field->GetPropertyValue_InContainer(Move) : 0.f;
                };
                const double Sprint = Scalar(TEXT("mMaxSprintSpeed"));
                const double Boost = FMath::Min(Sprint * Scalar(TEXT("mBoostJumpVelocityMultiplier")),
                                              double(Scalar(TEXT("mBoostJumpVelocityLimit"))));
                const double JumpZ = Move->JumpZVelocity * Scalar(TEXT("mBoostJumpZMultiplier"));
                Expect(Boost > Sprint && Sprint > 0 && JumpZ > 0, TEXT("slide-jump settings available"));
                const double Arrival = JumpZ / -Move->GetGravityZ() + .10;
                for (double Speed : {Sprint, Boost})
                {
                    for (int FPS : {30, 60, 120})
                    {
                        const FVector Start(Contact - Speed * Arrival, Ground.Y, Ground.Z + Half);
                        JumpAt(Start, true, Speed, 1.f / FPS);
                        const bool Caught = Move->MovementMode == MOVE_None;
                        for (int Frame = 0; Frame < FPS; Frame++) Climber.Tick(Test, 1. / FPS);
                        for (int Frame = 0; Frame < FPS / 2; Frame++) Move->StartNewPhysics(1.f / FPS, 0);
                        const FString Label = FString::Printf(TEXT("console grab and stable landing at %.1f m/s, %d FPS"),
                                                              Speed / 100., FPS);
                        Expect(Caught && Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor()
                               && Move->CurrentFloor.HitResult.GetComponent() == Surface
                               && FMath::Abs(Test->GetActorLocation().X - Middle) < 1
                               && FMath::Abs(Test->GetActorLocation().Z - Half - TopZ) < 4, *Label);
                        Climber.Reset();
                    }
                }
                Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            Test->Destroy();
        }
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabSaveOff")))
    {
        Expect(ApplyEnabled(false), TEXT("disable option before restart"));
        Manager->SaveSettings();
    }
    UE_LOG(LogLedgeGrab, Display, TEXT("Smoke complete, %d failures"), Failures);
    GLog->Flush(); FPlatformMisc::RequestExit(true);
    return;
}
