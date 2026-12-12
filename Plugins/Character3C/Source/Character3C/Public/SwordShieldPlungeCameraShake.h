#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "SwordShieldPlungeCameraShake.generated.h"

/** Heavy downward jolt played when the plunge lands (a wave oscillator pattern). */
UCLASS()
class CHARACTER3C_API USwordShieldPlungeCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	USwordShieldPlungeCameraShake(const FObjectInitializer& ObjectInitializer);
};
