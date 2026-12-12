#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "SwordShieldLockOnTargetComponent.generated.h"

/**
 * A point the sword-and-shield character can lock on to. While locked on, the character faces it and the camera
 * turns toward it, so place it where they should aim, such as at a target's chest.
 */
UCLASS(ClassGroup = "Character3C", meta = (BlueprintSpawnableComponent))
class CHARACTER3C_API USwordShieldLockOnTargetComponent : public USceneComponent
{
	GENERATED_BODY()
};
