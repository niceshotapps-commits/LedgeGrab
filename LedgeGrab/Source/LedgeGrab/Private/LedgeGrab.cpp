#include "Ledge.h"
#include "GrabSetting.h"
#include "LedgeGrabCameraGuard.h"
#include "LedgeGrabLink.h"
#include "Reach.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Modules/ModuleManager.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogLedgeGrab, Log, All);

namespace LedgeGrab
{
static bool Alive(ACharacter& Player)
{
    if (!Player.GetCapsuleComponent()->IsQueryCollisionEnabled())
        return false;
    // Query the game's Blueprint interface without depending on its private layout.
    for (FName Name : {FName("IsAliveAndWell"), FName("IsRagdolled")})
    {
        UFunction* Check = Player.FindFunction(Name);
        if (!Check || Check->ParmsSize != sizeof(bool)) return false;
        bool Result = false;
        Player.ProcessEvent(Check, &Result);
        if (Result != (Name == TEXT("IsAliveAndWell"))) return false;
    }

    return true;
}

static bool CanClimb(ACharacter& Player)
{
    return !Player.bIsCrouched && Alive(Player);
}

static bool IsThrusting(UCharacterMovementComponent& Move)
{
    auto* Pack = ObjectField(Move, TEXT("mCachedJetPack"));
    if (!Pack) return false;
    const auto* Thrust = FindFProperty<FBoolProperty>(Pack->GetClass(), TEXT("mIsThrusting"));
    return Thrust && Thrust->GetPropertyValue_InContainer(Pack);
}

static bool IsFlightMode(const UCharacterMovementComponent& Move)
{
    if (Move.MovementMode == MOVE_Flying) return true;
    if (Move.MovementMode != MOVE_Custom) return false;
    // Resolve only the airborne modes. Other custom modes own their movement
    // (ladders, ziplines, hypertubes, cinematics and other mods).
    static const auto* Modes = FindObject<UEnum>(nullptr, TEXT("/Script/FactoryGame.ECustomMovementMode"));
    if (!Modes) return false;
    static const auto Hover = Modes->GetValueByNameString(TEXT("CMM_Hover"));
    static const auto SlowFall = Modes->GetValueByNameString(TEXT("CMM_HoverSlowFall"));
    static const auto Parachute = Modes->GetValueByNameString(TEXT("CMM_Parachute"));
    return Move.CustomMovementMode == Hover || Move.CustomMovementMode == SlowFall
        || Move.CustomMovementMode == Parachute;
}

class FClimber
{
    TWeakObjectPtr<ACharacter> Owner;
    FJumpWindow Jump;
    FLedge Ledge{};
    FReach Reach;
    double Time = 0;
    EGrabTrigger Active = EGrabTrigger::None;
    bool WaitForNewInput = false;
    EMovementMode LockedMode = MOVE_None;
    uint8 LockedCustom = 0;
    TWeakObjectPtr<UCharacterMovementComponent> PausedFlight;
    TWeakObjectPtr<ULedgeGrabLink> Guest;
    TWeakObjectPtr<APlayerCameraManager> Manager;
    TWeakObjectPtr<ULedgeGrabCameraGuard> Guard;

public:
    void SetCamera(APlayerCameraManager* Camera, ACharacter* Player)
    {
        if (Manager == Camera && Guard.IsValid() && Guard->Pioneer == Player) return;
        if (Manager.IsValid() && Guard.IsValid()) Manager->RemoveCameraModifier(Guard.Get());
        Guard.Reset();
        Manager = Camera;
        if (Camera && Player)
        {
            Guard = Cast<ULedgeGrabCameraGuard>(Camera->AddNewCameraModifier(ULedgeGrabCameraGuard::StaticClass()));
            if (Guard.IsValid()) Guard->Pioneer = Player;
        }
    }

private:
    EGrabResult TryGrab(ACharacter& Player, const FVector& Input, bool Standing)
    {
        auto& Move = *Player.GetCharacterMovement();
        if (Move.bWantsToCrouch || Move.HasAnimRootMotion() || !CanClimb(Player))
            return EGrabResult::Movement;
        const FVector View = FRotator(0, Player.GetControlRotation().Yaw, 0).Vector();
        const FVector Direction = Standing ? View : Input.GetSafeNormal2D();
        if (FVector::DotProduct(Direction, View) < 0.55) return EGrabResult::Direction;
        return ProbeLedge(Player, Direction, Ledge, Standing);
    }

