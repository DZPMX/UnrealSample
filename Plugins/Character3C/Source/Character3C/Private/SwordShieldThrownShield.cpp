#include "SwordShieldThrownShield.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Math/OrientedBox.h"

namespace SwordShieldThrownShield
{
	/** Radius of the sweep sphere: about the shield's half height, so its edge meets a wall when the sphere does. */
	constexpr float CollisionRadius = 20.0f;

	/** Ease exponents: wind-ins accelerate from rest, settles decelerate to rest. */
	constexpr float EaseExponent = 2.0f;

	/** The return accelerates from rest and arrives at 1.5 times its average speed. */
	constexpr float ReturnEaseExponent = 1.5f;

	/** The shield lying flat (face normal, local X, pointing up), turned SpinDegrees about the vertical. */
	FQuat FlatRotation(float SpinDegrees)
	{
		const FQuat FaceUp = FRotationMatrix::MakeFromX(FVector::UpVector).ToQuat();
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(SpinDegrees)) * FaceUp;
	}

	/**
	 * The shield flying along Velocity with the horizontal heading Heading: FlatRotation(SpinDegrees) pitched about
	 * the horizontal axis across Heading until its plane contains Velocity, so its leading edge points along the path.
	 */
	FQuat FlightRotation(const FVector& Heading, const FVector& Velocity, float SpinDegrees)
	{
		const double PathPitch = FMath::Atan2(Velocity.Z, Velocity.Size2D());
		// Rotating about Up x Heading by a positive angle turns the heading downward, so a climb takes a negative angle.
		const FVector PitchAxis = FVector::CrossProduct(FVector::UpVector, Heading);
		return FQuat(PitchAxis, -PathPitch) * FlatRotation(SpinDegrees);
	}
}

ASwordShieldThrownShield::ASwordShieldThrownShield()
{
	PrimaryActorTick.bCanEverTick = true;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(SwordShieldThrownShield::CollisionRadius);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	RootComponent = Collision;

	ShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldMesh"));
	ShieldMesh->SetupAttachment(Collision);
	ShieldMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ASwordShieldThrownShield::Launch(const FVector& AimOrigin, const FVector& AimDirection, USkeletalMeshComponent& InCatchMesh,
	FName InCatchBone, const FTransform& InShieldInBone)
{
	CatchMesh = &InCatchMesh;
	CatchBone = InCatchBone;
	ShieldInBone = InShieldInBone;
	Collision->IgnoreActorWhenMoving(InCatchMesh.GetOwner(), true);
	// The return reads the hand's pose: once the mesh has ticked it is the pose of this frame (the mesh's tick
	// completes only when its animation has been evaluated).
	AddTickPrerequisiteComponent(&InCatchMesh);

	SetActorTransform(GetCatchTransform());
	ReleaseRotation = GetActorQuat();
	SpinAngle = 0.0f;

	// The aim point is what the shield's own sweep would block on along the aim ray. The ray starts level with the
	// hand, so nothing between the aim origin and the thrower is taken for it.
	const FVector ReleaseLocation = GetActorLocation();
	const FVector AimAxis = AimDirection.GetSafeNormal();
	const FVector RayStart = AimOrigin + AimAxis * FMath::Max(FVector::DotProduct(ReleaseLocation - AimOrigin, AimAxis), 0.0);
	const FVector RayEnd = RayStart + AimAxis * ThrowRange;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(ThrownShieldAim), false, this);
	QueryParams.AddIgnoredActor(InCatchMesh.GetOwner());
	FHitResult AimHit;
	const bool bAimHit = GetWorld()->LineTraceSingleByChannel(AimHit, RayStart, RayEnd, Collision->GetCollisionObjectType(), QueryParams,
		FCollisionResponseParams(Collision->GetCollisionResponseToChannels()));
	const FVector AimPoint = bAimHit ? FVector(AimHit.ImpactPoint) : RayEnd;

	const FVector Direction = (AimPoint - ReleaseLocation).GetSafeNormal(UE_SMALL_NUMBER, AimAxis);
	Velocity = Direction * ThrowSpeed;
	FlightHeading = Direction.GetSafeNormal2D(UE_SMALL_NUMBER, AimAxis.GetSafeNormal2D());
	AimPointDistance = FVector::Dist(ReleaseLocation, AimPoint);
	DistanceTravelled = 0.0f;
	State = EState::Flying;
	StateTime = 0.0f;
}

void ASwordShieldThrownShield::Recall(const FVector& ArcSide)
{
	if (IsRecalled())
	{
		return;
	}

	ReturnArcSide = ArcSide.GetSafeNormal2D();
	if (State == EState::Lodging || State == EState::Lodged)
	{
		State = EState::Wobbling;
		StateTime = 0.0f;
	}
	else
	{
		BeginReturn();
	}
}

