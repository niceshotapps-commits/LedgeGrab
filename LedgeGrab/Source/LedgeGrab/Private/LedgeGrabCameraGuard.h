#pragma once

#include "Camera/CameraModifier.h"
#include "LedgeGrabCameraGuard.generated.h"

class ACharacter;

UCLASS()
class ULedgeGrabCameraGuard final : public UCameraModifier
{
    GENERATED_BODY()

public:
    ULedgeGrabCameraGuard(const FObjectInitializer& Init);
    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& View) override;

    TWeakObjectPtr<ACharacter> Pioneer;
    static bool Protect(ACharacter& Player, FMinimalViewInfo& View);
};
