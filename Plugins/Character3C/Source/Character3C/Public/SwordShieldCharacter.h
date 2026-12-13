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
class UCurveFloat;
class UInputAction;
class UMaterialInstanceDynamic;
class USpringArmComponent;
class USwordShieldLockOnTargetComponent;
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
	Dash,
	ShieldThrow,
	ShieldRecall,
	Plunge,
	Vortex,
};

/** Stage of the plunge action. */
UENUM()
enum class ESwordShieldPlungeStage : uint8
{
	/** Launched upward, rising to a stop over PlungeHangTime. */
	Rising,
	/** Falling toward the ground; the strike starts when the ground is close enough. */
	Diving,
	/** Playing the land section, which strikes the sword into the ground. */
	Striking,
};

/** Stage of the vortex action. */
UENUM()
enum class ESwordShieldVortexStage : uint8
{
	/** Driving the sword into the ground; the vortex is not there yet. */
	Planting,
	/** The sword stands in the ground and the vortex gathers. */
	Gathering,
	/** Playing the burst section, which rips the sword out; the vortex bursts at its Vortex Burst notify. */
	Bursting,
};

/**
 * Third-person sword-and-shield character.
 *
 * The light attack input is tapped for the combo and held to charge. A tap (a release before ChargeHoldThreshold)
 * chains through LightAttackMontages. Each light attack montage carries an Action Cancel Window notify
 * state that marks its recovery: inside it the next light attack, the charge, the whirlwind and the dash
 * may start. Taps made before the window are buffered and start the next attack when the window opens; during
 * the shield throw only once the shield has left the hand, during the shield recall only once it is caught, and
 * during the plunge only once it has landed.
 *
 * Holding the light attack input for ChargeHoldThreshold starts the charge (or, during a swing, starts it
 * when the cancel window opens); a hold that does not charge does nothing when released. The charge montage
 * loops its charging section, jumps to its charged section after ChargeFullTime, and on release plays the spin
 * attack if fully charged, or ends otherwise.
 *
 * Pressing the light attack input in the air plunges: the character is launched upward to rise to a stop over
 * PlungeHangTime while PlungeMontage raises the sword, then launched straight down at PlungeDiveSpeed and falls
 * faster under gravity in the montage's falling loop. The land section strikes the sword into the ground
 * PlungeStrikeTime after it starts, so it starts when the fall is due to reach the ground within PlungeStrikeTime
 * (or on landing, if that comes first) and the sword reaches the ground with the body. Landing shakes the camera;
 * the land section's Action Cancel Window marks its recovery. The plunge's press neither taps nor charges.
 *
 * The whirlwind montage loops its loop section while the whirlwind input is held, for at most
 * WhirlwindMaxDuration, and finishes the current turn on release.
 *
 * Pressing the dash input dashes: the character turns to the movement input (or keeps its facing without input),
 * plays DashMontage and is moved that way over the montage's play length by a root motion source at SprintSpeed
 * scaled by DashSpeedCurve. The dash may cancel the charge and the whirlwind. While the dash input is held the
 * character sprints at SprintSpeed, so holding it carries the dash on into a sprint.
 *
 * Pressing the lock-on input locks on to the USwordShieldLockOnTargetComponent nearest the screen centre within
 * LockOnRange, among those of other actors in front of the camera and not hidden from it by anything that blocks
 * the visibility channel, and pressing it again releases it; the lock is also released when the target goes or moves beyond
 * LockOnBreakRange. While locked on, the camera turns toward the target and ignores the look input, the character
 * faces the target and strafes at WalkSpeed (the dash input does not sprint), and the dash keeps the facing: it
 * plays DashMontage, DashBackwardMontage, DashLeftMontage or DashRightMontage for the dash's direction relative to
 * the facing, and backs away without movement input.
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
 * Pressing the vortex input, when an action may start and the shield is in hand, plays VortexMontage: the character
 * drives the sword into the ground and stays braced over it, unable to move, while the montage's Skill Wind windows
 * gather the wind around it from its Vortex Plant notify on. The vortex gathers until the vortex input is pressed
 * again: VortexBurstSectionName then rips the sword out and, at its Vortex Burst notify, the vortex bursts with the
 * charge gathered, which rises from 0 at the plant to 1 VortexFullChargeTime later; the montage's burst wind scales
 * its strength by that charge. The world then freezes for VortexHitStopDuration and the camera shakes. The shield's
 * core glows with the charge (the ShieldCoreGlowParameterName parameter of the mesh's ShieldCoreMaterialSlotName
 * material) and flashes to ShieldCoreBurstGlow at the burst. The burst section carries an Action Cancel Window
 * notify state.
 *
 * The camera zoom input moves the camera nearer or farther, between CameraZoomMinArmLength and
 * CameraZoomMaxArmLength; nearer than CameraShoulderStartArmLength the camera eases over the shoulder, to
 * CameraShoulderSocketOffset at the nearest. The shield throw's aiming placement keeps its own distance.
 *
 * While locally player controlled, LocalWindPivot is the LocalWind pivot. It sits at the capsule centre while the
 * camera boom is at least LocalWindFarArmLength long, and ahead of the camera while it is at most
 * LocalWindNearArmLength long, so a near (aiming or zoomed-in) camera puts more of the wind field in front of the view.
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

	/** Called by the Vortex Plant notify of Animation: the sword is in the ground and the vortex starts gathering. */
	void OnVortexPlantNotify(const UAnimSequenceBase& Animation);

	/** Called by the Vortex Burst notify of Animation: the vortex bursts. */
	void OnVortexBurstNotify(const UAnimSequenceBase& Animation);

	/** The shield throw is being aimed: the throw action is under way and the shield is still in the hand. */
	bool IsAimingShield() const;

	/** The character's facing does not follow its movement: it is locked on, or the shield throw is under way. */
	bool IsStrafing() const;

	/** The charge, 0 to 1, the latest vortex burst was started with; the vortex montage's burst wind scales by it. */
	float GetVortexBurstCharge() const;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;
	virtual void Landed(const FHitResult& Hit) override;