bool ASwordShieldThrownShield::IsRecalled() const
{
	return State == EState::Wobbling || State == EState::Returning;
}

TOptional<float> ASwordShieldThrownShield::GetTimeUntilCaught() const
{
	if (State != EState::Returning)
	{
		return {};
	}
	return FMath::Max(ReturnDuration - StateTime, 0.0f);
}

void ASwordShieldThrownShield::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	StateTime += DeltaSeconds;
	switch (State)
	{
	case EState::Flying:
		TickFlying(DeltaSeconds);
		break;
	case EState::Lodging:
		TickLodging();
		break;
	case EState::Wobbling:
		TickWobbling();
		break;
	case EState::Returning:
		TickReturning(DeltaSeconds);
		break;
	case EState::Lost:
	case EState::Lodged:
		break;
	}
}

void ASwordShieldThrownShield::TickFlying(float DeltaSeconds)
{
	if (DistanceTravelled >= AimPointDistance)
	{
		Velocity.Z += GetWorld()->GetGravityZ() * DeltaSeconds;
	}

	SpinAngle += FlightSpinRate * DeltaSeconds;
	const float FlattenAlpha = FMath::Clamp(StateTime / FlattenTime, 0.0f, 1.0f);
	const FQuat Rotation = FQuat::Slerp(ReleaseRotation, SwordShieldThrownShield::FlightRotation(FlightHeading, Velocity, SpinAngle),
		FMath::InterpEaseOut(0.0f, 1.0f, FlattenAlpha, SwordShieldThrownShield::EaseExponent));

	const FVector Step = Velocity * DeltaSeconds;
	FHitResult Hit;
	SetActorLocationAndRotation(GetActorLocation() + Step, Rotation, true, &Hit);
	if (Hit.bBlockingHit)
	{
		Lodge(Hit);
		return;
	}
	DistanceTravelled += Step.Size();

	// Below the world's kill height nothing is left to hit: the shield stops there until it is recalled.
	const TObjectPtr<AWorldSettings> WorldSettings = GetWorldSettings();
	if (WorldSettings->AreWorldBoundsChecksEnabled() && GetActorLocation().Z < WorldSettings->KillZ)
	{
		Velocity = FVector::ZeroVector;
		State = EState::Lost;
		StateTime = 0.0f;
	}
}

void ASwordShieldThrownShield::Lodge(const FHitResult& Hit)
{
	const FVector HitLocation = GetActorLocation();
	const FQuat HitRotation = GetActorQuat();

	// Depth to dig along the surface normal: from where the shield's farthest point toward the surface is now to
	// EmbedDepth past the surface. The boss on the shield's face puts the mesh's bounds off its pivot.
	const FBoxSphereBounds MeshBounds = ShieldMesh->GetStaticMesh() ? ShieldMesh->GetStaticMesh()->GetBounds()
		: FBoxSphereBounds(FVector::ZeroVector, FVector(SwordShieldThrownShield::CollisionRadius), SwordShieldThrownShield::CollisionRadius);
	const FVector Extent = MeshBounds.BoxExtent;
	FOrientedBox Shield;
	Shield.Center = HitRotation.RotateVector(MeshBounds.Origin);
	Shield.AxisX = HitRotation.GetAxisX();
	Shield.AxisY = HitRotation.GetAxisY();
	Shield.AxisZ = HitRotation.GetAxisZ();
	Shield.ExtentX = Extent.X;
	Shield.ExtentY = Extent.Y;
	Shield.ExtentZ = Extent.Z;
	const float ReachTowardSurface = Shield.Project(-Hit.ImpactNormal).Max;
	const double DistanceToSurface = FVector::DotProduct(HitLocation - Hit.ImpactPoint, Hit.ImpactNormal);
	const double DigDepth = DistanceToSurface - ReachTowardSurface + EmbedDepth;

	// Per unit of depth: one unit straight in, plus the along-surface part (at most one unit) of the flight direction.
	const FVector AlongSurface = FVector::VectorPlaneProject(Velocity.GetSafeNormal(), Hit.ImpactNormal);
	const FVector WorldLodgedLocation = HitLocation + (AlongSurface - Hit.ImpactNormal) * DigDepth;

	// The shield stays in what it hit, also when that moves.
	const TObjectPtr<UPrimitiveComponent> Surface = Hit.GetComponent();
	FTransform SurfaceTransform = FTransform::Identity;
	if (Surface)
	{
		AttachToComponent(Surface, FAttachmentTransformRules::KeepWorldTransform);
		SurfaceTransform = Surface->GetComponentTransform();
	}
	LodgeStartLocation = SurfaceTransform.InverseTransformPosition(HitLocation);
	LodgedLocation = SurfaceTransform.InverseTransformPosition(WorldLodgedLocation);
	LodgedRotation = SurfaceTransform.InverseTransformRotation(HitRotation);
	PullOutOffset = SurfaceTransform.InverseTransformVector(Hit.ImpactNormal * EmbedDepth);

	Velocity = FVector::ZeroVector;
	State = EState::Lodging;
	StateTime = 0.0f;
}

