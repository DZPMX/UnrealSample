#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SwordShieldCharacter.generated.h"

class ASwordShieldThrownShield;
class UAnimInstance;
class UAnimMontage;
class UAnimSequenceBase;
class UCameraComponent;
class UCameraShakeBase;
class UInputAction;
class USpringArmComponent;
struct FInputActionValue;

/** Montage-driven action the character is performing. None means free locomotion. */
UENUM()
enum class ESwordShieldAction : uint8
{
	None,
	LightAttack,
	Charge,
	SpinAttack,
	Whirlwind,
	Dodge,
	ShieldThrow,
	ShieldRecall,
};

/**
 * Third-person sword-and-shield character.
 *
 * The light attack input is tapped for the combo and held to charge. A tap (a release without charging)
 * chains through LightAttackMontages. Each light attack montage carries an Action Cancel Window notify
 * state that marks its recovery: inside it the next light attack, the charge, the whirlwind and the dodge
 * may start. Taps made before the window are buffered and start the next attack when the window opens.
 *
 * Holding the light attack input for ChargeHoldThreshold starts the charge (or, during a swing, starts it
 * when the cancel window opens). The charge montage loops its charging section, jumps to its charged
 * section after ChargeFullTime, and on release plays the spin attack if fully charged, or ends otherwise.
 *
 * The whirlwind montage loops its loop section while the whirlwind input is held, for at most
 * WhirlwindMaxDuration, and finishes the current turn on release. The dodge picks one of four
 * directional montages relative to the facing direction and moves the character by DodgeDistance
 * with a root motion source over the montage play length.
 *
 * Pressing the shield throw input aims the throw, or recalls the shield while it is away. Aiming plays the
 * throw montage's raise section into its aiming loop; releasing the input goes on to its throw section
 * (straight after the raise when released during it). While the throw action lasts the character faces the
 * camera's heading and may move at ShieldAimMoveSpeedScale, and the camera eases to its aiming placement.
 * At the throw section's Shield Release notify a ThrownShieldClass actor takes over the shield, aimed at
 * what the screen centre looks at, and the shield bone is hidden. The recall montage reaches out and loops
 * its waiting section (movement allowed at ShieldRecallMoveSpeedScale) until the shield arrives; then
 * the bone is shown again, the catch section plays and the camera shakes. The camera pulls back while
 * the shield closes in. The throw and the catch carry Action Cancel Window notify states like the light
 * attacks; the sword actions stay available while the shield is away.
 *
 * While locally player controlled, the capsule is the LocalWind pivot.
 */
UCLASS()
class CHARACTER3C_API ASwordShieldCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASwordShieldCharacter();

	/** Called by the Action Cancel Window notify state when its window begins in Animation. */
	void OnCancelWindowBegin(const UAnimSequenceBase& Animation);

	/** Called by the Action Cancel Window notify state when its window ends in Animation. */
	void OnCancelWindowEnd(const UAnimSequenceBase& Animation);

	/** Called by the Shield Release notify of Animation: the shield leaves the hand. */
	void OnShieldReleaseNotify(const UAnimSequenceBase& Animation);

	/** The shield throw is being aimed: the throw action is under way and the shield is still in the hand. */
	bool IsAimingShield() const;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;

