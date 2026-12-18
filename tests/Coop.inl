// Isolated Steam test only. Pump the local connection before the menu opens.
#include "Engine/NetDriver.h"
#include "Engine/PendingNetGame.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/PlatformProcess.h"

static void PrepareCoopTest(const FActorsInitializedParams& Params, TFunctionRef<void(UWorld*)> TickMod)
{
    auto* World = Params.World;
    const bool Host = FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabHost"));
    const bool Guest = FParse::Param(FCommandLine::Get(), TEXT("LedgeGrabGuest"));
    if ((!Host && !Guest) || !World->IsGameWorld() || !World->GetMapName().Contains(TEXT("Menu"))) return;
    int32 Port = 0;
    if (!FParse::Value(FCommandLine::Get(), TEXT("LedgeGrabPort="), Port) || Port < 1024 || Port > 65535) return;
    for (auto& Driver : GEngine->NetDriverDefinitions)
    {
        if (Driver.DefName != NAME_GameNetDriver) continue;
        Driver.DriverClassName = Driver.DriverClassNameFallback = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
    }
    const FVector Origin(21000, 21000, 36000);
    auto* Floor = World->SpawnActor<AActor>();
    auto* Platform = NewObject<UBoxComponent>(Floor);
    Floor->SetRootComponent(Platform);
    Platform->SetBoxExtent({100, 160, 50});
    Platform->SetCollisionProfileName(TEXT("BlockAll"));
    Platform->SetWorldLocation(Origin + FVector(160, 0, -50));
    Platform->RegisterComponent();
    auto* Pioneer = LoadClass<ACharacter>(nullptr, TEXT("/Game/FactoryGame/Character/Player/Char_Player.Char_Player_C"));
    auto& Context = GEngine->GetWorldContextFromWorldChecked(World);
    if (Host)
    {
        // Use the normal gameplay controller so SML can record the connecting mod list.
        auto* Class = FindObject<UClass>(nullptr, TEXT("/Script/FactoryGame.FGPlayerController"));
        auto* Calls = FindObject<UClass>(nullptr, TEXT("/Script/SML.SMLRemoteCallObject"));
        World->GetAuthGameMode()->PlayerControllerClass = Class;
        World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([Class, Calls](AActor* Actor)
        {
            if (!Actor->IsA(Class)) return;
            struct { UClass* Class; UObject* Result; } Args{Calls, nullptr};
            Actor->ProcessEvent(Actor->FindFunctionChecked(TEXT("RegisterRemoteCallObjectClass")), &Args);
        }));
        FURL URL = World->URL;
        URL.Port = Port;
        const bool Listening = World->Listen(URL);
        UE_LOG(LogLedgeGrab, Display, TEXT("Loopback listen %d"), Listening);
        GLog->Flush();
        if (!Listening) { FPlatformMisc::RequestExit(true); return; }
    }
    else
    {
        FURL URL(nullptr, *FString::Printf(TEXT("127.0.0.1:%d"), Port), TRAVEL_Absolute);
        auto* Pending = NewObject<UPendingNetGame>();
        Context.PendingNetGame = Pending;
        Pending->Initialize(URL);
        Pending->InitNetDriver();
        double Deadline = FPlatformTime::Seconds() + 15;
        while (Pending->ConnectionError.IsEmpty() && !Pending->bSuccessfullyConnected && FPlatformTime::Seconds() < Deadline)
        {
            Pending->Tick(.016);
            FPlatformProcess::Sleep(.016f);
        }
        UE_LOG(LogLedgeGrab, Display, TEXT("Loopback connect %d %s"), Pending->bSuccessfullyConnected, *Pending->ConnectionError);
        GLog->Flush();
        if (!Pending->bSuccessfullyConnected) { FPlatformMisc::RequestExit(true); return; }
        auto* Incoming = Pending->GetNetDriver();
        Incoming->NetDriverName = NAME_GameNetDriver;
        World->SetNetDriver(Incoming);
        Incoming->SetWorld(World);
        Incoming->Notify = World;
        Pending->SendJoin();
    }
    UNetDriver* Driver = World->GetNetDriver();
    bool Reported = false, Ready = false, Started = false, Passed = false;
    int Frames = 0, Retry = 0;
    bool Cancelled = false;
    double Deadline = FPlatformTime::Seconds() + (Host ? 65 : 15);
    while (Driver && FPlatformTime::Seconds() < Deadline)
    {
        ++GFrameCounter;
        World->TimeSeconds += .016;
        Driver->TickDispatch(.016);
        Driver->PostTickDispatch();
        for (auto It = World->GetPlayerControllerIterator(); It; ++It)
        {
            auto* PC = It->Get();
            if (!IsValid(PC) || PC->IsLocalController() == Host) continue;
            if (!Reported)
            {
                UE_LOG(LogLedgeGrab, Display, TEXT("Connected controller %s, pawn %s, mod %d"),
                    *PC->GetClass()->GetName(), *GetNameSafe(PC->GetPawn()), Host && ULedgeGrabLink::HasCompatibleMod(*PC));
                Reported = true;
                GLog->Flush();
                if (Host)
                {
                    auto* Pawn = World->SpawnActor<ACharacter>(Pioneer, Origin, FRotator::ZeroRotator);
                    if (Pawn)
                    {
                        PC->Possess(Pawn);
                        Pawn->SetReplicates(true);
                        Pawn->ForceNetUpdate();
                    }
                }
            }
            auto* Player = Cast<ACharacter>(PC->GetPawn());
            if (!Player) continue;
            auto* Move = Player->GetCharacterMovement();
            auto* Link = PC->FindComponentByClass<ULedgeGrabLink>();
            if (Host && !PC->HasActorBegunPlay()) PC->DispatchBeginPlay();
            if (Guest && !Ready) Move->SetComponentTickEnabled(true);
            if (!Ready && Link && Link->Enabled)
            {
                UE_LOG(LogLedgeGrab, Display, TEXT("Guest options synchronized"));
                Ready = true;
            }
            const auto SetInput = [Move](double X)
            {
                auto* Accel = FindFProperty<FStructProperty>(Move->GetClass(), TEXT("Acceleration"));
                *Accel->ContainerPtrToValuePtr<FVector>(Move) = FVector(X,0,0);
            };
            if (Host && Ready && (Frames == 0 || (Retry && Frames == Retry)))
            {
                Player->SetActorLocation(Origin);
                Move->SetMovementMode(MOVE_Falling);
                Move->Velocity.Z = -300;
                SetInput(1000);
            }
            if (Guest && Started && !Cancelled) Move->bWantsToCrouch = true;
            TickMod(World);
            if (!Ready) continue;
            const FVector Offset = Player->GetActorLocation() - Origin;
            if (++Frames % 60 == 2)
            {
                UE_LOG(LogLedgeGrab, Display, TEXT("Position %s, paused %d, mode %d, authority %d"),
                    *Offset.ToString(), !Move->IsComponentTickEnabled(), int(Move->MovementMode), PC->HasAuthority());
                GLog->Flush();
            }
            const bool Locked = Host ? Move->MovementMode == MOVE_None : !Move->IsComponentTickEnabled();
            if (Locked) Started = true;
            if (Started && !Locked && !Cancelled && Offset.X < 60 && Frames < 45 && (!Host || Link->Cancelled))
            {
                Cancelled = true;
                Started = false;
                Move->bWantsToCrouch = false;
                if (Host)
                {
                    SetInput(0);
                    Retry = Frames + 15;
                }
                UE_LOG(LogLedgeGrab, Display, TEXT("Guest cancellation confirmed"));
            }
            if (!Passed && Cancelled && Started && !Locked && Offset.X > 60 && Offset.Z > 90 && Frames < 85)
            {
                UE_LOG(LogLedgeGrab, Display, TEXT("Coop PASS at %s"), *Offset.ToString());
                GLog->Flush();
                Passed = true;
            }
        }
        Driver->TickFlush(.016);
        Driver->PostTickFlush();
        FPlatformProcess::Sleep(.016f);
    }
    GLog->Flush();
    FPlatformMisc::RequestExit(true);
}
