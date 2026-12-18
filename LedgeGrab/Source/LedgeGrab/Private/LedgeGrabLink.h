#pragma once

#include "Components/ActorComponent.h"
#include "Ledge.h"
#include "Reach.h"
#include "LedgeGrabLink.generated.h"

class APlayerController;
class UCharacterMovementComponent;

// Dynamic component on a guest's player controller. Its channel is private to
// that guest. Only the server chooses a ledge or sends movement coordinates.
UCLASS(Transient)
class ULedgeGrabLink final : public UActorComponent
{
    GENERATED_BODY()

public:
    ULedgeGrabLink();
    static bool HasCompatibleMod(APlayerController& Controller);
    static bool CompatibleVersion(UObject& RemoteCalls);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    virtual void OnUnregister() override;

    UPROPERTY(Replicated)
    bool Ready = false;

    bool Enabled = false;
    bool Airborne = false;
    bool Cancelled = false;

    void Start(ACharacter& Player, const LedgeGrab::FLedge& Ledge);
    void Finish(ACharacter& Player);
    void TickOwner(ACharacter* Player, double Delta, bool Enable, bool AllowAir);

    UFUNCTION(Server, Reliable)
    void ServerOptions(bool Enable, bool AllowAir);
    UFUNCTION(Server, Reliable)
    void ServerLetGo(uint32 Sequence);
    UFUNCTION(Client, Reliable)
    void ClientPull(ACharacter* Player, uint32 Sequence, FVector StartAt, FVector Catch,
                    FVector Crest, FVector End, FVector Lip, FVector Inward);
    UFUNCTION(Client, Reliable)
    void ClientFinish(ACharacter* Player, uint32 Sequence, FVector Location);

private:
    uint32 Serial = 0;
    bool SentOptions = false;
    bool SentCancel = false;
    TWeakObjectPtr<ACharacter> Playing;
    TWeakObjectPtr<UCharacterMovementComponent> PausedMove;
    LedgeGrab::FLedge Path{};
    LedgeGrab::FReach Arms;
    double Elapsed = 0;

    void StopPlayback();
};