private:
	void Move(const FInputActionValue& Value);
	void StopMoveInput();
	void Look(const FInputActionValue& Value);
	void CameraZoom(const FInputActionValue& Value);
	void JumpPressed();
	void JumpReleased();
	void LightAttackInputStarted();
	void LightAttackInputReleased();
	void LightAttackTapped();
	void ChargeHoldReached();
	void WhirlwindPressed();
	void WhirlwindReleased();
	void DashPressed();
	void DashReleased();
	void ShieldThrowPressed();
	void ShieldThrowReleased();
	void VortexPressed();
	void LockOnPressed();

	/**
	 * Sets the maximum walk speed from the dash input (sprinting while it is held, unless locked on), reduced while
	 * SpeedAction is the whirlwind, the charge, the shield throw or the shield recall.
	 */
	void ApplyMovementSpeed(ESwordShieldAction SpeedAction);

	/**
	 * Sets the facing outside the dash and the shield throw: toward the camera's heading while locked on (the camera
	 * turns toward the target), toward the movement otherwise.
	 */
	void ApplyLocomotionFacing();

	/** The lock-on target nearest the screen centre within LockOnRange, or null when there is none. */
	TObjectPtr<USwordShieldLockOnTargetComponent> FindLockOnTarget() const;
	void ReleaseLockOn();

	/** Applies the movement speed and, outside the dash and the shield throw, the facing for the current lock-on state. */
	void ApplyLockOnMovement();

	bool IsLockedOn() const;

	/** Releases the lock when its target is gone or beyond LockOnBreakRange; otherwise turns the camera toward the target. */
	void UpdateLockOn(float DeltaSeconds);

	bool IsOnGround() const;
	bool CanStartActionFromCurrentState() const;

	/** Actions whose montages carry an Action Cancel Window notify state. */
	static bool HasCancelWindow(ESwordShieldAction Action);

	/**
	 * A light attack tap before the cancel window may wait for it: during a light attack, during the shield throw once
	 * the shield has left the hand, and during the shield recall once it is caught.
	 */
	bool CanBufferLightAttack() const;

	void StartLightAttack(int32 ComboIndex);
	void StartCharge();
	void ChargeFull();
	void ReleaseCharge();
	void StartSpinAttack();
	void StartWhirlwind();
	void FinishWhirlwindAfterCurrentTurn();
	void StartDash();

	/** The montage of a locked-on dash in WorldDirection: forward, backward, left or right of the facing, whichever is nearest. */
	TObjectPtr<UAnimMontage> SelectLockedOnDashMontage(const FVector& WorldDirection) const;

	void StartShieldThrow();
	void StartShieldRecall();
	void OnThrownShieldReturned();

	/**
	 * Starts the plunge in the air: plays PlungeMontage and launches the character upward to rise to a stop over
	 * PlungeHangTime. Returns whether it started.
	 */
	bool StartPlunge();
	void StartPlungeDive();

	/** While the plunge dives, starts its strike once the fall is due to reach a walkable floor within PlungeStrikeTime. */
	void UpdatePlungeStrike();

	/** Plays the plunge's land section, which strikes the sword into the ground. */
	void StartPlungeStrike();

	/** Starts Shake on the player's camera, if the character is player controlled. */
	void StartCameraShake(const TSubclassOf<UCameraShakeBase>& Shake) const;

	/** Plays VortexMontage from its start, which plants the sword. */
	void StartVortex();

	/** Jumps VortexMontage to VortexBurstSectionName; the vortex will burst with Charge (0 to 1). */
	void StartVortexBurst(float Charge);

	/**
	 * The vortex's charge, 0 to 1, until it bursts: while it gathers, the fraction of VortexFullChargeTime passed since
	 * the plant, at most 1; then the charge its burst was started with. 0 before the plant and once it has burst.
	 */
	float GetVortexCharge() const;

	/** Freezes the world for VortexHitStopDuration, then shakes the camera with VortexBurstCameraShake. */
	void StartVortexHitStop();
	void EndVortexHitStop();

	/** Eases the shield core's glow toward the vortex's charge and applies it. */
	void UpdateShieldCoreGlow(float DeltaSeconds);

	/**
	 * The held shield's pivot and axes in the shield bone's frame. The thrown shield's mesh is posed like the
	 * skinned shield in the reference pose, so this is that pose expressed relative to the bone. Unset when the
	 * mesh has no shield bone.
	 */
	TOptional<FTransform> GetShieldInBoneTransform() const;

	/**
	 * Eases the camera to the zoom distance and its over-the-shoulder placement, to its aiming placement during the
	 * shield throw and back afterwards, and pulls it back as the returning shield closes in.
	 */
	void UpdateCameraBoom(float DeltaSeconds);

	/**
	 * Places LocalWindPivot between the capsule centre and the point LocalWindCameraForwardOffset ahead of the camera
	 * along its horizontal heading, at the capsule centre's height, weighted by the camera boom's target length (the
	 * zoom, aim and catch placement, without camera lag or collision): all capsule at LocalWindFarArmLength and
	 * longer, all camera at LocalWindNearArmLength and shorter.
	 */
	void UpdateLocalWindPivot();

	/** Plays Montage as NewAction, replacing the current action. Returns the play length in seconds, or zero if it did not play. */
	float PlayActionMontage(ESwordShieldAction NewAction, UAnimMontage& Montage);
	void OnActionMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 ActionSerial);

	/** Undoes the movement changes and transient state of CurrentAction. */
	void EndCurrentActionEffects();

	TObjectPtr<UAnimInstance> GetMeshAnimInstance() const;

	/** Rolls the mesh about its origin toward the inside of the current turn. */
	void UpdateTurnLean(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** The LocalWind pivot while locally player controlled; placed every tick by UpdateLocalWindPivot. */
	UPROPERTY(VisibleAnywhere, Category = "Local Wind")
	TObjectPtr<USceneComponent> LocalWindPivot;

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

	/** Pressed to dash; while held, the character sprints at SprintSpeed instead of walking at WalkSpeed. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> DashAction;

	/** Held to aim the shield throw and released to throw; pressed while the shield is away, recalls it. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> ShieldThrowAction;

	/** Pressed to lock on to a target, and pressed again to release it. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LockOnAction;

	/** One-dimensional: each positive unit (a mouse wheel notch forward) moves the camera CameraZoomStep nearer. */
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CameraZoomAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> VortexAction;

	/** Maximum ground speed while the dash input is not held, or while locked on. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float WalkSpeed = 250.0f;

	/** Maximum ground speed while the dash input is held and not locked on; also the speed DashSpeedCurve scales. */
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

	/** Played for the dash, and for a locked-on dash forward. The dash lasts its play length. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Dash")
	TObjectPtr<UAnimMontage> DashMontage;

	/** Played for a locked-on dash backward, and while locked on without movement input. The dash lasts its play length. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Dash")
	TObjectPtr<UAnimMontage> DashBackwardMontage;

	/** Played for a locked-on dash to the left. The dash lasts its play length. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Dash")
	TObjectPtr<UAnimMontage> DashLeftMontage;

	/** Played for a locked-on dash to the right. The dash lasts its play length. */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Dash")
	TObjectPtr<UAnimMontage> DashRightMontage;

	/**
	 * Dash speed as a multiple of SprintSpeed over the dash, its time running from 0 (start) to 1 (end of DashMontage).
	 * The dash keeps its last speed when it ends. Without a curve the dash moves at SprintSpeed.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Movement|Dash")
	TObjectPtr<UCurveFloat> DashSpeedCurve;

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

	/**
	 * Plunge montage: a start section, played while the character rises to a stop, leading into a falling section
	 * linked to itself, then PlungeLandSectionName, played from just before landing (see PlungeStrikeTime), with an
	 * Action Cancel Window over its recovery.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge")
	TObjectPtr<UAnimMontage> PlungeMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge")
	FName PlungeLandSectionName = TEXT("Land");

	/**
	 * Time from the start of PlungeLandSectionName until its sword reaches the ground. The section starts when the
	 * dive is due to land within this time, so the sword and the body reach the ground together.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge", meta = (ClampMin = "0", Units = "s"))
	float PlungeStrikeTime = 0.07f;

	/**
	 * Time from the start of the plunge to its dive. The character is launched upward at the speed gravity takes this
	 * long to cancel, so it comes to a stop as the dive starts. PlungeMontage's start section lasts as long.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge", meta = (ClampMin = "0.01", Units = "s"))
	float PlungeHangTime = 0.25f;

	/** Downward speed the plunge's dive starts at; gravity speeds the fall up from there. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge", meta = (ClampMin = "1", Units = "cm/s"))
	float PlungeDiveSpeed = 800.0f;

	/** Played when the plunge lands. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Plunge")
	TSubclassOf<UCameraShakeBase> PlungeLandCameraShake;

	/**
	 * Vortex montage: a plant section, with a Vortex Plant notify where the sword reaches the ground, leading into a
	 * hold section linked to itself, then VortexBurstSectionName, with a Vortex Burst notify where the vortex bursts
	 * and an Action Cancel Window notify state over its recovery. Its Skill Wind windows raise the vortex's wind: the
	 * gathering winds from the plant to the burst, then the burst wave.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex")
	TObjectPtr<UAnimMontage> VortexMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex")
	FName VortexBurstSectionName = TEXT("Burst");

	/** Time from the plant until the vortex is fully charged; it goes on gathering, fully charged, until it bursts. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex", meta = (ClampMin = "0.1", Units = "s"))
	float VortexFullChargeTime = 3.0f;

	/** Real time the world stays frozen when the vortex bursts; 0 for none. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex", meta = (ClampMin = "0", Units = "s"))
	float VortexHitStopDuration = 0.1f;

	/** Global time dilation while the world is frozen. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex", meta = (ClampMin = "0.0001", ClampMax = "1"))
	float VortexHitStopTimeDilation = 0.05f;

	/** Played when the world unfreezes after the burst. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex")
	TSubclassOf<UCameraShakeBase> VortexBurstCameraShake;

	/** Material slot of the mesh that holds the shield's core. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex")
	FName ShieldCoreMaterialSlotName = TEXT("M_ShieldCore");

	/** Scalar parameter of the shield core's material that lights it: 0 unlit, rising to 1 with the vortex's charge. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex")
	FName ShieldCoreGlowParameterName = TEXT("CoreGlow");

	/** Rate at which the shield core's glow eases toward its target. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex", meta = (ClampMin = "0"))
	float ShieldCoreGlowInterpSpeed = 8.0f;

	/** Glow the shield core flashes to when the vortex bursts, before easing back to 0. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat|Vortex", meta = (ClampMin = "0"))
	float ShieldCoreBurstGlow = 4.0f;

	/** Nearest camera boom length the camera zoom input reaches. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0", Units = "cm"))
	float CameraZoomMinArmLength = 150.0f;

	/** Farthest camera boom length the camera zoom input reaches. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0", Units = "cm"))
	float CameraZoomMaxArmLength = 700.0f;

	/** Camera boom length change per unit of camera zoom input: one mouse wheel notch. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0", Units = "cm"))
	float CameraZoomStep = 50.0f;

	/** How quickly the camera eases to the zoom distance (FInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0"))
	float CameraZoomInterpSpeed = 10.0f;

	/** Camera boom length nearer than which the camera eases over the shoulder, reaching CameraShoulderSocketOffset at CameraZoomMinArmLength. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom", meta = (ClampMin = "0", Units = "cm"))
	float CameraShoulderStartArmLength = 350.0f;

	/**
	 * Camera boom socket offset zoomed in to CameraZoomMinArmLength, in the boom's frame: negative Y puts the camera
	 * over the left (shield) shoulder, positive Z raises it toward the upper body.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Camera|Zoom")
	FVector CameraShoulderSocketOffset = FVector(0.0f, -60.0f, 30.0f);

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

	/** Camera boom target length at and below which the LocalWind pivot is fully ahead of the camera. */
	UPROPERTY(EditDefaultsOnly, Category = "Local Wind", meta = (ClampMin = "0", Units = "cm"))
	float LocalWindNearArmLength = 250.0f;

	/** Camera boom target length at and above which the LocalWind pivot is at the capsule centre. */
	UPROPERTY(EditDefaultsOnly, Category = "Local Wind", meta = (ClampMin = "0", Units = "cm"))
	float LocalWindFarArmLength = 350.0f;

	/** Horizontal distance from the camera, along its horizontal heading, to the LocalWind pivot of a near camera. */
	UPROPERTY(EditDefaultsOnly, Category = "Local Wind", meta = (ClampMin = "0", Units = "cm"))
	float LocalWindCameraForwardOffset = 1200.0f;

	/** Largest distance from the character to a target the lock-on input locks on to. */
	UPROPERTY(EditDefaultsOnly, Category = "Lock On", meta = (ClampMin = "0", Units = "cm"))
	float LockOnRange = 1500.0f;

	/** Distance from the character to the locked-on target beyond which the lock is released. */
	UPROPERTY(EditDefaultsOnly, Category = "Lock On", meta = (ClampMin = "0", Units = "cm"))
	float LockOnBreakRange = 2000.0f;

	/**
	 * Pitch added to the camera's view toward the target while locked on outside the shield throw. The camera looks
	 * past the character, so a downward (negative) pitch shows the target above it instead of behind it.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Lock On", meta = (ClampMin = "-60", ClampMax = "0", Units = "deg"))
	float LockOnCameraPitchOffset = -15.0f;

	/** How quickly the camera turns toward the locked-on target (RInterpTo speed). */
	UPROPERTY(EditDefaultsOnly, Category = "Lock On", meta = (ClampMin = "0"))
	float LockOnCameraInterpSpeed = 8.0f;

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

	/** The light attack input is held and its press counts as a tap or a hold; false for a press that plunged. */
	bool bLightAttackInputHeld = false;
	/** The current light attack press has been held past ChargeHoldThreshold. */
	bool bChargeHoldReached = false;
	bool bChargeFull = false;

	FTimerHandle ChargeHoldTimer;
	FTimerHandle ChargeFullTimer;

	bool bDashInputHeld = false;

	/** The target while locked on; null otherwise. */
	TWeakObjectPtr<USwordShieldLockOnTargetComponent> LockOnTarget;

	FTimerHandle WhirlwindDurationTimer;

	/** Starts the plunge's dive at the end of PlungeHangTime. */
	FTimerHandle PlungeHangTimer;

	/** Stage of the plunge; meaningful while CurrentAction is Plunge. */
	ESwordShieldPlungeStage PlungeStage = ESwordShieldPlungeStage::Rising;

	/** The shield while it is away from the hand; null while it is held. */
	UPROPERTY(Transient)
	TObjectPtr<ASwordShieldThrownShield> ThrownShield;

	/** Stage of the vortex action; meaningful while CurrentAction is Vortex. */
	ESwordShieldVortexStage VortexStage = ESwordShieldVortexStage::Planting;

	/** The vortex holds a charge: from the plant until it bursts or the action ends. */
	bool bVortexHoldsCharge = false;

	/** World time of the plant, from which the charge rises. */
	double VortexPlantTime = 0.0;

	/** Charge the burst section was started with; the vortex montage's burst wind scales its strength by it. */
	float VortexBurstCharge = 0.0f;

	/** Ends the hit stop; it runs on the frozen world's time. */
	FTimerHandle VortexHitStopTimer;

	/** Global time dilation the hit stop restores. */
	float HitStopRestoredTimeDilation = 1.0f;

	/** Current glow of the shield core. */
	float ShieldCoreGlow = 0.0f;

	/** The mesh's shield core material, lit by the glow; null when the mesh has no ShieldCoreMaterialSlotName slot. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShieldCoreMaterial;

	/** Camera boom length the zoom input asks for; starts at the boom's length at BeginPlay. */
	float TargetCameraZoomArmLength = 0.0f;

	/** Camera boom length outside the shield throw and without the catch pull-back, easing to TargetCameraZoomArmLength. */
	float CameraZoomArmLength = 0.0f;

	/** Camera boom socket offset outside the shield throw and zoomed out beyond CameraShoulderStartArmLength, captured at BeginPlay. */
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
