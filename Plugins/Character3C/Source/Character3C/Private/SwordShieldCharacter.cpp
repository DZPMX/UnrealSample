#include "SwordShieldCharacter.h"

#include "AnimationRuntime.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "EnhancedInputComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "Kismet/GameplayStatics.h"
#include "KismetAnimationLibrary.h"
#include "LocalWindSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SwordShieldCatchCameraShake.h"
#include "SwordShieldLockOnTargetComponent.h"
#include "SwordShieldPlungeCameraShake.h"
#include "SwordShieldThrownShield.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"

namespace SwordShieldCharacter
{
	const FName DashRootMotionSourceName(TEXT("SwordShieldDash"));

	/** Half-width, in degrees from the facing, of the sectors that select the forward and the backward locked-on dash. */
	constexpr float LockedOnDashForwardHalfAngle = 45.0f;
}

ASwordShieldCharacter::ASwordShieldCharacter()
{
	GetCapsuleComponent()->InitCapsuleSize(34.0f, 89.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);
	GetCharacterMovement()->JumpZVelocity = 500.0f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.0f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.0f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 10.0f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	LocalWindPivot = CreateDefaultSubobject<USceneComponent>(TEXT("LocalWindPivot"));
	LocalWindPivot->SetupAttachment(RootComponent);

	CatchCameraShake = USwordShieldCatchCameraShake::StaticClass();
	PlungeLandCameraShake = USwordShieldPlungeCameraShake::StaticClass();
	VortexBurstCameraShake = USwordShieldPlungeCameraShake::StaticClass();
}

void ASwordShieldCharacter::BeginPlay()
{
	Super::BeginPlay();

	MeshBaseRelativeRotation = GetMesh()->GetRelativeRotation().Quaternion();
	PreviousYaw = GetActorRotation().Yaw;
	TargetCameraZoomArmLength = CameraBoom->TargetArmLength;
	CameraZoomArmLength = TargetCameraZoomArmLength;
	BaseCameraSocketOffset = CameraBoom->SocketOffset;
	ApplyMovementSpeed(ESwordShieldAction::None);

	const int32 ShieldCoreSlot = GetMesh()->GetMaterialIndex(ShieldCoreMaterialSlotName);
	if (ShieldCoreSlot != INDEX_NONE)
	{
		ShieldCoreMaterial = GetMesh()->CreateDynamicMaterialInstance(ShieldCoreSlot);
	}
}

void ASwordShieldCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ThrownShield)
	{
		ThrownShield->Destroy();
		ThrownShield = nullptr;
	}
	// The world must not stay frozen when the character goes during the hit stop.
	if (GetWorldTimerManager().IsTimerActive(VortexHitStopTimer))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, HitStopRestoredTimeDilation);
	}

	Super::EndPlay(EndPlayReason);
}

void ASwordShieldCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateTurnLean(DeltaSeconds);
	UpdatePlungeStrike();
	UpdateShieldCoreGlow(DeltaSeconds);
	UpdateLockOn(DeltaSeconds);
	UpdateCameraBoom(DeltaSeconds);
	UpdateLocalWindPivot();
}

void ASwordShieldCharacter::UpdateLocalWindPivot()
{
	const FVector CapsuleCenter = GetCapsuleComponent()->GetComponentLocation();
	const FVector CameraLocation = FollowCamera->GetComponentLocation();
	// Only the horizontal heading moves the pivot, so looking up or down keeps the ground near the field's middle.
	const FVector AheadOfCamera = CameraLocation + FollowCamera->GetForwardVector().GetSafeNormal2D() * LocalWindCameraForwardOffset;
	const FVector CameraPivot(AheadOfCamera.X, AheadOfCamera.Y, CapsuleCenter.Z);
	const float CameraWeight = FMath::GetMappedRangeValueClamped(
		FVector2f(LocalWindFarArmLength, LocalWindNearArmLength), FVector2f(0.0f, 1.0f), CameraBoom->TargetArmLength);
	LocalWindPivot->SetWorldLocation(FMath::Lerp(CapsuleCenter, CameraPivot, CameraWeight));
}

void ASwordShieldCharacter::UpdateCameraBoom(float DeltaSeconds)
{
	CameraZoomArmLength = FMath::FInterpTo(CameraZoomArmLength, TargetCameraZoomArmLength, DeltaSeconds, CameraZoomInterpSpeed);

	const float TargetAimBlend = CurrentAction == ESwordShieldAction::ShieldThrow ? 1.0f : 0.0f;
	CurrentAimCameraBlend = FMath::FInterpTo(CurrentAimCameraBlend, TargetAimBlend, DeltaSeconds, AimCameraInterpSpeed);

	float TargetPull = 0.0f;
	if (ThrownShield)
	{
		if (const TOptional<float> TimeUntilCaught = ThrownShield->GetTimeUntilCaught(); TimeUntilCaught.IsSet())
		{
			TargetPull = CatchCameraPullBack * (1.0f - FMath::Clamp(TimeUntilCaught.GetValue() / CatchCameraPullTime, 0.0f, 1.0f));
		}
	}

	CurrentCatchCameraPull = FMath::FInterpTo(CurrentCatchCameraPull, TargetPull, DeltaSeconds, CatchCameraInterpSpeed);
	CameraBoom->TargetArmLength = FMath::Lerp(CameraZoomArmLength, AimCameraArmLength, CurrentAimCameraBlend) + CurrentCatchCameraPull;
	// Zoomed in, the camera eases from behind the character to over its shoulder.
	const float ShoulderBlend = FMath::GetMappedRangeValueClamped(
		FVector2f(CameraShoulderStartArmLength, CameraZoomMinArmLength), FVector2f(0.0f, 1.0f), CameraZoomArmLength);
	const FVector ZoomSocketOffset = FMath::Lerp(BaseCameraSocketOffset, CameraShoulderSocketOffset, ShoulderBlend);
	CameraBoom->SocketOffset = FMath::Lerp(ZoomSocketOffset, AimCameraSocketOffset, CurrentAimCameraBlend);
}