    void Release()
    {
        if (Guest.IsValid() && Owner.IsValid()) Guest->Finish(*Owner);
        Guest.Reset();
        Reach.Detach();
        Active = EGrabTrigger::None;
        Jump = {};
        WaitForNewInput = true;
        if (auto* Flight = PausedFlight.Get())
        {
            if (auto* Player = Owner.Get()) Player->ConsumeMovementInputVector();
            if (Flight->IsActive()) Flight->SetComponentTickEnabled(true);
            PausedFlight.Reset();
            return;
        }
        // Another system may already have taken over movement (ladder, death,
        // vehicle). Only release the movement lock we actually installed.
        if (ACharacter* Player = Owner.Get())
        {
            auto* Move = Player->GetCharacterMovement();
            if (Move && Move->MovementMode == MOVE_None && Alive(*Player))
                Move->SetMovementMode(MOVE_Falling);
        }
    }

public:
    void Reset()
    {
        if (Active != EGrabTrigger::None) Release();
        Jump = {};
        WaitForNewInput = false;
        SetCamera(nullptr, nullptr);
        Owner.Reset();
    }

    void Tick(ACharacter* Player, double Delta, APlayerController* Controller = nullptr, ULedgeGrabLink* Remote = nullptr)
    {
        if (Player != Owner.Get() || !Player)
        {
            Reset();
            Owner = Player;
        }
        if (!Player) return;
        const bool Enabled = Remote ? Remote->Enabled : IsEnabled();
        if (Controller && !Remote)
            SetCamera(Enabled ? Controller->PlayerCameraManager.Get() : nullptr, Player);
        if (!Enabled)
        {
            if (Active != EGrabTrigger::None) Release();
            Jump = {};
            return;
        }
        auto& Move = *Player->GetCharacterMovement();
        const bool Airborne = Remote ? Remote->Airborne : IsAirGrabEnabled();
        if (Active != EGrabTrigger::None)
        {
            // Flight physics is paused, so discard accumulated steering each frame.
            if (PausedFlight.IsValid()) Player->ConsumeMovementInputVector();
            const double Next = Time + Delta;
            if (Guest.Get() != Remote || (Remote && Remote->Cancelled)
                || Move.MovementMode != LockedMode || Move.CustomMovementMode != LockedCustom
                || (!Airborne && (Active == EGrabTrigger::Airborne || IsThrusting(Move)))
                || !CanClimb(*Player) || Move.bWantsToCrouch || !Ledge.Advance(*Player, Time, Next))
            {
                UE_LOG(LogLedgeGrab, Verbose, TEXT("Pull-up interrupted"));
                Release();
                return;
            }
            Time = Next;
            Reach.Update(Ledge.Path, Time);
            if (Time >= Ledge.Path.EndTime())
            {
                UE_LOG(LogLedgeGrab, Verbose, TEXT("Pull-up completed"));
                Release();
            }
            return;
        }

        const bool Falling = Move.MovementMode == MOVE_Falling;
        const bool Grounded = Move.IsMovingOnGround();
        const bool JumpReady = Jump.Update(Grounded, Falling, Player->JumpCurrentCount > 0, Move.Velocity.Z, Delta);
        if (Grounded) WaitForNewInput = false;
        const bool Flying = IsFlightMode(Move);
        if ((!Falling && !Flying) || !Move.IsComponentTickEnabled()) return;
        // A remote pawn has no local input vector on the host. Character
        // movement supplies acceleration from that guest's regular moves.
        const FVector Input = Remote ? Move.GetCurrentAcceleration().GetSafeNormal2D()
                                     : Player->GetLastMovementInputVector();
        const bool Steering = Input.SizeSquared2D() >= 0.04;
        // Don't immediately recatch a cancelled ledge with the same held input.
        if (!Steering) WaitForNewInput = false;
        const auto Trigger = SelectGrab(JumpReady, Flying || IsThrusting(Move), Move.Velocity.Z,
                                        Steering && !WaitForNewInput, Airborne);
        if (Trigger == EGrabTrigger::None || TryGrab(*Player, Input, !Steering) != EGrabResult::Ready) return;

        UE_LOG(LogLedgeGrab, Verbose, TEXT("Ledge grabbed, lift %.2f m"), Ledge.Path.Rise / 100.0);
        Jump = {};
        Time = 0;
        Active = Trigger;
        Move.StopMovementImmediately();
        if (Flying)
        {
            // Changing the mode can switch off flight or retract equipment.
            // Keep the current mode and give physics back on every exit path.
            PausedFlight = &Move;
            Move.SetComponentTickEnabled(false);
        }
        else Move.DisableMovement();
        LockedMode = Move.MovementMode;
        LockedCustom = Move.CustomMovementMode;
        Reach.Attach(*Player, Ledge);
        Guest = Remote;
        if (Remote) Remote->Start(*Player, Ledge);
    }
};
}