private:
	void Move(const FInputActionValue& Value);
	void StopMoveInput();
	void Look(const FInputActionValue& Value);
	void JumpPressed();
	void JumpReleased();
	void LightAttackInputStarted();
	void LightAttackInputReleased();
	void LightAttackTapped();
	void ChargeHoldReached();
	void WhirlwindPressed();
	void WhirlwindReleased();
	void DodgePressed();
	void SprintPressed();
	void SprintReleased();
	void ShieldThrowPressed();
	void ShieldThrowReleased();

	/** Sets the maximum walk speed from the sprint input, reduced while SpeedAction is the whirlwind, the charge, the shield throw or the shield recall. */
	void ApplyMovementSpeed(ESwordShieldAction SpeedAction);

	bool IsOnGround() const;
	bool CanStartActionFromCurrentState() const;

	/** Actions whose montages carry an Action Cancel Window notify state. */
	static bool HasCancelWindow(ESwordShieldAction Action);

	void StartLightAttack(int32 ComboIndex);
	void StartCharge();
	void ChargeFull();
	void ReleaseCharge();
	void StartSpinAttack();
	void StartWhirlwind();
	void FinishWhirlwindAfterCurrentTurn();
	void StartDodge();
	void StartShieldThrow();
	void StartShieldRecall();
	void OnThrownShieldReturned();

	/**
	 * The held shield's pivot and axes in the shield bone's frame. The thrown shield's mesh is posed like the
	 * skinned shield in the reference pose, so this is that pose expressed relative to the bone. Unset when the
	 * mesh has no shield bone.
	 */
	TOptional<FTransform> GetShieldInBoneTransform() const;

	/**
	 * Eases the camera to its aiming placement during the shield throw and back afterwards, and pulls it back as
	 * the returning shield closes in.
	 */
	void UpdateShieldCamera(float DeltaSeconds);

	/** Plays Montage as NewAction, replacing the current action. Returns the play length in seconds, or zero if it did not play. */
	float PlayActionMontage(ESwordShieldAction NewAction, UAnimMontage& Montage);
	void OnActionMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 ActionSerial);

	/** Undoes the movement changes and transient state of CurrentAction. */
	void EndCurrentActionEffects();

	TObjectPtr<UAnimMontage> SelectDodgeMontage(const FVector& WorldDirection) const;
	TObjectPtr<UAnimInstance> GetMeshAnimInstance() const;

	/** Rolls the mesh about its origin toward the inside of the current turn. */
	void UpdateTurnLean(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LightAttackAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> WhirlwindAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> DodgeAction;

	/** Held to run at SprintSpeed instead of walking at WalkSpeed. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SprintAction;

	/** Held to aim the shield throw and released to throw; pressed while the shield is away, recalls it. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ShieldThrowAction;

	/** Maximum ground speed while the sprint input is not held. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float WalkSpeed = 250.0f;

	/** Maximum ground speed while the sprint input is held. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float SprintSpeed = 500.0f;

	/** Light attack combo in order. After the last attack the combo continues from the first. Each montage needs an Action Cancel Window notify state. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Light Attack")
	TArray<TObjectPtr<UAnimMontage>> LightAttackMontages;

	/** Charge montage with a charging section and a charged section, each linked to itself so they loop while the input is held. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge")
	TObjectPtr<UAnimMontage> ChargeMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge")
	FName ChargingSectionName = TEXT("Charging");

	/** Section of ChargeMontage played once the charge is full. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge")
	FName ChargedSectionName = TEXT("Charged");

	/** Spin attack played when a full charge is released. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge")
	TObjectPtr<UAnimMontage> SpinAttackMontage;

	/** How long the light attack input must be held before it charges instead of tapping. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge", meta = (ClampMin = "0.05", Units = "s"))
	float ChargeHoldThreshold = 0.25f;

	/** Charging time until the charge is full and its release spins. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge", meta = (ClampMin = "0.05", Units = "s"))
	float ChargeFullTime = 0.8f;

	/** Maximum ground speed while charging, as a fraction of the walk or sprint speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Charge", meta = (ClampMin = "0", ClampMax = "1"))
	float ChargeMoveSpeedScale = 0.4f;

	/** Whirlwind montage. Its loop section must link to itself so the spin repeats while the input is held. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Whirlwind")
	TObjectPtr<UAnimMontage> WhirlwindMontage;

	/** Section of WhirlwindMontage that loops while the whirlwind input is held. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Whirlwind")
	FName WhirlwindLoopSectionName = TEXT("Default");

	/** Longest time the whirlwind keeps looping while the input is held. The current turn always finishes. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Whirlwind", meta = (ClampMin = "0.1", Units = "s"))
	float WhirlwindMaxDuration = 3.0f;

	/** Maximum ground speed during the whirlwind, as a fraction of the walk or sprint speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Whirlwind", meta = (ClampMin = "0", ClampMax = "1"))
	float WhirlwindMoveSpeedScale = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Dodge")
	TObjectPtr<UAnimMontage> DodgeForwardMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Dodge")
	TObjectPtr<UAnimMontage> DodgeBackwardMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Dodge")
	TObjectPtr<UAnimMontage> DodgeLeftMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Dodge")
	TObjectPtr<UAnimMontage> DodgeRightMontage;

	/** Horizontal distance a dodge covers over the dodge montage play length. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Dodge", meta = (ClampMin = "0", Units = "cm"))
	float DodgeDistance = 250.0f;

	/**
	 * Throw montage: ShieldRaiseSectionName leading into ShieldAimingSectionName, which is linked to itself, then
	 * ShieldThrowSectionName, which needs a Shield Release notify where the shield leaves the hand and an Action
	 * Cancel Window notify state for its recovery.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	TObjectPtr<UAnimMontage> ShieldThrowMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	FName ShieldRaiseSectionName = TEXT("Raise");

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	FName ShieldAimingSectionName = TEXT("Aiming");

	/** Section of ShieldThrowMontage played when the throw input is released. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	FName ShieldThrowSectionName = TEXT("Throw");

	/** Maximum ground speed during the shield throw, as a fraction of the walk or sprint speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw", meta = (ClampMin = "0", ClampMax = "1"))
	float ShieldAimMoveSpeedScale = 0.5f;

	/**
	 * Recall montage: a reach section leading into a waiting section linked to itself, then ShieldCatchSectionName,
	 * which is played when the shield arrives and needs an Action Cancel Window notify state.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	TObjectPtr<UAnimMontage> ShieldRecallMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	FName ShieldCatchSectionName = TEXT("Catch");

	/** Bone the shield is skinned to. It is hidden while the shield is away. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	FName ShieldBoneName = TEXT("shield_hand");

	/** Actor that carries the shield while it is away. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw")
	TSubclassOf<ASwordShieldThrownShield> ThrownShieldClass;

	/** Maximum ground speed while waiting for the recalled shield, as a fraction of the walk or sprint speed. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Shield Throw", meta = (ClampMin = "0", ClampMax = "1"))
	float ShieldRecallMoveSpeedScale = 0.4f;

	/** Camera boom length during the shield throw. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Aim", meta = (ClampMin = "0", Units = "cm"))
	float AimCameraArmLength = 180.0f;

	/** Camera boom socket offset during the shield throw, in the boom's frame: negative Y puts the camera over the left (shield) shoulder. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Aim")
	FVector AimCameraSocketOffset = FVector(0.0f, -60.0f, 30.0f);

	/** How quickly the camera eases to and from its aiming placement (FInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Aim", meta = (ClampMin = "0"))
	float AimCameraInterpSpeed = 12.0f;

	/** How far the camera pulls back as the returning shield arrives. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Catch", meta = (ClampMin = "0", Units = "cm"))
	float CatchCameraPullBack = 35.0f;

	/** Time before the catch over which the camera pulls back. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Catch", meta = (ClampMin = "0.01", Units = "s"))
	float CatchCameraPullTime = 0.25f;

	/** How quickly the camera follows the pull-back and returns after the catch (FInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Catch", meta = (ClampMin = "0"))
	float CatchCameraInterpSpeed = 12.0f;

	/** Played when the shield lands back in the hand. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Shield Catch")
	TSubclassOf<UCameraShakeBase> CatchCameraShake;

	/** Largest roll of the mesh into a turn. Zero disables the turn lean. The mesh rolls about its origin, so place the origin where the body touches the ground. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Turn Lean", meta = (ClampMin = "0", ClampMax = "60", Units = "deg"))
	float MaxTurnLeanAngle = 0.0f;

	/** Lean angle per unit of yaw speed, in degrees of lean per degree per second of turning. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Turn Lean", meta = (ClampMin = "0"))
	float TurnLeanPerYawSpeed = 0.1f;

	/** How quickly the lean follows the turn (FInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Turn Lean", meta = (ClampMin = "0"))
	float TurnLeanInterpSpeed = 8.0f;

	ESwordShieldAction CurrentAction = ESwordShieldAction::None;

	/** Increases with every action montage played; blending-out callbacks of earlier plays are stale and ignored. */
	uint32 CurrentActionSerial = 0;

	/** Montage of CurrentAction. Cancel window notifies from any other animation are ignored. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveActionMontage;

	/** Index into LightAttackMontages of the current or last light attack. */
	int32 LightAttackComboIndex = 0;

	bool bLightAttackBuffered = false;
	bool bCancelWindowOpen = false;
	bool bWhirlwindInputHeld = false;

	bool bLightAttackInputHeld = false;
	/** The current light attack press has been held past ChargeHoldThreshold. */
	bool bChargeHoldReached = false;
	bool bChargeFull = false;

	FTimerHandle ChargeHoldTimer;
	FTimerHandle ChargeFullTimer;

	bool bSprintInputHeld = false;

	FTimerHandle WhirlwindDurationTimer;

	/** The shield while it is away from the hand; null while it is held. */
	UPROPERTY(Transient)
	TObjectPtr<ASwordShieldThrownShield> ThrownShield;

	/** Camera boom length and socket offset outside the shield throw and without the catch pull-back, captured at BeginPlay. */
	float BaseCameraArmLength = 0.0f;
	FVector BaseCameraSocketOffset = FVector::ZeroVector;

	/** From 0 (base camera placement) to 1 (aiming placement). */
	float CurrentAimCameraBlend = 0.0f;
	float CurrentCatchCameraPull = 0.0f;

	/** Camera-relative movement input in world space; zero when there is no movement input. */
	FVector MoveInputDirection = FVector::ZeroVector;

	/** Mesh relative rotation without turn lean, captured at BeginPlay. */
	FQuat MeshBaseRelativeRotation = FQuat::Identity;

	float CurrentTurnLean = 0.0f;
	float PreviousYaw = 0.0f;
};