void ASwordShieldCharacter::UpdateTurnLean(float DeltaSeconds)
{
	const float Yaw = GetActorRotation().Yaw;
	const float YawSpeed = DeltaSeconds > 0.0f ? FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw) / DeltaSeconds : 0.0f;
	PreviousYaw = Yaw;
	if (MaxTurnLeanAngle <= 0.0f)
	{
		return;
	}

	// Positive yaw speed turns right; a positive roll lowers the right side, leaning into the turn.
	const float TargetLean = FMath::Clamp(YawSpeed * TurnLeanPerYawSpeed, -MaxTurnLeanAngle, MaxTurnLeanAngle);
	CurrentTurnLean = FMath::FInterpTo(CurrentTurnLean, TargetLean, DeltaSeconds, TurnLeanInterpSpeed);
	const FQuat Lean = FRotator(0.0f, 0.0f, CurrentTurnLean).Quaternion();
	GetMesh()->SetRelativeRotation(Lean * MeshBaseRelativeRotation);
}

void ASwordShieldCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	const TObjectPtr<UEnhancedInputComponent> EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput)
	{
		return;
	}

	EnhancedInput->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASwordShieldCharacter::Move);
	EnhancedInput->BindAction(MoveAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::StopMoveInput);
	EnhancedInput->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASwordShieldCharacter::Look);
	EnhancedInput->BindAction(CameraZoomAction, ETriggerEvent::Triggered, this, &ASwordShieldCharacter::CameraZoom);
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::JumpPressed);
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::JumpReleased);
	EnhancedInput->BindAction(LightAttackAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::LightAttackInputStarted);
	EnhancedInput->BindAction(LightAttackAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::LightAttackInputReleased);
	EnhancedInput->BindAction(WhirlwindAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::WhirlwindPressed);
	EnhancedInput->BindAction(WhirlwindAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::WhirlwindReleased);
	EnhancedInput->BindAction(DashAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::DashPressed);
	EnhancedInput->BindAction(DashAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::DashReleased);
	EnhancedInput->BindAction(ShieldThrowAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::ShieldThrowPressed);
	EnhancedInput->BindAction(ShieldThrowAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::ShieldThrowReleased);
	EnhancedInput->BindAction(LockOnAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::LockOnPressed);
	EnhancedInput->BindAction(VortexAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::VortexPressed);
}

void ASwordShieldCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	if (!IsPlayerControlled() || !IsLocallyControlled())
	{
		return;
	}

	if (const TObjectPtr<ULocalWindSubsystem> LocalWind = GetWorld()->GetSubsystem<ULocalWindSubsystem>())
	{
		LocalWind->SetPivotComponent(LocalWindPivot);
	}
}

void ASwordShieldCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Input = Value.Get<FVector2D>();
	const FRotator YawRotation(0.0f, GetControlRotation().Yaw, 0.0f);
	const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
	MoveInputDirection = Forward * Input.Y + Right * Input.X;

	const bool bMovementAllowed = CurrentAction == ESwordShieldAction::None || CurrentAction == ESwordShieldAction::Whirlwind
		|| CurrentAction == ESwordShieldAction::Charge || CurrentAction == ESwordShieldAction::ShieldThrow
		|| CurrentAction == ESwordShieldAction::ShieldRecall;
	if (bMovementAllowed)
	{
		AddMovementInput(Forward, Input.Y);
		AddMovementInput(Right, Input.X);
	}
}

void ASwordShieldCharacter::StopMoveInput()
{
	MoveInputDirection = FVector::ZeroVector;
}

void ASwordShieldCharacter::Look(const FInputActionValue& Value)
{
	// While locked on, the camera turns toward the target instead.
	if (IsLockedOn())
	{
		return;
	}

	const FVector2D Input = Value.Get<FVector2D>();
	AddControllerYawInput(Input.X);
	AddControllerPitchInput(Input.Y);
}

void ASwordShieldCharacter::CameraZoom(const FInputActionValue& Value)
{
	// The shield throw's aiming placement keeps its own distance.
	if (CurrentAction == ESwordShieldAction::ShieldThrow)
	{
		return;
	}

	TargetCameraZoomArmLength = FMath::Clamp(TargetCameraZoomArmLength - Value.Get<float>() * CameraZoomStep,
		CameraZoomMinArmLength, CameraZoomMaxArmLength);
}

void ASwordShieldCharacter::JumpPressed()
{
	if (CurrentAction == ESwordShieldAction::None)
	{
		Jump();
	}
}

void ASwordShieldCharacter::JumpReleased()
{
	StopJumping();
}