#if __has_include("Smoke.inl")
#include "Smoke.inl"
#include "Coop.inl"
#endif

class FLedgeGrabModule final : public IModuleInterface
{
    struct FPlayer
    {
        LedgeGrab::FClimber Climber;
        double NextCheck = 0;
    };
    TMap<TWeakObjectPtr<APlayerController>, TUniquePtr<FPlayer>> Players;
    FDelegateHandle TickHandle, CleanupHandle;

    void Tick(UWorld* World, ELevelTick Type, float Delta)
    {
        if (!World->IsGameWorld() || Type != LEVELTICK_All || Delta <= 0) return;

        for (auto It = Players.CreateIterator(); It; ++It)
        {
            if (!It.Key().IsValid())
            {
                It.Value()->Climber.Reset();
                It.RemoveCurrent();
            }
        }
        for (auto It = World->GetPlayerControllerIterator(); It; ++It)
        {
            APlayerController* Controller = It->Get();
            if (!IsValid(Controller)) continue;
            auto* Player = Cast<ACharacter>(Controller->GetPawn());
            static const UClass* Pioneer = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGCharacterPlayer"));
            if (!IsValid(Player) || !Pioneer || !Player->IsA(Pioneer) || !Player->GetCharacterMovement()) Player = nullptr;
            if (!Player && !Players.Contains(Controller)) continue;
            auto& Entry = Players.FindOrAdd(Controller);
            if (!Entry) Entry = MakeUnique<FPlayer>();
            auto& Climber = Entry->Climber;

            if (!Controller->HasAuthority())
            {
                // A guest never initiates character movement on its own.
                auto* Link = Controller->FindComponentByClass<ULedgeGrabLink>();
                if (Link) Link->TickOwner(Player, Delta, LedgeGrab::IsEnabled(), LedgeGrab::IsAirGrabEnabled());
                Climber.SetCamera(Link && Player && LedgeGrab::IsEnabled() ? Controller->PlayerCameraManager.Get() : nullptr, Player);
                continue;
            }
            if (Controller->IsLocalController())
            {
                Climber.Tick(Player, Delta, Controller);
                continue;
            }
            auto* Link = Controller->FindComponentByClass<ULedgeGrabLink>();
            if (!Link && Player && Controller->GetNetConnection() && World->GetTimeSeconds() >= Entry->NextCheck)
            {
                Entry->NextCheck = World->GetTimeSeconds() + 3;
                if (ULedgeGrabLink::HasCompatibleMod(*Controller))
                {
                    Link = NewObject<ULedgeGrabLink>(Controller);
                    Link->Ready = true;
                    Link->RegisterComponent();
                    Controller->ForceNetUpdate();
                }
            }
            if (Link) Climber.Tick(Player, Delta, Controller, Link);
            else Climber.Reset();
        }
    }

    void Cleanup(UWorld* World, bool, bool)
    {
        for (auto It = Players.CreateIterator(); It; ++It)
        {
            if (!It.Key().IsValid() || It.Key()->GetWorld() == World)
            {
                It.Value()->Climber.Reset();
                It.RemoveCurrent();
            }
        }
    }

public:
    virtual void StartupModule() override
    {
        UAssetManager::CallOrRegister_OnCompletedInitialScan(FSimpleDelegate::CreateStatic(&LedgeGrab::RegisterSetting));
#ifdef LEDGE_GRAB_SMOKE
        FWorldDelegates::OnWorldInitializedActors.AddStatic(&RunLedgeSmoke);
        FWorldDelegates::OnWorldInitializedActors.AddLambda([this](const FActorsInitializedParams& Params)
        {
            PrepareCoopTest(Params, [this](UWorld* World) { Tick(World, LEVELTICK_All, .016f); });
        });
#endif
        TickHandle = FWorldDelegates::OnWorldPostActorTick.AddRaw(this, &FLedgeGrabModule::Tick);
        CleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(this, &FLedgeGrabModule::Cleanup);
        UE_LOG(LogLedgeGrab, Display, TEXT("Ledge Grab 0.6.1 ready."));
    }

    virtual void ShutdownModule() override
    {
        LedgeGrab::ClearSetting();
        FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
        FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
        for (auto& Pair : Players) Pair.Value->Climber.Reset();
        Players.Empty();
    }
};

IMPLEMENT_MODULE(FLedgeGrabModule, LedgeGrab)
