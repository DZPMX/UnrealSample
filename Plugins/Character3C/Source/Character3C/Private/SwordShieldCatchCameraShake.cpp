#include "SwordShieldCatchCameraShake.h"

#include "Shakes/WaveOscillatorCameraShakePattern.h"

USwordShieldCatchCameraShake::USwordShieldCatchCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern")))
{
	const TObjectPtr<UWaveOscillatorCameraShakePattern> Pattern = Cast<UWaveOscillatorCameraShakePattern>(GetRootShakePattern());
	if (!Pattern)
	{
		return;
	}

	Pattern->Duration = 0.2f;
	Pattern->BlendInTime = 0.0f;
	Pattern->BlendOutTime = 0.15f;

	// A quick vertical bump with a little sideways and pitch motion; centimetres and degrees.
	Pattern->X.Amplitude = 0.0f;
	Pattern->Y.Amplitude = 1.5f;
	Pattern->Y.Frequency = 17.0f;
	Pattern->Z.Amplitude = 2.5f;
	Pattern->Z.Frequency = 20.0f;
	Pattern->RotationAmplitudeMultiplier = 1.0f;
	Pattern->Pitch.Amplitude = 0.5f;
	Pattern->Pitch.Frequency = 14.0f;
	Pattern->Yaw.Amplitude = 0.0f;
	Pattern->Roll.Amplitude = 0.0f;
}