void ASwordShieldCharacter::LightAttackInputStarted()
{
	// In the air the press plunges at once; it is then neither a tap nor a hold.
	if (CurrentAction == ESwordShieldAction::None && !IsOnGround() && StartPlunge())
	{
		return;
	}

	bLightAttackInputHeld = true;
	bChargeHoldReached = false;
	GetWorldTimerManager().SetTimer(ChargeHoldTimer, this, &ASwordShieldCharacter::ChargeHoldReached, ChargeHoldThreshold, false);
}

void ASwordShieldCharacter::ChargeHoldReached()
{
	bChargeHoldReached = true;
	if (bLightAttackInputHeld && CanStartActionFromCurrentState())
	{
		StartCharge();
	}
}

void ASwordShieldCharacter::LightAttackInputReleased()
{
	if (!bLightAttackInputHeld)
	{
		return;
	}

	const bool bTapped = !bChargeHoldReached;
	bLightAttackInputHeld = false;
	bChargeHoldReached = false;
	GetWorldTimerManager().ClearTimer(ChargeHoldTimer);
	if (CurrentAction == ESwordShieldAction::Charge)
	{
		ReleaseCharge();
	}
	else if (bTapped)
	{
		LightAttackTapped();
	}
}

void ASwordShieldCharacter::LightAttackTapped()
{
	if (HasCancelWindow(CurrentAction) && !bCancelWindowOpen)
	{
		if (CanBufferLightAttack())
		{
			bLightAttackBuffered = true;
		}
		return;
	}

	if (!CanStartActionFromCurrentState())
	{
		return;
	}

	const bool bContinueCombo = CurrentAction == ESwordShieldAction::LightAttack;
	StartLightAttack(bContinueCombo ? LightAttackComboIndex + 1 : 0);
}

void ASwordShieldCharacter::WhirlwindPressed()
{
	bWhirlwindInputHeld = true;
	if (CanStartActionFromCurrentState())
	{
		StartWhirlwind();
	}
}

void ASwordShieldCharacter::WhirlwindReleased()
{
	bWhirlwindInputHeld = false;
	if (CurrentAction == ESwordShieldAction::Whirlwind)
	{
		FinishWhirlwindAfterCurrentTurn();
	}
}

void ASwordShieldCharacter::DashPressed()
{
	bDashInputHeld = true;
	ApplyMovementSpeed(CurrentAction);

	// The dash only starts on the ground, also when it cancels an action that went on after walking off a ledge.
	const bool bCancelsLoopingAction = CurrentAction == ESwordShieldAction::Whirlwind || CurrentAction == ESwordShieldAction::Charge;
	if (IsOnGround() && (bCancelsLoopingAction || CanStartActionFromCurrentState()))
	{
		StartDash();
	}
}

void ASwordShieldCharacter::DashReleased()
{
	bDashInputHeld = false;
	ApplyMovementSpeed(CurrentAction);
}

void ASwordShieldCharacter::ShieldThrowPressed()
{
	if (!CanStartActionFromCurrentState())
	{
		return;
	}

	if (!ThrownShield)
	{
		StartShieldThrow();
	}
	else if (!ThrownShield->IsRecalled())
	{
		StartShieldRecall();
	}
}

void ASwordShieldCharacter::ShieldThrowReleased()
{
	if (CurrentAction != ESwordShieldAction::ShieldThrow)
	{
		return;
	}

	const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance();
	if (!AnimInstance)
	{
		return;
	}

	const FName CurrentSection = AnimInstance->Montage_GetCurrentSection(ShieldThrowMontage);
	if (CurrentSection == ShieldAimingSectionName)
	{
		AnimInstance->Montage_JumpToSection(ShieldThrowSectionName, ShieldThrowMontage);
	}
	else if (CurrentSection == ShieldRaiseSectionName)
	{
		AnimInstance->Montage_SetNextSection(ShieldRaiseSectionName, ShieldThrowSectionName, ShieldThrowMontage);
	}
}

void ASwordShieldCharacter::LockOnPressed()
{
	if (IsLockedOn())
	{
		ReleaseLockOn();
		return;
	}

	LockOnTarget = FindLockOnTarget();
	ApplyLockOnMovement();
}

TObjectPtr<USwordShieldLockOnTargetComponent> ASwordShieldCharacter::FindLockOnTarget() const
{
	const FVector ViewLocation = FollowCamera->GetComponentLocation();
	const FVector ViewDirection = FollowCamera->GetForwardVector();
	TObjectPtr<USwordShieldLockOnTargetComponent> NearestTarget;
	// The cosine of the angle between the view axis and a target: the largest is nearest the screen centre, and a
	// target behind the camera has none above zero.
	double NearestTargetAlignment = 0.0;
	for (const TObjectPtr<USwordShieldLockOnTargetComponent> Candidate : TObjectRange<USwordShieldLockOnTargetComponent>())
	{
		if (Candidate->GetWorld() != GetWorld() || !Candidate->IsRegistered() || Candidate->GetOwner() == this
			|| FVector::Dist(GetActorLocation(), Candidate->GetComponentLocation()) > LockOnRange)
		{
			continue;
		}

		const FVector CandidateLocation = Candidate->GetComponentLocation();
		const double Alignment = FVector::DotProduct(ViewDirection, (CandidateLocation - ViewLocation).GetSafeNormal());
		if (Alignment <= NearestTargetAlignment)
		{
			continue;
		}

		// The target must be in view: nothing but the character and the target's own actor blocks the line to it.
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SwordShieldLockOnView), false, this);
		QueryParams.AddIgnoredActor(Candidate->GetOwner());
		if (GetWorld()->LineTraceTestByChannel(ViewLocation, CandidateLocation, ECC_Visibility, QueryParams))
		{
			continue;
		}

		NearestTarget = Candidate;
		NearestTargetAlignment = Alignment;
	}
	return NearestTarget;
}

