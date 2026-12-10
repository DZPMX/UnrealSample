#include "SwordShieldCharacter.h"

#include "AnimationRuntime.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "LocalWindSubsystem.h"
#include "SwordShieldCatchCameraShake.h"
#include "SwordShieldThrownShield.h"
#include "TimerManager.h"

namespace SwordShieldCharacter
{
	const FName DodgeRootMotionSourceName(TEXT("SwordShieldDodge"));

	/** Half-width, in degrees from the facing direction, of the sector that selects the forward and backward dodge. */
	constexpr float DodgeForwardSectorHalfAngle = 45.0f;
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

	CatchCameraShake = USwordShieldCatchCameraShake::StaticClass();
}

void ASwordShieldCharacter::BeginPlay()
{
	Super::BeginPlay();

	MeshBaseRelativeRotation = GetMesh()->GetRelativeRotation().Quaternion();
	PreviousYaw = GetActorRotation().Yaw;
	BaseCameraArmLength = CameraBoom->TargetArmLength;
	BaseCameraSocketOffset = CameraBoom->SocketOffset;
	ApplyMovementSpeed(ESwordShieldAction::None);
}

void ASwordShieldCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ThrownShield)
	{
		ThrownShield->Destroy();
		ThrownShield = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void ASwordShieldCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateTurnLean(DeltaSeconds);
	UpdateShieldCamera(DeltaSeconds);
}

void ASwordShieldCharacter::UpdateShieldCamera(float DeltaSeconds)
{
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
	CameraBoom->TargetArmLength = FMath::Lerp(BaseCameraArmLength, AimCameraArmLength, CurrentAimCameraBlend) + CurrentCatchCameraPull;
	CameraBoom->SocketOffset = FMath::Lerp(BaseCameraSocketOffset, AimCameraSocketOffset, CurrentAimCameraBlend);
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
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::JumpPressed);
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::JumpReleased);
	EnhancedInput->BindAction(LightAttackAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::LightAttackInputStarted);
	EnhancedInput->BindAction(LightAttackAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::LightAttackInputReleased);
	EnhancedInput->BindAction(WhirlwindAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::WhirlwindPressed);
	EnhancedInput->BindAction(WhirlwindAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::WhirlwindReleased);
	EnhancedInput->BindAction(DodgeAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::DodgePressed);
	EnhancedInput->BindAction(SprintAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::SprintPressed);
	EnhancedInput->BindAction(SprintAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::SprintReleased);
	EnhancedInput->BindAction(ShieldThrowAction, ETriggerEvent::Started, this, &ASwordShieldCharacter::ShieldThrowPressed);
	EnhancedInput->BindAction(ShieldThrowAction, ETriggerEvent::Completed, this, &ASwordShieldCharacter::ShieldThrowReleased);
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
		LocalWind->SetPivotComponent(GetCapsuleComponent());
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
	const FVector2D Input = Value.Get<FVector2D>();
	AddControllerYawInput(Input.X);
	AddControllerPitchInput(Input.Y);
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
	bLightAttackInputHeld = false;
	bChargeHoldReached = false;
	GetWorldTimerManager().ClearTimer(ChargeHoldTimer);
	if (CurrentAction == ESwordShieldAction::Charge)
	{
		ReleaseCharge();
	}
	else
	{
		LightAttackTapped();
	}
}

void ASwordShieldCharacter::LightAttackTapped()
{
	if (HasCancelWindow(CurrentAction) && !bCancelWindowOpen)
	{
		bLightAttackBuffered = true;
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

void ASwordShieldCharacter::DodgePressed()
{
	const bool bCancelsLoopingAction = CurrentAction == ESwordShieldAction::Whirlwind || CurrentAction == ESwordShieldAction::Charge;
	if (bCancelsLoopingAction || CanStartActionFromCurrentState())
	{
		StartDodge();
	}
}

void ASwordShieldCharacter::SprintPressed()
{
	bSprintInputHeld = true;
	ApplyMovementSpeed(CurrentAction);
}

void ASwordShieldCharacter::SprintReleased()
{
	bSprintInputHeld = false;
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
	GetCharacterMovement()->MaxWalkSpeed = (bSprintInputHeld ? SprintSpeed : WalkSpeed) * SpeedScale;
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
		|| Action == ESwordShieldAction::ShieldRecall;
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
	const FVector FacingDirection = MoveInputDirection.GetSafeNormal2D();
	if (!FacingDirection.IsNearlyZero())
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

	if (!bWhirlwindInputHeld)
	{
		FinishWhirlwindAfterCurrentTurn();
	}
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

void ASwordShieldCharacter::StartDodge()
{
	FVector Direction = MoveInputDirection.GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		Direction = -GetActorForwardVector().GetSafeNormal2D();
	}

	const TObjectPtr<UAnimMontage> Montage = SelectDodgeMontage(Direction);
	if (!Montage)
	{
		return;
	}

	const float PlayLength = PlayActionMontage(ESwordShieldAction::Dodge, *Montage);
	if (PlayLength <= 0.0f)
	{
		return;
	}

	GetCharacterMovement()->bOrientRotationToMovement = false;

	const TSharedPtr<FRootMotionSource_ConstantForce> DodgeMotion = MakeShared<FRootMotionSource_ConstantForce>();
	DodgeMotion->InstanceName = SwordShieldCharacter::DodgeRootMotionSourceName;
	DodgeMotion->AccumulateMode = ERootMotionAccumulateMode::Override;
	DodgeMotion->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
	DodgeMotion->Duration = PlayLength;
	DodgeMotion->Force = Direction * (DodgeDistance / PlayLength);
	DodgeMotion->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	DodgeMotion->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	GetCharacterMovement()->ApplyRootMotionSource(DodgeMotion);
}

TObjectPtr<UAnimMontage> ASwordShieldCharacter::SelectDodgeMontage(const FVector& WorldDirection) const
{
	const FVector LocalDirection = GetActorTransform().InverseTransformVectorNoScale(WorldDirection);
	const float AngleFromFacing = FMath::RadiansToDegrees(FMath::Atan2(LocalDirection.Y, LocalDirection.X));

	if (FMath::Abs(AngleFromFacing) <= SwordShieldCharacter::DodgeForwardSectorHalfAngle)
	{
		return DodgeForwardMontage;
	}
	if (FMath::Abs(AngleFromFacing) >= 180.0f - SwordShieldCharacter::DodgeForwardSectorHalfAngle)
	{
		return DodgeBackwardMontage;
	}
	return AngleFromFacing > 0.0f ? DodgeRightMontage : DodgeLeftMontage;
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

	const TObjectPtr<APlayerController> PlayerController = Cast<APlayerController>(GetController());
	if (PlayerController && PlayerController->PlayerCameraManager && CatchCameraShake)
	{
		PlayerController->PlayerCameraManager->StartCameraShake(CatchCameraShake);
	}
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
		GetCharacterMovement()->bOrientRotationToMovement = true;
		GetCharacterMovement()->bUseControllerDesiredRotation = false;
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
	case ESwordShieldAction::Dodge:
		GetCharacterMovement()->bOrientRotationToMovement = true;
		break;
	default:
		break;
	}
}

TObjectPtr<UAnimInstance> ASwordShieldCharacter::GetMeshAnimInstance() const
{
	return GetMesh()->GetAnimInstance();
}
