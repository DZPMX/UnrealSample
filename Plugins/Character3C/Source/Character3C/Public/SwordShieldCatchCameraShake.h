#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "SwordShieldCatchCameraShake.generated.h"

/** Short, sharp camera jolt played when the thrown shield lands back in the hand (a wave oscillator pattern). */
UCLASS()
class CHARACTER3C_API USwordShieldCatchCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	USwordShieldCatchCameraShake(const FObjectInitializer& ObjectInitializer);
};