void ASwordShieldCharacter::ReleaseLockOn()
{
	LockOnTarget.Reset();
	ApplyLockOnMovement();
}

void ASwordShieldCharacter::ApplyLockOnMovement()
{
	ApplyMovementSpeed(CurrentAction);
	// The dash and the shield throw set their own facing and restore the locomotion facing when they end.
	if (CurrentAction != ESwordShieldAction::Dash && CurrentAction != ESwordShieldAction::ShieldThrow)
	{
		ApplyLocomotionFacing();
	}
}

bool ASwordShieldCharacter::IsLockedOn() const
{
	return LockOnTarget.IsValid();
}

void ASwordShieldCharacter::UpdateLockOn(float DeltaSeconds)
{
	if (LockOnTarget.IsExplicitlyNull())
	{
		return;
	}

	const TObjectPtr<USwordShieldLockOnTargetComponent> Target = LockOnTarget.Get();
	if (!Target || !Target->IsRegistered() || FVector::Dist(GetActorLocation(), Target->GetComponentLocation()) > LockOnBreakRange)
	{
		ReleaseLockOn();
		return;
	}

	const TObjectPtr<AController> CharacterController = GetController();
	if (!CharacterController)
	{
		return;
	}

	const FVector TargetLocation = Target->GetComponentLocation();
	FRotator ViewRotation;
	if (CurrentAction == ESwordShieldAction::ShieldThrow)
	{
		// Aiming, the camera looks at the target from where it is, so the aim through the screen centre falls on it.
		ViewRotation = (TargetLocation - FollowCamera->GetComponentLocation()).Rotation();
	}
	else
	{
		// The camera looks past the character along the line from the character to the target, tilted down so the
		// target shows above the character. The character faces the camera's heading, so it faces the target.
		ViewRotation = (TargetLocation - CameraBoom->GetComponentLocation()).Rotation();
		ViewRotation.Pitch += LockOnCameraPitchOffset;
	}
	CharacterController->SetControlRotation(FMath::RInterpTo(CharacterController->GetControlRotation(), ViewRotation, DeltaSeconds, LockOnCameraInterpSpeed));
}

bool ASwordShieldCharacter::IsStrafing() const
{
	return IsLockedOn() || CurrentAction == ESwordShieldAction::ShieldThrow;
}

void ASwordShieldCharacter::ApplyLocomotionFacing()
{
	const bool bLockedOn = IsLockedOn();
	GetCharacterMovement()->bOrientRotationToMovement = !bLockedOn;
	GetCharacterMovement()->bUseControllerDesiredRotation = bLockedOn;
}

void ASwordShieldCharacter::ApplyMovementSpeed(ESwordShieldAction SpeedAction)
{
	float SpeedScale = 1.0f;
	if (SpeedAction == ESwordShieldAction::Whirlwind)
	{
		SpeedScale = WhirlwindMoveSpeedScale;
	}
	else if (SpeedAction == ESwordShieldAction::Charge)
	{
		SpeedScale = ChargeMoveSpeedScale;
	}
	else if (SpeedAction == ESwordShieldAction::ShieldThrow)
	{
		SpeedScale = ShieldAimMoveSpeedScale;
	}
	else if (SpeedAction == ESwordShieldAction::ShieldRecall)
	{
		SpeedScale = ShieldRecallMoveSpeedScale;
	}
	GetCharacterMovement()->MaxWalkSpeed = (bDashInputHeld && !IsLockedOn() ? SprintSpeed : WalkSpeed) * SpeedScale;
}

bool ASwordShieldCharacter::IsOnGround() const
{
	return !GetCharacterMovement()->IsFalling();
}

bool ASwordShieldCharacter::CanStartActionFromCurrentState() const
{
	if (CurrentAction == ESwordShieldAction::None)
	{
		return IsOnGround();
	}
	return HasCancelWindow(CurrentAction) && bCancelWindowOpen;
}

bool ASwordShieldCharacter::HasCancelWindow(ESwordShieldAction Action)
{
	return Action == ESwordShieldAction::LightAttack || Action == ESwordShieldAction::ShieldThrow
		|| Action == ESwordShieldAction::ShieldRecall || Action == ESwordShieldAction::Plunge
		|| Action == ESwordShieldAction::Vortex;
}

bool ASwordShieldCharacter::CanBufferLightAttack() const
{
	// The shield throw's aiming, the recall's wait, the plunge's fall and the vortex's gathering last as long as the
	// input is held, the shield takes, the fall takes or the vortex gathers, so a tap made then would start an attack
	// long after it.
	switch (CurrentAction)
	{
	case ESwordShieldAction::LightAttack:
		return true;
	case ESwordShieldAction::ShieldThrow:
		return ThrownShield != nullptr;
	case ESwordShieldAction::ShieldRecall:
		return ThrownShield == nullptr;
	case ESwordShieldAction::Plunge:
		return IsOnGround();
	case ESwordShieldAction::Vortex:
		return VortexStage == ESwordShieldVortexStage::Bursting;
	default:
		return false;
	}
}

