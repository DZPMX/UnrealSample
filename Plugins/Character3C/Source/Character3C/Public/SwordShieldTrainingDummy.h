#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SwordShieldTrainingDummy.generated.h"

class UStaticMeshComponent;
class USwordShieldLockOnTargetComponent;

/** A training dummy to lock on to. It blocks everything and does not react to attacks. */
UCLASS()
class CHARACTER3C_API ASwordShieldTrainingDummy : public AActor
{
	GENERATED_BODY()

public:
	ASwordShieldTrainingDummy();

private:
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> DummyMesh;

	/** Where the character locks on to the dummy. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USwordShieldLockOnTargetComponent> LockOnTarget;
};
