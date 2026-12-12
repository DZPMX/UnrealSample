#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SwordShieldThrownShield.generated.h"

class USkeletalMeshComponent;
class USphereComponent;
class UStaticMeshComponent;

DECLARE_DELEGATE(FOnThrownShieldReturned);

/**
 * The shield while it is away from the character's hand.
 *
 * Launch throws it at the aim point: what the aim ray hits within ThrowRange past the hand, or the ray's end.
 * It flies straight there, spinning like a disc whose plane follows its flight path, and falls once it passes
 * an aim point it did not hit; below the world's KillZ (while the world's bounds checks are enabled) it stops.
 * At the first blocking hit it stops spinning, lodges in the component it hit (moving with it from then on) and,
 * over LodgeTime, digs EmbedDepth into the surface without turning. Recall brings it back: a lodged shield first
 * wobbles itself free for WobbleTime, a flying, falling or stopped one turns back at once. The return follows a curve that
 * bows out to the side given to Recall, accelerates, re-aims at the moving hand every tick and passes
 * through everything. Its duration grows with the distance, but less than proportionally, so longer
 * returns fly faster. Over its last CatchAlignTime the shield turns to the hand's orientation; on arrival
 * it calls OnReturned and destroys itself.
 *
 * The transform it returns to is ShieldInBone relative to the catch bone, so the actor ends exactly where
 * the hand holds the shield. It ticks after the catch mesh, so it follows the hand's pose of the same frame.
 * ShieldMesh must have its pivot at the shield's center and its face normal along local X.
 */
UCLASS()
class CHARACTER3C_API ASwordShieldThrownShield : public AActor
{
	GENERATED_BODY()

public:
	ASwordShieldThrownShield();

	/**
	 * Places the shield in the hand (InShieldInBone relative to InCatchBone of InCatchMesh) and throws it at the
	 * aim point of the ray from AimOrigin along AimDirection. The shield later returns to the same place in the hand.
	 */
	void Launch(const FVector& AimOrigin, const FVector& AimDirection, USkeletalMeshComponent& InCatchMesh, FName InCatchBone,
		const FTransform& InShieldInBone);

	/** Starts bringing the shield back; the return path bows out toward the horizontal ArcSide direction. */
	void Recall(const FVector& ArcSide);

	/** Recall has been called: the shield is wobbling free or flying back. */
	bool IsRecalled() const;

	/** Seconds until the shield reaches the hand while it flies back; unset before that. */
	TOptional<float> GetTimeUntilCaught() const;

	/** Called when the returning shield reaches the hand, just before it destroys itself. */
	FOnThrownShieldReturned OnReturned;

	virtual void Tick(float DeltaSeconds) override;

private:
	enum class EState : uint8
	{
		Flying,
		/** Fell below the world's KillZ: stays where it is until recalled. */
		Lost,
		Lodging,
		Lodged,
		Wobbling,
		Returning,
	};

	void TickFlying(float DeltaSeconds);
	void TickLodging();
	void TickWobbling();
	void TickReturning(float DeltaSeconds);

	/**
	 * Attaches the shield to the component Hit struck and starts digging it in. It keeps its orientation and ends
	 * with its farthest point toward the surface EmbedDepth inside it. Per unit of depth it moves one unit straight
	 * in and on along the surface by the along-surface part of its flight direction (at most one unit), so it keeps
	 * some of its momentum without sliding further than it digs.
	 */
	void Lodge(const FHitResult& Hit);

	void BeginReturn();

	/** World transform of the shield held in the hand. Requires a valid CatchMesh. */
	FTransform GetCatchTransform() const;

	/** Collision used to sweep the outward flight; the shield ignores its thrower. */
	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ShieldMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1", Units = "cm/s"))
	float ThrowSpeed = 3000.0f;

	/**
	 * Reach of the aim ray past the hand, measured along the ray from the point level with the hand. The shield flies
	 * straight to what the ray hits, or to the ray's end and then falls.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0", Units = "cm"))
	float ThrowRange = 2000.0f;

	/** Time the shield takes to turn from its orientation in the hand to its flight orientation. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.01", Units = "s"))
	float FlattenTime = 0.1f;

	/** Spin about its face normal while it flies out. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (Units = "deg/s"))
	float FlightSpinRate = 1080.0f;

	/** How far the shield's farthest point toward a surface digs into it. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0", Units = "cm"))
	float EmbedDepth = 8.0f;

	/** Time the shield takes to dig into what it hits. */
	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.01", Units = "s"))
	float LodgeTime = 0.08f;

	/** Time a recalled lodged shield wobbles before it pulls free and flies back. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0.01", Units = "s"))
	float WobbleTime = 0.4f;

	/** Starting amplitude of the wobble; it dies down over WobbleTime. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0", Units = "deg"))
	float WobbleAngle = 6.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0", Units = "Hz"))
	float WobbleFrequency = 9.0f;

	/** Return time for a zero distance; ReturnTimePerMeter is added for each metre. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0.05", Units = "s"))
	float ReturnBaseTime = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0", Units = "s"))
	float ReturnTimePerMeter = 0.025f;

	/** Longest return time, whatever the distance. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0.05", Units = "s"))
	float MaxReturnTime = 0.8f;

	/** Sideways bow of the return path, as a fraction of the return distance, at most MaxReturnArcSide. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0"))
	float ReturnArcSideFraction = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0", Units = "cm"))
	float MaxReturnArcSide = 400.0f;

	/** Upward bow of the return path, as a fraction of the return distance, at most MaxReturnArcLift. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0"))
	float ReturnArcLiftFraction = 0.1f;

	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0", Units = "cm"))
	float MaxReturnArcLift = 150.0f;

	/** Spin about the vertical while it flies back. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (Units = "deg/s"))
	float ReturnSpinRate = 1800.0f;

	/** Time before the catch over which the shield turns to the hand's orientation. */
	UPROPERTY(EditDefaultsOnly, Category = "Return", meta = (ClampMin = "0.01", Units = "s"))
	float CatchAlignTime = 0.12f;

	EState State = EState::Flying;

	/** Seconds since the current state began. */
	float StateTime = 0.0f;

	FVector Velocity = FVector::ZeroVector;
	float DistanceTravelled = 0.0f;
	float SpinAngle = 0.0f;

	/** Distance from the release point to the aim point; past it, the shield falls. */
	float AimPointDistance = 0.0f;

	/** Horizontal direction of the outward flight; the flight orientation pitches about the axis across it. */
	FVector FlightHeading = FVector::ForwardVector;

	/** Orientation in the hand when thrown; the flight orientation takes over from it over FlattenTime. */
	FQuat ReleaseRotation = FQuat::Identity;

	// The lodge is kept relative to the component the shield is attached to, or in world space without one.

	/** Location at the hit; the shield moves from it to LodgedLocation over LodgeTime. */
	FVector LodgeStartLocation = FVector::ZeroVector;

	FVector LodgedLocation = FVector::ZeroVector;
	FQuat LodgedRotation = FQuat::Identity;

	/** Offset, EmbedDepth long in the world, that pulls a lodged shield back out of the surface. */
	FVector PullOutOffset = FVector::ZeroVector;

	FVector ReturnArcSide = FVector::ZeroVector;
	FVector ReturnStart = FVector::ZeroVector;
	FVector ReturnControlPoint = FVector::ZeroVector;
	FQuat ReturnStartRotation = FQuat::Identity;
	float ReturnDuration = 0.0f;

	TWeakObjectPtr<USkeletalMeshComponent> CatchMesh;
	FName CatchBone;
	FTransform ShieldInBone = FTransform::Identity;
};
