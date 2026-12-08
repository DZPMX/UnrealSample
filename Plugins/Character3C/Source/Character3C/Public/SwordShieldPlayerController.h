#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SwordShieldPlayerController.generated.h"

class UInputMappingContext;

/** Adds the sword-and-shield input mapping context and limits the camera pitch. */
UCLASS()
class CHARACTER3C_API ASwordShieldPlayerController : public APlayerController
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	/** Lowest camera pitch; negative values look down at the character. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "-89", ClampMax = "89", Units = "deg"))
	float ViewPitchMin = -60.0f;

	/** Highest camera pitch; positive values look up from below the character. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "-89", ClampMax = "89", Units = "deg"))
	float ViewPitchMax = 30.0f;
};
