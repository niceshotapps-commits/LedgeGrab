// Only copied into the isolated -SmokeTest build, never into the release DLL.
#define LEDGE_GRAB_SMOKE 1
#include "Engine/Engine.h"
#include "Engine/DataTable.h"
#include "Algo/Find.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "UObject/TextProperty.h"
#include "SettingText.h"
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
    auto* AirItem = UAssetManager::Get().GetPrimaryAssetObject(
        FPrimaryAssetId(TEXT("FGUserSetting"), TEXT("US_LedgeGrabAirborne")));
    auto OptionEvent = [&](FName Method, void* Args = nullptr)
    {
        if (Interface && Manager && Manager->GetClass()->ImplementsInterface(Interface))
            if (auto* Fn = Interface->FindFunctionByName(Method)) Manager->ProcessEvent(Fn, Args);
    };
    struct FBoolOption { FString Name = TEXT("LedgeGrab.Enabled"); bool Value = false; };
    const TCHAR* AirKey = TEXT("LedgeGrab.Airborne");
    auto Checked = [&](const TCHAR* Key = TEXT("LedgeGrab.Enabled"))
    {
        FBoolOption Args;
        Args.Name = Key;
        OptionEvent(TEXT("GetBoolUIDisplayValue"), &Args);
        return Args.Value;
    };

    auto ApplyOption = [&](const TCHAR* Key, bool Value)
    {
        FBoolOption Change{Key, Value};
        OptionEvent(TEXT("SetBoolOptionValue"), &Change);
        OptionEvent(TEXT("ApplyChanges"));
        return Checked(Key) == Value;
    };
    auto ApplyEnabled = [&](bool Value)
    {
        return ApplyOption(TEXT("LedgeGrab.Enabled"), Value) && IsEnabled() == Value;
    };
    auto ApplyAir = [&](bool Value)
    {
        return ApplyOption(AirKey, Value) && IsAirGrabEnabled() == Value;
    };

    auto Read = [](UObject* Option, FName Name)
    {
        auto* Field = FindFProperty<FTextProperty>(Option->GetClass(), Name);
        return Field ? Field->GetPropertyValue_InContainer(Option) : FText::GetEmpty();
    };
    const bool Reload = FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabReload"));
    if (Reload)
    {
        // The script relaunches in Polish to catch labels that only update
        // after changing languages in an already running game.
        const auto* Polish = Algo::FindBy(Translations, FString(TEXT("pl")),
            [](const FSettingText& Row) { return FString(Row.Culture); });
        Expect(Polish && Item && AirItem && Read(Item, TEXT("DisplayName")).ToString() == Polish->MainLabel
            && Read(Item, TEXT("ToolTip")).ToString() == Polish->MainHint
            && Read(AirItem, TEXT("DisplayName")).ToString() == Polish->AirLabel
            && Read(AirItem, TEXT("ToolTip")).ToString() == Polish->AirHint, TEXT("Polish names and tooltips at startup"));
        Expect(Item && !Checked() && !IsEnabled(), TEXT("disabled option survives a game restart"));
        Expect(AirItem && !Checked(AirKey) && !IsAirGrabEnabled(), TEXT("disabled airborne option survives restart"));
        Expect(ApplyEnabled(true) && !IsAirGrabEnabled(), TEXT("master setting preserves the airborne preference"));
        Expect(ApplyAir(true) && IsEnabled(), TEXT("airborne grabs can be re-enabled independently"));
        UE_LOG(LogLedgeGrab, Display, TEXT("Reload complete, %d failures"), Failures);
        GLog->Flush();
        FPlatformMisc::RequestExit(true);
        return;
    }
    Expect(Item && IsEnabled() && Checked(), TEXT("Ledge Grab defaults to enabled in Options"));

    Expect(AirItem && Checked(AirKey) && IsAirGrabEnabled(), TEXT("airborne grabs default to enabled"));

    // Ask the native menu to build the actual settings rows in the test world.
    auto CheckRows = [&]() -> bool
    {
        auto* Settings = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGOptionsSettings"));
        auto* Prop = Settings ? FindFProperty<FSoftClassProperty>(Settings, TEXT("mOptionRowWidgetClass")) : nullptr;
        auto* Fn = Interface ? Interface->FindFunctionByName(TEXT("GetCategorizedSettingWidgets")) : nullptr;
        if (!Item || !AirItem || !Prop || !Fn) return false;
        auto* RowClass = Cast<UClass>(Prop->GetPropertyValue_InContainer(Settings->GetDefaultObject()).LoadSynchronous());
        auto* OwnerWidget = RowClass ? CreateWidget<UUserWidget>(&World, RowClass) : nullptr;
        auto* WorldArg = FindFProperty<FObjectPropertyBase>(Fn, TEXT("worldContext"));
        auto* OwnerArg = FindFProperty<FObjectPropertyBase>(Fn, TEXT("owningWidget"));
        if (!OwnerWidget || !WorldArg || !OwnerArg) return false;
        FStructOnScope Scope(Fn);
        auto* Buffer = Scope.GetStructMemory();
        WorldArg->SetObjectPropertyValue_InContainer(Buffer, &World);
        OwnerArg->SetObjectPropertyValue_InContainer(Buffer, OwnerWidget);
        Manager->ProcessEvent(Fn, Buffer);
        int MainCount = 0, AirCount = 0;
        for (TObjectIterator<UUserWidget> Row; Row; ++Row)
        {
            if (!Row->IsA(RowClass) || !ObjectField(**Row, TEXT("mValueControllerWidget"))) continue;
            auto* Setting = ObjectField(**Row, TEXT("mUserSetting"));
            if (Setting == Item) ++MainCount;
            if (Setting == AirItem) ++AirCount;
        }
        return MainCount == 1 && AirCount == 1;
    };
    Expect(CheckRows(), TEXT("one native row for each of the two Gameplay checkboxes"));
    // Retain copies like a widget does. A language switch must update all
    // four texts without recreating the settings or changing their values.
    if (Item && AirItem)
    {
        Expect(ApplyAir(false), TEXT("keep a non-default preference during language changes"));
        const FText MainLabel = Read(Item, TEXT("DisplayName")), MainHint = Read(Item, TEXT("ToolTip"));
        const FText AirLabel = Read(AirItem, TEXT("DisplayName")), AirHint = Read(AirItem, TEXT("ToolTip"));
        auto& I18n = FInternationalization::Get();
        const FString Original = I18n.GetCurrentLanguage()->GetName();
        auto CheckLanguage = [&](const TCHAR* Code, const FSettingText& Expected)
        {
            const bool Changed = I18n.SetCurrentLanguage(Code);
            FTextLocalizationManager::Get().WaitForAsyncTasks();
            const bool Match = MainLabel.ToString() == Expected.MainLabel && MainHint.ToString() == Expected.MainHint
                && AirLabel.ToString() == Expected.AirLabel && AirHint.ToString() == Expected.AirHint;
            if (!Match) UE_LOG(LogLedgeGrab, Display, TEXT("Resolved %s to %s / %s"), Code, *MainLabel.ToString(), *AirLabel.ToString());
            Expect(Changed && Match && Checked() && !Checked(AirKey) && IsEnabled() && !IsAirGrabEnabled(),
                   *FString::Printf(TEXT("labels, tooltips and preferences for %s"), Code));
        };
        TSet<FName> Covered;
        for (const auto& Row : Translations)
        {
            CheckLanguage(Row.Culture, Row);
            Covered.Add(Row.Culture);
        }
        for (const auto* Code : {TEXT("en-US"), TEXT("en-AU"), TEXT("en-CA"), TEXT("en-GB")})
        {
            CheckLanguage(Code, English);
            Covered.Add(Code);
        }
        CheckLanguage(TEXT("is-IS"), English);
        I18n.SetCurrentLanguage(Original);
        FTextLocalizationManager::Get().WaitForAsyncTasks();

        Expect(ApplyAir(true), TEXT("restore the airborne option after language changes"));
        auto* Languages = LoadObject<UDataTable>(nullptr,
            TEXT("/Game/Localization/DT_OptionsMenuLanguages.DT_OptionsMenuLanguages"));
        bool Complete = Languages && Covered.Num() == UE_ARRAY_COUNT(Translations) + 4;
        if (Languages)
        {
            for (const FName Code : Languages->GetRowNames())
            {
                if (Code == TEXT("io")) continue; // Localization debug view.
                if (Covered.Remove(Code) == 0) Complete = false;
            }
        }
        Expect(Complete && Covered.IsEmpty(), TEXT("all non-debug languages in the game's menu are covered once"));
    }
    FBoolOption AirOff{AirKey, false};
    OptionEvent(TEXT("SetBoolOptionValue"), &AirOff);
    Expect(!Checked(AirKey) && IsAirGrabEnabled() && Checked(), TEXT("airborne checkbox waits for Apply"));
    OptionEvent(TEXT("RevertUnsavedChanges"));
    Expect(Checked(AirKey) && IsAirGrabEnabled(), TEXT("cancel restores airborne checkbox"));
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
            auto JumpAt = [&](FVector Start, bool Walking, double Speed = 0, float Step = 1.f / 30.f, double LaunchZ = 0)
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
                if (LaunchZ > 0) Move->Velocity.Z = LaunchZ;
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
            // Exercise the new trigger against the same foundation used for
            // real jumps above, without fabricating a preceding jump.
            auto Steer = [&](FVector Direction, double Delta = .016)
            {
                Test->AddMovementInput(Direction, 1, true);
                Test->ConsumeMovementInputVector();
                Climber.Tick(Test, Delta);
            };
            auto AirStart = [&](EMovementMode Mode, double VZ)
            {
                Climber.Reset();
                Test->SetActorLocation(Origin);
                Test->ConsumeMovementInputVector();
                Move->SetMovementMode(Mode);
                Test->JumpCurrentCount = 0;
                Move->Velocity = FVector(0, 0, VZ);
            };
            Expect(ApplyAir(false) && IsEnabled(), TEXT("jump-only setting keeps main option enabled"));
            AirStart(MOVE_Falling, -350);
            Steer(Forward);
            Expect(Move->IsFalling(), TEXT("jump-only mode ignores a drop"));
            AirStart(MOVE_Flying, 0);
            Steer(Forward);
            Expect(Move->IsFlying() && Move->IsComponentTickEnabled(), TEXT("jump-only mode ignores flight"));
            JumpAt(Origin, true);
            Expect(Move->MovementMode == MOVE_None, TEXT("jump-only mode still catches normal jumps"));
            Expect(ApplyAir(true), TEXT("restore airborne grabs"));
            for (int FPS : {30, 60, 120})
            {
                AirStart(MOVE_Falling, 0);
                Test->SetActorLocation(Origin + FVector(0, 0, 3200));
                const float Step = 1.f / FPS;
                int Frames = 0;
                double Speed = 0;
                while (Move->IsFalling() && Frames < 4 * FPS)
                {
                    Move->StartNewPhysics(Step, 0);
                    Speed = -Move->Velocity.Z;
                    Steer(Forward, Step);
                    ++Frames;
                }
                const bool Caught = Move->MovementMode == MOVE_None;
                Climber.Tick(Test, 1.0);
                Expect(Caught && Frames * Step > 1.65 && Speed > MaxDropSpeed && Move->IsFalling()
                    && Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                    *FString::Printf(TEXT("long drop at %d FPS, %.2f s and %.1f m/s"), FPS, Frames * Step, Speed / 100));
            }
            AirStart(MOVE_Falling, -3000);
            Steer(FVector::ZeroVector);
            Steer(-Forward);
            Expect(Move->IsFalling(), TEXT("no idle or backward catch during a fall"));
            Steer(Forward);
            Expect(Move->MovementMode == MOVE_None && Move->Velocity.IsNearlyZero(),
                   TEXT("a fast fall can catch a ledge without jumping"));
            Move->bWantsToCrouch = true;
            Climber.Tick(Test, .016);
            Move->bWantsToCrouch = false;
            Steer(Forward);
            Expect(Move->IsFalling(), TEXT("cancelling and holding forward does not immediately recatch"));
            Steer(FVector::ZeroVector);
            Steer(Forward);
            Expect(Move->MovementMode == MOVE_None, TEXT("renewed input allows a second attempt"));
            Expect(ApplyAir(false), TEXT("turn off during an airborne grab"));
            Climber.Tick(Test, .016);
            Expect(Move->IsFalling(), TEXT("disabling airborne grabs releases a falling catch"));
            Expect(ApplyAir(true), TEXT("enable before flight checks"));
            AirStart(MOVE_Flying, 300);
            Steer(FVector::ZeroVector);
            Expect(Move->IsComponentTickEnabled(), TEXT("idle flight leaves movement alone"));
            Steer(Forward);
            Expect(Move->IsFlying() && !Move->IsComponentTickEnabled(), TEXT("rising flight catches without exiting fly mode"));
            Climber.Tick(Test, 1.0);
            Expect(Move->IsFlying() && Move->IsComponentTickEnabled() &&
                   Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                   TEXT("flight resumes over the landing after a pull-up"));
            AirStart(MOVE_Flying, 0);
            Steer(Forward);
            Expect(ApplyEnabled(false), TEXT("disable master during flight"));
            Climber.Tick(Test, .016);
            Expect(Move->IsFlying() && Move->IsComponentTickEnabled(), TEXT("master switch releases paused flight"));
            Steer(Forward);
            Expect(Move->IsComponentTickEnabled(), TEXT("master switch blocks new flight grabs"));
            Expect(ApplyEnabled(true), TEXT("restore master after flight test"));
            AirStart(MOVE_Flying, 0);
            Steer(Forward);
            Move->SetMovementMode(MOVE_Falling);
            Climber.Tick(Test, .016);
            Expect(Move->IsFalling() && Move->IsComponentTickEnabled(), TEXT("losing flight restores physics without forcing flight"));
            AirStart(MOVE_Flying, 0);
            Steer(Forward);
            Climber.Reset();
            Expect(Move->IsComponentTickEnabled(), TEXT("owner reset releases paused movement"));

            // Simulate the modes on an unpossessed Pioneer without running
            // equipment-specific physics that requires an equipped owner.
            auto* Modes = FindObject<UEnum>(nullptr, TEXT("/Script/FactoryGame.ECustomMovementMode"));
            Expect(Modes != nullptr, TEXT("custom movement enum available"));
            if (Modes)
            {
                AirStart(MOVE_Falling, 0);
                Move->MovementMode = MOVE_Custom;
                for (const TCHAR* Name : {TEXT("CMM_Hover"), TEXT("CMM_HoverSlowFall"), TEXT("CMM_Parachute"),
                                          TEXT("CMM_Ladder"), TEXT("CMM_PipeHyper"), TEXT("CMM_Zipline"),
                                          TEXT("CMM_Cinematic"), TEXT("CMM_ModularMovement")})
                {
                    const int64 Mode = Modes->GetValueByNameString(Name);
                    const bool Allowed = FString(Name).StartsWith(TEXT("CMM_Hover")) || FString(Name) == TEXT("CMM_Parachute");
                    Move->CustomMovementMode = static_cast<uint8>(Mode);
                    Test->SetActorLocation(Origin);
                    Steer(Forward);
                    Expect(Mode != INDEX_NONE && Move->IsComponentTickEnabled() != Allowed,
                           *FString::Printf(TEXT("correct grab behavior for %s"), Name));
                    Climber.Tick(Test, 1.0);
                    Expect(Move->MovementMode == MOVE_Custom && Move->CustomMovementMode == Mode &&
                        Move->IsComponentTickEnabled() && Test->GetActorLocation().Equals(Allowed ? FoundationLedge.End : Origin, .5),
                        *FString::Printf(TEXT("movement preserved for %s"), Name));
                    Climber.Reset();
                }
                Move->CustomMovementMode = 0;
                Move->MovementMode = MOVE_Falling;
            }

            // Supply a jetpack with the actual reflected thrust flag.
            auto* JetClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGJetPack"));
            auto* JetField = FindFProperty<FObjectPropertyBase>(Move->GetClass(), TEXT("mCachedJetPack"));
            auto* Thrust = JetClass ? FindFProperty<FBoolProperty>(JetClass, TEXT("mIsThrusting")) : nullptr;
            auto* Jet = JetClass ? World.SpawnActor<AActor>(JetClass, Origin + FVector(0, 900, 0), FRotator::ZeroRotator, Spawn) : nullptr;
            Expect(Jet && JetField && Thrust, TEXT("jetpack and thrust flag available"));
            if (Jet && JetField && Thrust)
            {
                AirStart(MOVE_Falling, 350);
                Steer(Forward);
                Expect(Move->IsFalling(), TEXT("unpowered ascent does not latch early"));
                JetField->SetObjectPropertyValue_InContainer(Move, Jet);
                Thrust->SetPropertyValue_InContainer(Jet, true);
                Expect(ApplyAir(false), TEXT("jump-only jetpack test"));
                Steer(Forward);
                Expect(IsThrusting(*Move) && Move->IsFalling(), TEXT("jump-only mode ignores jetpack thrust"));
                Expect(ApplyAir(true), TEXT("enabled jetpack test"));
                Steer(Forward);
                Expect(Move->MovementMode == MOVE_None, TEXT("jetpack ascent can catch a ledge"));
                Climber.Tick(Test, 1.0);
                Expect(Move->IsFalling() && Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                    TEXT("jetpack pull-up clears the edge"));
                JetField->SetObjectPropertyValue_InContainer(Move, nullptr);
                Jet->Destroy();
            }
            Climber.Reset();
            // Exercise the server and owning-client handlers separately. No local
            // input vector is available for a networked player on the host.
            auto* Accel = FindFProperty<FStructProperty>(Move->GetClass(), TEXT("Acceleration"));
            auto* Calls = FindObject<UClass>(nullptr, TEXT("/Script/SML.SMLRemoteCallObject"));
            auto* ControllerClass = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGPlayerController"));
            Expect(ControllerClass && ControllerClass->FindFunctionByName(TEXT("GetRemoteCallObjectOfClass"))
                && Calls && Calls->FindFunctionByName(TEXT("GetClientModVersion")) &&
                !ULedgeGrabLink::CompatibleVersion(*Calls->GetDefaultObject()), TEXT("missing guest mod fails closed"));
            Expect(Accel != nullptr, TEXT("remote movement acceleration property"));
            if (Accel)
            {
                auto* Link = NewObject<ULedgeGrabLink>(Test);
                Link->RegisterComponent();
                auto RemoteTick = [&](double Delta = .016) { Climber.Tick(Test, Delta, nullptr, Link); };
                AirStart(MOVE_Falling, -350);
                auto& Input = *Accel->ContainerPtrToValuePtr<FVector>(Move);
                Input = Forward * 1000;
                RemoteTick();
                Expect(Move->IsFalling(), TEXT("guest without options stays under normal control"));
                Link->ServerOptions_Implementation(true, false);
                RemoteTick();
                Expect(Move->IsFalling(), TEXT("host respects guest jump-only setting"));
                Link->ServerOptions_Implementation(true, true);
                Input = -Forward * 1000;
                RemoteTick();
                Expect(Move->IsFalling(), TEXT("guest steering away skips the ledge"));
                Input = Forward * 1000;
                RemoteTick();
                Expect(Move->MovementMode == MOVE_None, TEXT("guest forward acceleration starts server pull-up"));
                Link->ServerLetGo_Implementation(0);
                RemoteTick();
                Expect(Move->MovementMode == MOVE_None, TEXT("late cancellation cannot interrupt a new grab"));
                Link->ServerLetGo_Implementation(1);
                RemoteTick();
                Expect(Move->IsFalling(), TEXT("matching guest cancellation releases server movement lock"));
                AirStart(MOVE_Flying, 0);
                Input = Forward * 1000;
                RemoteTick();
                Expect(!Move->IsComponentTickEnabled(), TEXT("server pauses guest flight"));
                Link->ServerOptions_Implementation(false, true);
                RemoteTick();
                Expect(Move->IsFlying() && Move->IsComponentTickEnabled(), TEXT("guest can disable during flight"));
                Link->ServerOptions_Implementation(true, true);
                AirStart(MOVE_Falling, -350);
                Input = Forward * 1000;
                RemoteTick();
                RemoteTick(1);
                Expect(Move->IsFalling() && Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                    TEXT("server confirms guest landing on foundation"));
                Input = FVector::ZeroVector;
                Climber.Reset();
                Link->DestroyComponent();
            }
            auto* Local = World.SpawnActor<APlayerController>();
            Expect(Local && Local->IsLocalController(), TEXT("local playback controller"));
            if (Local)
            {
                auto* Link = NewObject<ULedgeGrabLink>(Local);
                Link->RegisterComponent();
                Local->SetPawn(Test);
                Link->Enabled = true;
                auto StartPlayback = [&]()
                {
                    Link->ClientPull_Implementation(Test, 7, FoundationLedge.Start, FoundationLedge.Catch,
                        FoundationLedge.Crest, FoundationLedge.End, FoundationLedge.Lip, FoundationLedge.Inward);
                    Link->TickOwner(Test, .2, true, true);
                };
                StartPlayback();
                Expect(!Move->IsComponentTickEnabled() && Test->GetActorLocation().Equals(FoundationLedge.Position(.2), .5),
                    TEXT("guest plays the server path"));
                Link->ClientFinish_Implementation(Test, 6, Origin);
                Expect(!Move->IsComponentTickEnabled(), TEXT("stale finish ignored"));
                Link->ClientFinish_Implementation(Test, 7, FoundationLedge.End);
                Expect(Move->IsComponentTickEnabled() && Test->GetActorLocation().Equals(FoundationLedge.End, .5),
                    TEXT("guest returns to normal control at server position"));
                StartPlayback();
                Link->TickOwner(Test, 2, true, true);
                Expect(Move->IsComponentTickEnabled(), TEXT("playback timeout restores guest movement"));
                StartPlayback();
                Local->SetPawn(nullptr);
                Link->TickOwner(nullptr, .016, true, true);
                Expect(Move->IsComponentTickEnabled(), TEXT("changing pawn restores guest movement"));
                Local->SetPawn(Test);
                StartPlayback();
                Link->DestroyComponent();
                Expect(Move->IsComponentTickEnabled(), TEXT("disconnect during guest pull-up restores movement"));
                Local->SetPawn(nullptr);
                Local->Destroy();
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
                auto* Runway = Box(Ground - Origin + FVector(-600,0,-20), {700,400,20});
                for (int FPS : {30, 60, 120})
                {
                    JumpAt(Start - Forward * (Boost * Arrival) + FVector::UpVector * 2, true, Boost, 1.f / FPS, JumpZ);
                    const bool Caught = Move->MovementMode == MOVE_None;
                    for (int Frame = 0; Frame < FPS; Frame++) Climber.Tick(Test, 1. / FPS);
                    for (int Frame = 0; Frame < FPS / 2; Frame++) Move->StartNewPhysics(1.f / FPS, 0);
                    Expect(Caught && Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor()
                           && Move->CurrentFloor.HitResult.GetComponent() == Surface
                           && FMath::Abs(Test->GetActorLocation().X - Ground.X - Depth / 2) < 1,
                           *FString::Printf(TEXT("slide-jump landing on %s at %d FPS"), *Wall->GetName(), FPS));
                    Climber.Reset();
                }
                Runway->SetCollisionEnabled(ECollisionEnabled::NoCollision);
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

                for (double Speed : {Sprint, Boost})
                {
                    for (int FPS : {30, 60, 120})
                    {
                        const FVector Start(Contact - Speed * Arrival, Ground.Y, Ground.Z + Half);
                        JumpAt(Start, true, Speed, 1.f / FPS, Speed == Boost ? JumpZ : 0);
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
        // Match a player editing both checkboxes and pressing Apply once.
        FBoolOption MasterOff;
        OptionEvent(TEXT("SetBoolOptionValue"), &MasterOff);
        OptionEvent(TEXT("SetBoolOptionValue"), &AirOff);
        OptionEvent(TEXT("ApplyChanges"));
        Expect(!Checked() && !IsEnabled(), TEXT("disable option before restart"));
        Expect(!Checked(AirKey) && !IsAirGrabEnabled(), TEXT("disable airborne grabs before restart"));
        Manager->SaveSettings();
    }
    UE_LOG(LogLedgeGrab, Display, TEXT("Smoke complete, %d failures"), Failures);
    GLog->Flush(); FPlatformMisc::RequestExit(true);
    return;
}
