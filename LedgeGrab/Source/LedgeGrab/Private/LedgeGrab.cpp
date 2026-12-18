#include "Ledge.h"
#include "GrabSetting.h"
#include "LedgeGrabCameraGuard.h"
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
    if (Player.bIsCrouched || !Alive(Player)) return false;
    auto* Move = Player.GetCharacterMovement();
    if (auto* Pack = ObjectField(*Move, TEXT("mCachedJetPack")))
    {
        const auto* Thrust = FindFProperty<FBoolProperty>(Pack->GetClass(), TEXT("mIsThrusting"));
        if (Thrust && Thrust->GetPropertyValue_InContainer(Pack)) return false;
    }
    return true;
}

class FClimber
{
    TWeakObjectPtr<ACharacter> Owner;
    FJumpWindow Jump;
    FLedge Ledge{};
    FReach Reach;
    double Time = 0;
    bool Active = false;
    TWeakObjectPtr<APlayerCameraManager> Manager;
    TWeakObjectPtr<ULedgeGrabCameraGuard> Guard;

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

    EGrabResult TryGrab(ACharacter& Player)
    {
        auto& Move = *Player.GetCharacterMovement();
        if (Move.bWantsToCrouch || Move.HasAnimRootMotion() || !CanClimb(Player))
            return EGrabResult::Movement;
        const FVector Input = Player.GetLastMovementInputVector();
        const FVector View = FRotator(0, Player.GetControlRotation().Yaw, 0).Vector();
        const bool Standing = Input.SizeSquared2D() < 0.04;
        const FVector Direction = Standing ? View : Input.GetSafeNormal2D();
        if (FVector::DotProduct(Direction, View) < 0.55) return EGrabResult::Direction;
        return ProbeLedge(Player, Direction, Ledge, Standing);
    }

    void Release()
    {
        Reach.Detach();
        Active = false;
        Jump = {};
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
        if (Active) Release();
        Jump = {};
        SetCamera(nullptr, nullptr);
        Owner.Reset();
    }

    void Tick(ACharacter* Player, double Delta, APlayerController* Controller = nullptr)
    {
        if (Player != Owner.Get() || !Player)
        {
            Reset();
            Owner = Player;
        }
        if (!Player) return;
        const bool Enabled = IsEnabled();
        if (Controller)
            SetCamera(Enabled ? Controller->PlayerCameraManager.Get() : nullptr, Player);
        if (!Enabled)
        {
            if (Active) Release();
            Jump = {};
            return;
        }
        auto& Move = *Player->GetCharacterMovement();
        if (Active)
        {
            const double Next = Time + Delta;
            if (Move.MovementMode != MOVE_None || !CanClimb(*Player)
                || Move.bWantsToCrouch || !Ledge.Advance(*Player, Time, Next))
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

        if (!Jump.Update(Move.IsMovingOnGround(), Move.IsFalling(), Player->JumpCurrentCount > 0,
                         Move.Velocity.Z, Delta) || TryGrab(*Player) != EGrabResult::Ready)
            return;

        UE_LOG(LogLedgeGrab, Verbose, TEXT("Ledge grabbed, lift %.2f m"), Ledge.Path.Rise / 100.0);
        Jump = {};
        Time = 0;
        Active = true;
        Move.StopMovementImmediately();
        Move.DisableMovement();
        Reach.Attach(*Player, Ledge);
    }
};
}

#if __has_include("Smoke.inl")
#include "Smoke.inl"
#endif

class FLedgeGrabModule final : public IModuleInterface
{
    TMap<TWeakObjectPtr<UWorld>, TUniquePtr<LedgeGrab::FClimber>> Climbers;
    FDelegateHandle TickHandle, CleanupHandle;

    void Tick(UWorld* World, ELevelTick Type, float Delta)
    {
        if (!World->IsGameWorld() || Type != LEVELTICK_All || Delta <= 0) return;

        APlayerController* Controller = World->GetFirstPlayerController();
        // Local authority only: single player or the listen-server host.
        auto* Player = Controller && Controller->IsLocalController() && Controller->HasAuthority()
            ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
        if (Player)
        {
            static const UClass* Pioneer = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGCharacterPlayer"));
            if (!Pioneer || !Player->IsA(Pioneer) || !Player->GetCharacterMovement()) Player = nullptr;
        }

        if (!Player && !Climbers.Contains(World)) return;
        auto& Climber = Climbers.FindOrAdd(World);
        if (!Climber) Climber = MakeUnique<LedgeGrab::FClimber>();
        Climber->Tick(Player, Delta, Controller);
    }

    void Cleanup(UWorld* World, bool, bool)
    {
        if (auto* Climber = Climbers.Find(World)) (*Climber)->Reset();
        Climbers.Remove(World);
    }

public:
    virtual void StartupModule() override
    {
        UAssetManager::CallOrRegister_OnCompletedInitialScan(FSimpleDelegate::CreateStatic(&LedgeGrab::RegisterSetting));
#ifdef LEDGE_GRAB_SMOKE
        FWorldDelegates::OnWorldInitializedActors.AddStatic(&RunLedgeSmoke);
#endif
        TickHandle = FWorldDelegates::OnWorldPostActorTick.AddRaw(this, &FLedgeGrabModule::Tick);
        CleanupHandle = FWorldDelegates::OnWorldCleanup.AddRaw(this, &FLedgeGrabModule::Cleanup);
        UE_LOG(LogLedgeGrab, Display, TEXT("Ledge Grab 0.4.1 ready."));
    }

    virtual void ShutdownModule() override
    {
        LedgeGrab::ClearSetting();
        FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
        FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
        for (auto& Pair : Climbers) Pair.Value->Reset();
        Climbers.Empty();
    }
};

IMPLEMENT_MODULE(FLedgeGrabModule, LedgeGrab)
