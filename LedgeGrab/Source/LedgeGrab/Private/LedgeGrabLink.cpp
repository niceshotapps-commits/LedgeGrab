#include "LedgeGrabLink.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

ULedgeGrabLink::ULedgeGrabLink()
{
    SetIsReplicatedByDefault(true);
}

void ULedgeGrabLink::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ULedgeGrabLink, Ready);
}

bool ULedgeGrabLink::HasCompatibleMod(APlayerController& Controller)
{
    // SML records the remote mod list on its per-controller call object at login.
    // Avoid sending any plugin objects to guests who don't have this protocol.
    static UClass* Calls = FindObject<UClass>(nullptr, TEXT("/Script/SML.SMLRemoteCallObject"));
    auto* GetCalls = Controller.FindFunction(TEXT("GetRemoteCallObjectOfClass"));
    if (!Calls || !GetCalls) return false;
    auto* ClassArg = FindFProperty<FClassProperty>(GetCalls, TEXT("inClass"));
    auto* Result = CastField<FObjectPropertyBase>(GetCalls->GetReturnProperty());
    if (!ClassArg || !Result) return false;
    FStructOnScope Scope(GetCalls);
    auto* Args = Scope.GetStructMemory();
    ClassArg->SetObjectPropertyValue_InContainer(Args, Calls);
    Controller.ProcessEvent(GetCalls, Args);
    UObject* Remote = Result->GetObjectPropertyValue_InContainer(Args);
    return IsValid(Remote) && Remote->IsA(Calls) && CompatibleVersion(*Remote);
}

bool ULedgeGrabLink::CompatibleVersion(UObject& RemoteCalls)
{
    auto* GetVersion = RemoteCalls.FindFunction(TEXT("GetClientModVersion"));
    if (!GetVersion) return false;
    auto* ModId = FindFProperty<FStrProperty>(GetVersion, TEXT("ModId"));
    auto* Result = CastField<FStructProperty>(GetVersion->GetReturnProperty());
    if (!ModId || !Result) return false;
    FStructOnScope Scope(GetVersion);
    auto* Args = Scope.GetStructMemory();
    ModId->SetPropertyValue_InContainer(Args, TEXT("LedgeGrab"));
    RemoteCalls.ProcessEvent(GetVersion, Args);
    auto* Version = Result->ContainerPtrToValuePtr<void>(Args);
    const auto* Major = FindFProperty<FInt64Property>(Result->Struct, TEXT("Major"));
    const auto* Minor = FindFProperty<FInt64Property>(Result->Struct, TEXT("Minor"));
    return Major && Minor && Major->GetPropertyValue_InContainer(Version) == 0
        && Minor->GetPropertyValue_InContainer(Version) == 6;
}

void ULedgeGrabLink::ServerOptions_Implementation(bool Enable, bool AllowAir)
{
    Enabled = Enable;
    Airborne = AllowAir;
}

void ULedgeGrabLink::ServerLetGo_Implementation(uint32 Sequence)
{
    if (Sequence == Serial) Cancelled = true;
}

void ULedgeGrabLink::Start(ACharacter& Player, const LedgeGrab::FLedge& Ledge)
{
    Cancelled = false;
    ++Serial;
    ClientPull(&Player, Serial, Ledge.Start, Ledge.Catch, Ledge.Crest, Ledge.End, Ledge.Lip, Ledge.Inward);
}

void ULedgeGrabLink::Finish(ACharacter& Player)
{
    ClientFinish(&Player, Serial, Player.GetActorLocation());
}

void ULedgeGrabLink::ClientPull_Implementation(ACharacter* Player, uint32 Sequence,
    FVector StartAt, FVector Catch, FVector Crest, FVector End, FVector Lip, FVector Inward)
{
    StopPlayback();
    auto* Controller = Cast<APlayerController>(GetOwner());
    if (!Controller || !Controller->IsLocalController()) return;
    if (!IsValid(Player) || Controller->GetPawn() != Player)
    {
        ServerLetGo(Sequence);
        return;
    }
    auto* Move = Player->GetCharacterMovement();
    if (!Move || !Move->IsComponentTickEnabled() || !Enabled)
    {
        ServerLetGo(Sequence);
        return;
    }
    Serial = Sequence;
    Playing = Player;
    SentCancel = false;
    Elapsed = 0;
    Path = {StartAt, Catch, Crest, End, Lip, Inward, End, {}, {Crest.Z - StartAt.Z}, false};
    // Suspend prediction only for this character. All gameplay sweeps and the
    // decision to complete or abort belong to the server.
    PausedMove = Move;
    Move->StopMovementImmediately();
    Move->SetComponentTickEnabled(false);
    Player->SetActorLocation(StartAt, false, nullptr, ETeleportType::TeleportPhysics);
    Arms.Attach(*Player, Path);
}

void ULedgeGrabLink::TickOwner(ACharacter* Player, double Delta, bool Enable, bool AllowAir)
{
    if (Ready && (!SentOptions || Enabled != Enable || Airborne != AllowAir))
    {
        SentOptions = true;
        Enabled = Enable;
        Airborne = AllowAir;
        ServerOptions(Enable, AllowAir);
    }
    if (!PausedMove.IsValid() && !Playing.IsValid()) return;
    Elapsed += Delta;
    auto* Move = PausedMove.Get();
    if (!Player || Playing.Get() != Player || !Move || !Move->IsActive()
        || Elapsed > Path.Path.EndTime() + 1.0)
    {
        StopPlayback();
        return;
    }
    Player->ConsumeMovementInputVector();
    if (!SentCancel && (!Enable || Move->bWantsToCrouch || Player->bIsCrouched))
    {
        ServerLetGo(Serial);
        SentCancel = true;
    }
    const double Progress = FMath::Min(Elapsed, Path.Path.EndTime());
    Player->SetActorLocation(Path.Position(Progress), true);
    Arms.Update(Path.Path, Progress);
}

void ULedgeGrabLink::ClientFinish_Implementation(ACharacter* Player, uint32 Sequence, FVector Location)
{
    if (Sequence != Serial || !IsValid(Player) || Player != Playing.Get()) return;
    if (auto* Controller = Cast<APlayerController>(GetOwner()); Controller && Controller->GetPawn() == Player)
        Player->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
    StopPlayback();
}

void ULedgeGrabLink::StopPlayback()
{
    Arms.Detach();
    if (auto* Move = PausedMove.Get())
    {
        if (auto* Player = Playing.Get()) Player->ConsumeMovementInputVector();
        if (Move->IsActive()) Move->SetComponentTickEnabled(true);
    }
    PausedMove.Reset();
    Playing.Reset();
}

void ULedgeGrabLink::OnUnregister()
{
    StopPlayback();
    Super::OnUnregister();
}