void ASwordShieldCharacter::OnCancelWindowBegin(const UAnimSequenceBase& Animation)
{
	if (!HasCancelWindow(CurrentAction) || &Animation != ActiveActionMontage.Get())
	{
		return;
	}

	bCancelWindowOpen = true;
	if (bWhirlwindInputHeld)
	{
		StartWhirlwind();
	}
	else if (bLightAttackInputHeld && bChargeHoldReached)
	{
		StartCharge();
	}
	else if (bLightAttackBuffered)
	{
		StartLightAttack(CurrentAction == ESwordShieldAction::LightAttack ? LightAttackComboIndex + 1 : 0);
	}
}

void ASwordShieldCharacter::OnCancelWindowEnd(const UAnimSequenceBase& Animation)
{
	if (&Animation == ActiveActionMontage.Get())
	{
		bCancelWindowOpen = false;
	}
}

void ASwordShieldCharacter::StartLightAttack(int32 ComboIndex)
{
	if (LightAttackMontages.IsEmpty())
	{
		return;
	}

	const int32 WrappedIndex = ComboIndex % LightAttackMontages.Num();
	const TObjectPtr<UAnimMontage> Montage = LightAttackMontages[WrappedIndex];
	if (!Montage)
	{
		return;
	}

	if (PlayActionMontage(ESwordShieldAction::LightAttack, *Montage) <= 0.0f)
	{
		return;
	}

	LightAttackComboIndex = WrappedIndex;
	// The attack turns to the movement input, unless locked on, where the character keeps facing the target.
	const FVector FacingDirection = MoveInputDirection.GetSafeNormal2D();
	if (!IsLockedOn() && !FacingDirection.IsNearlyZero())
	{
		SetActorRotation(FRotator(0.0f, FacingDirection.Rotation().Yaw, 0.0f));
	}
}

void ASwordShieldCharacter::StartCharge()
{
	if (!ChargeMontage || PlayActionMontage(ESwordShieldAction::Charge, *ChargeMontage) <= 0.0f)
	{
		return;
	}

	bChargeFull = false;
	ApplyMovementSpeed(ESwordShieldAction::Charge);
	GetWorldTimerManager().SetTimer(ChargeFullTimer, this, &ASwordShieldCharacter::ChargeFull, ChargeFullTime, false);
}

void ASwordShieldCharacter::ChargeFull()
{
	if (CurrentAction != ESwordShieldAction::Charge)
	{
		return;
	}

	bChargeFull = true;
	if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
	{
		AnimInstance->Montage_JumpToSection(ChargedSectionName, ChargeMontage);
	}
}

void ASwordShieldCharacter::ReleaseCharge()
{
	if (bChargeFull)
	{
		StartSpinAttack();
		return;
	}

	if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
	{
		AnimInstance->Montage_Stop(ChargeMontage->BlendOut.GetBlendTime(), ChargeMontage);
	}
}

void ASwordShieldCharacter::StartSpinAttack()
{
	if (SpinAttackMontage)
	{
		PlayActionMontage(ESwordShieldAction::SpinAttack, *SpinAttackMontage);
	}
}

void ASwordShieldCharacter::StartWhirlwind()
{
	if (!WhirlwindMontage || PlayActionMontage(ESwordShieldAction::Whirlwind, *WhirlwindMontage) <= 0.0f)
	{
		return;
	}

	ApplyMovementSpeed(ESwordShieldAction::Whirlwind);
	GetWorldTimerManager().SetTimer(WhirlwindDurationTimer, this, &ASwordShieldCharacter::FinishWhirlwindAfterCurrentTurn, WhirlwindMaxDuration, false);
}

void ASwordShieldCharacter::FinishWhirlwindAfterCurrentTurn()
{
	GetWorldTimerManager().ClearTimer(WhirlwindDurationTimer);
	if (CurrentAction != ESwordShieldAction::Whirlwind)
	{
		return;
	}

	if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
	{
		AnimInstance->Montage_SetNextSection(WhirlwindLoopSectionName, NAME_None, WhirlwindMontage);
	}
}