void ASwordShieldThrownShield::TickLodging()
{
	const float Alpha = FMath::Clamp(StateTime / LodgeTime, 0.0f, 1.0f);
	const float Eased = FMath::InterpEaseOut(0.0f, 1.0f, Alpha, SwordShieldThrownShield::EaseExponent);
	SetActorRelativeLocation(FMath::Lerp(LodgeStartLocation, LodgedLocation, Eased));

	if (Alpha >= 1.0f)
	{
		State = EState::Lodged;
		StateTime = 0.0f;
	}
}

void ASwordShieldThrownShield::TickWobbling()
{
	const float Alpha = FMath::Clamp(StateTime / WobbleTime, 0.0f, 1.0f);
	const float Angle = WobbleAngle * (1.0f - Alpha) * FMath::Sin(UE_TWO_PI * WobbleFrequency * StateTime);
	const FQuat Wobble(LodgedRotation.GetAxisY(), FMath::DegreesToRadians(Angle));
	const FVector PullOut = PullOutOffset * FMath::InterpEaseIn(0.0f, 1.0f, Alpha, SwordShieldThrownShield::EaseExponent);
	Collision->SetRelativeLocationAndRotation(LodgedLocation + PullOut, Wobble * LodgedRotation);

	if (Alpha >= 1.0f)
	{
		BeginReturn();
	}
}

void ASwordShieldThrownShield::BeginReturn()
{
	if (!CatchMesh.IsValid())
	{
		Destroy();
		return;
	}

	// The return flies freely, out of what the shield lodged in.
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	ReturnStart = GetActorLocation();
	ReturnStartRotation = GetActorQuat();
	const FVector Target = GetCatchTransform().GetLocation();
	const float Distance = FVector::Dist(ReturnStart, Target);
	ReturnDuration = FMath::Min(ReturnBaseTime + Distance / 100.0f * ReturnTimePerMeter, MaxReturnTime);
	ReturnControlPoint = (ReturnStart + Target) * 0.5f
		+ ReturnArcSide * FMath::Min(Distance * ReturnArcSideFraction, MaxReturnArcSide)
		+ FVector::UpVector * FMath::Min(Distance * ReturnArcLiftFraction, MaxReturnArcLift);
	State = EState::Returning;
	StateTime = 0.0f;
}

void ASwordShieldThrownShield::TickReturning(float DeltaSeconds)
{
	if (!CatchMesh.IsValid())
	{
		Destroy();
		return;
	}

	const FTransform Catch = GetCatchTransform();
	const float Alpha = FMath::Clamp(StateTime / ReturnDuration, 0.0f, 1.0f);
	const float PathAlpha = FMath::InterpEaseIn(0.0f, 1.0f, Alpha, SwordShieldThrownShield::ReturnEaseExponent);
	// Quadratic Bezier from the start through the control point to the current hand position.
	const FVector Location = FMath::Lerp(FMath::Lerp(ReturnStart, ReturnControlPoint, PathAlpha),
		FMath::Lerp(ReturnControlPoint, Catch.GetLocation(), PathAlpha), PathAlpha);

	SpinAngle += ReturnSpinRate * DeltaSeconds;
	const float FlattenAlpha = FMath::Clamp(StateTime / FlattenTime, 0.0f, 1.0f);
	const FQuat Flying = FQuat::Slerp(ReturnStartRotation, SwordShieldThrownShield::FlatRotation(SpinAngle),
		FMath::InterpEaseOut(0.0f, 1.0f, FlattenAlpha, SwordShieldThrownShield::EaseExponent));
	const float AlignAlpha = FMath::Clamp((StateTime - (ReturnDuration - CatchAlignTime)) / CatchAlignTime, 0.0f, 1.0f);
	const FQuat Rotation = FQuat::Slerp(Flying, Catch.GetRotation(),
		FMath::InterpEaseIn(0.0f, 1.0f, AlignAlpha, SwordShieldThrownShield::EaseExponent));
	SetActorLocationAndRotation(Location, Rotation);

	if (Alpha >= 1.0f)
	{
		OnReturned.ExecuteIfBound();
		Destroy();
	}
}

FTransform ASwordShieldThrownShield::GetCatchTransform() const
{
	FTransform Bone = CatchMesh->GetSocketTransform(CatchBone);
	Bone.SetScale3D(FVector::OneVector);  // the character hides the bone (scales it to zero) while the shield is away
	return ShieldInBone * Bone;
}
