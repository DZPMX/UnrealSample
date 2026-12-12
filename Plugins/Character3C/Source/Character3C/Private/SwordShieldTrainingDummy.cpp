#include "SwordShieldTrainingDummy.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "SwordShieldLockOnTargetComponent.h"

ASwordShieldTrainingDummy::ASwordShieldTrainingDummy()
{
	PrimaryActorTick.bCanEverTick = false;

	DummyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DummyMesh"));
	DummyMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	RootComponent = DummyMesh;

	LockOnTarget = CreateDefaultSubobject<USwordShieldLockOnTargetComponent>(TEXT("LockOnTarget"));
	LockOnTarget->SetupAttachment(DummyMesh);
}