void ASwordShieldCharacter::StartDash()
{
	// Dash toward the movement input. Without input, the dash goes straight ahead, or backs away while locked on.
	const bool bLockedOn = IsLockedOn();
	FVector Direction = MoveInputDirection.GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		Direction = GetActorForwardVector().GetSafeNormal2D() * (bLockedOn ? -1.0 : 1.0);
	}

	const TObjectPtr<UAnimMontage> Montage = bLockedOn ? SelectLockedOnDashMontage(Direction) : DashMontage;
	if (!Montage)
	{
		return;
	}

	const float PlayLength = PlayActionMontage(ESwordShieldAction::Dash, *Montage);
	if (PlayLength <= 0.0f)
	{
		return;
	}

	// Free, the character faces the dash until it ends; locked on, it keeps facing the target.
	if (!bLockedOn)
	{
		SetActorRotation(FRotator(0.0f, Direction.Rotation().Yaw, 0.0f));
		GetCharacterMovement()->bOrientRotationToMovement = false;
	}

	// The dash action ends when its montage starts blending out, before its movement does; a dash started then
	// replaces the previous one's remaining movement.
	GetCharacterMovement()->RemoveRootMotionSource(SwordShieldCharacter::DashRootMotionSourceName);

	const TSharedPtr<FRootMotionSource_ConstantForce> DashMotion = MakeShared<FRootMotionSource_ConstantForce>();
	DashMotion->InstanceName = SwordShieldCharacter::DashRootMotionSourceName;
	DashMotion->AccumulateMode = ERootMotionAccumulateMode::Override;
	DashMotion->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
	DashMotion->Duration = PlayLength;
	DashMotion->Force = Direction * SprintSpeed;
	DashMotion->StrengthOverTime = DashSpeedCurve;
	// The movement component takes over from the dash's last speed: it sprints on while the dash input is held (and
	// not locked on) and slows to WalkSpeed, or stops without movement input, otherwise.
	DashMotion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity;
	GetCharacterMovement()->ApplyRootMotionSource(DashMotion);
}

TObjectPtr<UAnimMontage> ASwordShieldCharacter::SelectLockedOnDashMontage(const FVector& WorldDirection) const
{
	const float AngleFromFacing = UKismetAnimationLibrary::CalculateDirection(WorldDirection, GetActorRotation());
	if (FMath::Abs(AngleFromFacing) <= SwordShieldCharacter::LockedOnDashForwardHalfAngle)
	{
		return DashMontage;
	}
	if (FMath::Abs(AngleFromFacing) >= 180.0f - SwordShieldCharacter::LockedOnDashForwardHalfAngle)
	{
		return DashBackwardMontage;
	}
	return AngleFromFacing > 0.0f ? DashRightMontage : DashLeftMontage;
}

void ASwordShieldCharacter::StartShieldThrow()
{
	if (!ShieldThrowMontage || !ThrownShieldClass || PlayActionMontage(ESwordShieldAction::ShieldThrow, *ShieldThrowMontage) <= 0.0f)
	{
		return;
	}

	ApplyMovementSpeed(ESwordShieldAction::ShieldThrow);
	// Face the camera's heading now and keep turning with it while the throw lasts.
	SetActorRotation(FRotator(0.0f, GetControlRotation().Yaw, 0.0f));
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->bUseControllerDesiredRotation = true;
}

void ASwordShieldCharacter::OnShieldReleaseNotify(const UAnimSequenceBase& Animation)
{
	if (CurrentAction != ESwordShieldAction::ShieldThrow || &Animation != ActiveActionMontage.Get() || ThrownShield || !ThrownShieldClass)
	{
		return;
	}

	const TOptional<FTransform> ShieldInBone = GetShieldInBoneTransform();
	if (!ShieldInBone.IsSet())
	{
		return;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Owner = this;
	SpawnParameters.Instigator = this;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ThrownShield = GetWorld()->SpawnActor<ASwordShieldThrownShield>(ThrownShieldClass, GetMesh()->GetSocketTransform(ShieldBoneName), SpawnParameters);
	if (!ThrownShield)
	{
		return;
	}

	ThrownShield->OnReturned.BindUObject(this, &ASwordShieldCharacter::OnThrownShieldReturned);
	// The aim ray is the camera's view axis, which passes through the screen centre.
	ThrownShield->Launch(FollowCamera->GetComponentLocation(), FollowCamera->GetForwardVector(), *GetMesh(), ShieldBoneName, ShieldInBone.GetValue());
	GetMesh()->HideBoneByName(ShieldBoneName, EPhysBodyOp::PBO_None);
}

bool ASwordShieldCharacter::IsAimingShield() const
{
	return CurrentAction == ESwordShieldAction::ShieldThrow && !ThrownShield;
}

void ASwordShieldCharacter::StartShieldRecall()
{
	if (!ShieldRecallMontage || PlayActionMontage(ESwordShieldAction::ShieldRecall, *ShieldRecallMontage) <= 0.0f)
	{
		return;
	}

	ApplyMovementSpeed(ESwordShieldAction::ShieldRecall);
	// The return bows out to the shield's side, so it comes in toward the shield hand.
	ThrownShield->Recall(-GetActorRightVector());
}

void ASwordShieldCharacter::OnThrownShieldReturned()
{
	ThrownShield = nullptr;
	GetMesh()->UnHideBoneByName(ShieldBoneName);

	if (CurrentAction == ESwordShieldAction::ShieldRecall)
	{
		if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
		{
			AnimInstance->Montage_JumpToSection(ShieldCatchSectionName, ShieldRecallMontage);
		}
	}

	StartCameraShake(CatchCameraShake);
}

bool ASwordShieldCharacter::StartPlunge()
{
	if (!PlungeMontage || PlayActionMontage(ESwordShieldAction::Plunge, *PlungeMontage) <= 0.0f)
	{
		return false;
	}

	// The plunge replaces what is left of a dash's movement (the dash action ends before its movement does).
	GetCharacterMovement()->RemoveRootMotionSource(SwordShieldCharacter::DashRootMotionSourceName);
	// Gravity takes PlungeHangTime to cancel this speed, so the character stops rising as the dive starts.
	LaunchCharacter(FVector(0.0, 0.0, -GetCharacterMovement()->GetGravityZ() * PlungeHangTime), true, true);
	GetWorldTimerManager().SetTimer(PlungeHangTimer, this, &ASwordShieldCharacter::StartPlungeDive, PlungeHangTime, false);
	PlungeStage = ESwordShieldPlungeStage::Rising;
	return true;
}

void ASwordShieldCharacter::StartPlungeDive()
{
	LaunchCharacter(FVector(0.0, 0.0, -PlungeDiveSpeed), true, true);
	PlungeStage = ESwordShieldPlungeStage::Diving;
}

void ASwordShieldCharacter::UpdatePlungeStrike()
{
	if (CurrentAction != ESwordShieldAction::Plunge || PlungeStage != ESwordShieldPlungeStage::Diving)
	{
		return;
	}

	// The distance the fall covers within PlungeStrikeTime at its current speed under gravity.
	const TObjectPtr<UCharacterMovementComponent> Movement = GetCharacterMovement();
	const double FallSpeed = FMath::Max(0.0, -GetVelocity().Z);
	const double Gravity = -Movement->GetGravityZ();
	const double StrikeFallDistance = FallSpeed * PlungeStrikeTime + 0.5 * Gravity * FMath::Square(PlungeStrikeTime);
	if (StrikeFallDistance <= 0.0)
	{
		return;
	}

	// The movement component's own floor query, so that the floor found is one the character lands on.
	FFindFloorResult Floor;
	Movement->ComputeFloorDist(GetCapsuleComponent()->GetComponentLocation(), 0.0f, static_cast<float>(StrikeFallDistance),
		Floor, GetCapsuleComponent()->GetScaledCapsuleRadius());
	if (Floor.IsWalkableFloor())
	{
		StartPlungeStrike();
	}
}

void ASwordShieldCharacter::StartPlungeStrike()
{
	PlungeStage = ESwordShieldPlungeStage::Striking;
	if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
	{
		AnimInstance->Montage_JumpToSection(PlungeLandSectionName, PlungeMontage);
	}
}

void ASwordShieldCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	if (CurrentAction != ESwordShieldAction::Plunge)
	{
		return;
	}

	// The strike has usually started just before landing; landing during the rise, or onto ground the dive did not
	// see coming, starts it now.
	GetWorldTimerManager().ClearTimer(PlungeHangTimer);
	if (PlungeStage != ESwordShieldPlungeStage::Striking)
	{
		StartPlungeStrike();
	}
	StartCameraShake(PlungeLandCameraShake);
}

void ASwordShieldCharacter::StartCameraShake(const TSubclassOf<UCameraShakeBase>& Shake) const
{
	const TObjectPtr<APlayerController> PlayerController = Cast<APlayerController>(GetController());
	if (PlayerController && PlayerController->PlayerCameraManager && Shake)
	{
		PlayerController->PlayerCameraManager->StartCameraShake(Shake);
	}
}

void ASwordShieldCharacter::VortexPressed()
{
	// Pressed again while the vortex gathers, it bursts.
	if (CurrentAction == ESwordShieldAction::Vortex && VortexStage == ESwordShieldVortexStage::Gathering)
	{
		StartVortexBurst(GetVortexCharge());
		return;
	}

	// The shield is raised to brace over the planted sword, so it must be in hand.
	if (!ThrownShield && CanStartActionFromCurrentState())
	{
		StartVortex();
	}
}

void ASwordShieldCharacter::StartVortex()
{
	if (!VortexMontage || PlayActionMontage(ESwordShieldAction::Vortex, *VortexMontage) <= 0.0f)
	{
		return;
	}

	VortexStage = ESwordShieldVortexStage::Planting;
}

void ASwordShieldCharacter::OnVortexPlantNotify(const UAnimSequenceBase& Animation)
{
	if (CurrentAction != ESwordShieldAction::Vortex || VortexStage != ESwordShieldVortexStage::Planting
		|| &Animation != ActiveActionMontage.Get())
	{
		return;
	}

	VortexStage = ESwordShieldVortexStage::Gathering;
	bVortexHoldsCharge = true;
	VortexPlantTime = GetWorld()->GetTimeSeconds();
}

void ASwordShieldCharacter::StartVortexBurst(float Charge)
{
	VortexStage = ESwordShieldVortexStage::Bursting;
	VortexBurstCharge = Charge;
	if (const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance())
	{
		AnimInstance->Montage_JumpToSection(VortexBurstSectionName, VortexMontage);
	}
}

float ASwordShieldCharacter::GetVortexCharge() const
{
	if (!bVortexHoldsCharge)
	{
		return 0.0f;
	}
	if (VortexStage == ESwordShieldVortexStage::Bursting)
	{
		return VortexBurstCharge;
	}
	return FMath::Clamp(static_cast<float>((GetWorld()->GetTimeSeconds() - VortexPlantTime) / VortexFullChargeTime), 0.0f, 1.0f);
}

float ASwordShieldCharacter::GetVortexBurstCharge() const
{
	return VortexBurstCharge;
}

void ASwordShieldCharacter::OnVortexBurstNotify(const UAnimSequenceBase& Animation)
{
	if (CurrentAction != ESwordShieldAction::Vortex || VortexStage != ESwordShieldVortexStage::Bursting
		|| &Animation != ActiveActionMontage.Get() || !bVortexHoldsCharge)
	{
		return;
	}

	bVortexHoldsCharge = false;
	ShieldCoreGlow = ShieldCoreBurstGlow;
	StartVortexHitStop();
}

void ASwordShieldCharacter::StartVortexHitStop()
{
	if (VortexHitStopDuration <= 0.0f)
	{
		StartCameraShake(VortexBurstCameraShake);
		return;
	}

	HitStopRestoredTimeDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	UGameplayStatics::SetGlobalTimeDilation(this, VortexHitStopTimeDilation);
	// Timers run on the dilated world time, so the real duration is scaled by the dilation.
	GetWorldTimerManager().SetTimer(VortexHitStopTimer, this, &ASwordShieldCharacter::EndVortexHitStop,
		VortexHitStopDuration * VortexHitStopTimeDilation, false);
}

void ASwordShieldCharacter::EndVortexHitStop()
{
	UGameplayStatics::SetGlobalTimeDilation(this, HitStopRestoredTimeDilation);
	StartCameraShake(VortexBurstCameraShake);
}

void ASwordShieldCharacter::UpdateShieldCoreGlow(float DeltaSeconds)
{
	if (!ShieldCoreMaterial)
	{
		return;
	}

	ShieldCoreGlow = FMath::FInterpTo(ShieldCoreGlow, GetVortexCharge(), DeltaSeconds, ShieldCoreGlowInterpSpeed);
	ShieldCoreMaterial->SetScalarParameterValue(ShieldCoreGlowParameterName, ShieldCoreGlow);
}

TOptional<FTransform> ASwordShieldCharacter::GetShieldInBoneTransform() const
{
	const TObjectPtr<USkeletalMesh> MeshAsset = GetMesh()->GetSkeletalMeshAsset();
	if (!MeshAsset)
	{
		return {};
	}

	const FReferenceSkeleton& RefSkeleton = MeshAsset->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindBoneIndex(ShieldBoneName);
	if (BoneIndex == INDEX_NONE)
	{
		return {};
	}

	// In the reference pose the shield's pivot is the bone's position and its axes are the mesh's.
	const FTransform BoneReference = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex);
	return FTransform(BoneReference.GetLocation()) * BoneReference.Inverse();
}

float ASwordShieldCharacter::PlayActionMontage(ESwordShieldAction NewAction, UAnimMontage& Montage)
{
	const TObjectPtr<UAnimInstance> AnimInstance = GetMeshAnimInstance();
	if (!AnimInstance)
	{
		return 0.0f;
	}

	const float PlayLength = AnimInstance->Montage_Play(&Montage);
	if (PlayLength <= 0.0f)
	{
		return 0.0f;
	}

	EndCurrentActionEffects();
	CurrentAction = NewAction;
	ActiveActionMontage = &Montage;
	++CurrentActionSerial;

	FOnMontageBlendingOutStarted BlendingOutDelegate;
	BlendingOutDelegate.BindUObject(this, &ASwordShieldCharacter::OnActionMontageBlendingOut, CurrentActionSerial);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, &Montage);
	return PlayLength;
}

void ASwordShieldCharacter::OnActionMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 ActionSerial)
{
	if (ActionSerial != CurrentActionSerial)
	{
		return;
	}

	EndCurrentActionEffects();
	CurrentAction = ESwordShieldAction::None;
	ActiveActionMontage = nullptr;
	LightAttackComboIndex = 0;
}

void ASwordShieldCharacter::EndCurrentActionEffects()
{
	switch (CurrentAction)
	{
	case ESwordShieldAction::LightAttack:
		bLightAttackBuffered = false;
		bCancelWindowOpen = false;
		break;
	case ESwordShieldAction::ShieldThrow:
		bLightAttackBuffered = false;
		bCancelWindowOpen = false;
		ApplyMovementSpeed(ESwordShieldAction::None);
		ApplyLocomotionFacing();
		break;
	case ESwordShieldAction::ShieldRecall:
		bLightAttackBuffered = false;
		bCancelWindowOpen = false;
		ApplyMovementSpeed(ESwordShieldAction::None);
		break;
	case ESwordShieldAction::Whirlwind:
		GetWorldTimerManager().ClearTimer(WhirlwindDurationTimer);
		ApplyMovementSpeed(ESwordShieldAction::None);
		break;
	case ESwordShieldAction::Charge:
		GetWorldTimerManager().ClearTimer(ChargeFullTimer);
		bChargeFull = false;
		ApplyMovementSpeed(ESwordShieldAction::None);
		break;
	case ESwordShieldAction::Dash:
		ApplyLocomotionFacing();
		break;
	case ESwordShieldAction::Plunge:
		GetWorldTimerManager().ClearTimer(PlungeHangTimer);
		bLightAttackBuffered = false;
		bCancelWindowOpen = false;
		break;
	case ESwordShieldAction::Vortex:
		bLightAttackBuffered = false;
		bCancelWindowOpen = false;
		// A vortex that has not burst loses its charge with the action; its wind ends with the montage.
		bVortexHoldsCharge = false;
		break;
	default:
		break;
	}
}

TObjectPtr<UAnimInstance> ASwordShieldCharacter::GetMeshAnimInstance() const
{
	return GetMesh()->GetAnimInstance();
}
