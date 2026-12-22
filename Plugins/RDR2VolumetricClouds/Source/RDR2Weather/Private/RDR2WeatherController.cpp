#include "RDR2WeatherController.h"

#include "Components/LightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/CurveTable.h"
#include "Engine/DirectionalLight.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "RDR2AirLight.h"

namespace RDR2WeatherNames
{
	// Preset rows that are not collection parameters.
	const FName ProfileRow(TEXT("ProfileRow"));             // row of T_RDR2Weather_Profiles holding the weather's height profile
	const FName WindSpeed(TEXT("WindSpeed"));               // m/s
	const FName WindFromDirection(TEXT("WindFromDirection")); // degrees clockwise from north, where the wind comes from
	const FName LargeWindScale(TEXT("LargeWindScale"));
	const FName LargeRiseSpeed(TEXT("LargeRiseSpeed"));     // m/s
	const FName DetailWindScale(TEXT("DetailWindScale"));
	const FName DetailRiseSpeed(TEXT("DetailRiseSpeed"));   // m/s

	// The weather's air and light, worked into the vectors below.
	const FName SunOutput(TEXT("SunOutput"));               // share of SunOutsideAir
	const FName GasDivisor(TEXT("GasDivisor"));             // thins the gas
	const FName Ozone(TEXT("Ozone"));
	const FName ParticleDensity(TEXT("ParticleDensity"));
	const FName ParticleGain(TEXT("ParticleGain"));
	const FName ParticleHeight(TEXT("ParticleHeight"));     // km
	const FName ParticleForward(TEXT("ParticleForward"));
	const FName AirDistanceScale(TEXT("AirDistanceScale"));
	const FName AirKeptInShadow(TEXT("AirKeptInShadow"));
	const FName SunStrength(TEXT("SunStrength"));
	const FName SunTintKept(TEXT("SunTintKept"));
	const FName SunDimmingKept(TEXT("SunDimmingKept"));
	const FName FillStrength(TEXT("FillStrength"));
	const FName SkyStrength(TEXT("SkyStrength"));
	const FName SkyDarkening(TEXT("SkyDarkening"));
	const FName CirrusDimming(TEXT("CirrusDimming"));

	// Collection parameters the controller also handles itself.
	const FName CloudTop(TEXT("CloudTop"));                 // the weather's cloud top, m
	const FName HazeDensity(TEXT("HazeDensity"));           // 0 while the low haze is switched off

	// Vector parameters of the collection that the controller works out itself.
	const FName ProfileRows(TEXT("ProfileRows"));           // profile row of FromWeather, of ToWeather, Blend
	const FName Upwind(TEXT("Upwind"));                     // horizontal unit vector towards where the wind comes from
	const FName MapDrift(TEXT("MapDrift"));
	const FName LargeNoiseDrift(TEXT("LargeNoiseDrift"));
	const FName DetailNoiseDrift(TEXT("DetailNoiseDrift"));
	const FName CirrusDrift(TEXT("CirrusDrift"));
	const FName CloudShadowView(TEXT("CloudShadowView"));     // UE world position of the view the cloud shadow map follows, cm
	const FName CloudShadowCenter(TEXT("CloudShadowCenter")); // map centre from the point at game height 0 below that view, game axes, m
	const FName CloudShadowAcross(TEXT("CloudShadowAcross")); // the map's first axis, game axes
	const FName CloudShadowAlong(TEXT("CloudShadowAlong"));   // the map's second axis, game axes
	const FName CloudShadowDown(TEXT("CloudShadowDown"));     // the light's direction of travel, game axes
	const FName CloudSunLight(TEXT("CloudSunLight"));         // sunlight on the clouds, before phase and visibility
	const FName CloudSunFill(TEXT("CloudSunFill"));           // light of the sky around the zenith, before visibility
	const FName CloudSkyLight(TEXT("CloudSkyLight"));         // light of the upper half of the sky, before visibility
	const FName CirrusSunLight(TEXT("CirrusSunLight"));       // sunlight on the high clouds, before phase
	const FName AirInShadow(TEXT("AirInShadow"));             // share of the air's own light that stays where clouds shade it
}

// The game's air at a weather value of 1, per metre at ground level: read from captured frames, which it matches within 0.2%.
namespace RDR2AirScale
{
	const FVector GasScattering(5.4738e-6, 1.27898e-5, 3.1225e-5);   // at GasWavelength, divided by the weather's value
	const FVector GasWavelength(680.0, 550.0, 440.0);               // nm; gas scatters by the inverse fourth power of the wavelength
	const FVector OzoneAbsorption(4.1776e-6, 1.01189e-5, 4.153e-7);
	constexpr double ParticleScattering = 4.0e-6;
	constexpr double SunlightHeight = 1500.0;                       // m: where the clouds' sunlight is read
	constexpr double CirrusHeight = 8000.0;                         // m: where the high clouds' sunlight is read
	constexpr double NoLight = 1.0e-30;                             // squared: only a sky without any light has no colour. UE's default would cut off dusk
}

// The frame of the game's cloud shadow map (cloud_reference.py, ShadowProjection, in SourceArt/RDR2Cloud).
namespace RDR2CloudShadow
{
	constexpr double PlanetRadius = 318000.0;   // m: the cloud layer's curvature, the clouds' material parameter PlanetRadius
	constexpr double MaxReach = 32000.0;        // m: how far up the light from the ground the map's centre may lie
	constexpr double PlaneOffset = 1.0;         // share of the way from the ground to the cloud top where the map plane lies
	constexpr double ParallelLimit = 0.99;      // a reference axis this close to the light gives way to the next one
}

namespace
{
	const FString CurveContext(TEXT("RDR2 weather controller"));

	double DegreeSine(double Degrees) { return FMath::Sin(FMath::DegreesToRadians(Degrees)); }
	double DegreeCosine(double Degrees) { return FMath::Cos(FMath::DegreesToRadians(Degrees)); }

	/**
	 * Sunlight on a cloud, as a share of the light outside the air: the game splits what the air lets through, divided by pi, into a
	 * colour of length 1 and a strength, and keeps only the weather's share of each. A weather can give back light the air takes away,
	 * but not light from below the horizon: at night the game lights the clouds with the moon instead, which is not part of this.
	 */
	FVector SunOnCloud(const FRDR2SunThroughAir& SunLeft, double Height, double ToSunUp, double TintKept, double DimmingKept)
	{
		const FVector Passed = SunLeft.At(Height) / UE_DOUBLE_PI;
		return FMath::Lerp(FVector::OneVector, Passed.GetSafeNormal(), TintKept) * FMath::Lerp(1.0, Passed.Size(), DimmingKept)
			* FRDR2SunThroughAir::AboveHorizon(Height, ToSunUp);
	}

	/** Gives the component the same air. UE tints scattered light only by scattering less of it, so the rest is absorbed instead. */
	void GiveAir(USkyAtmosphereComponent& Atmosphere, const FRDR2Air& Air, double DistanceScale)
	{
		constexpr double PerKilometre = 1000.0;
		Atmosphere.SetRayleighScatteringScale(PerKilometre * Air.GasScattering.Z);
		Atmosphere.SetRayleighScattering(FLinearColor(Air.GasScattering * Air.GasTint / Air.GasScattering.Z));
		Atmosphere.SetOtherAbsorptionScale(PerKilometre * Air.GasScattering.Z);
		Atmosphere.SetOtherAbsorption(FLinearColor((Air.OzoneAbsorption + Air.GasScattering * (FVector::OneVector - Air.GasTint)) / Air.GasScattering.Z));
		Atmosphere.SetMieScatteringScale(PerKilometre * Air.ParticleScattering);
		Atmosphere.SetMieScattering(FLinearColor(Air.ParticleTint));
		Atmosphere.SetMieAbsorptionScale(PerKilometre * Air.ParticleScattering);
		Atmosphere.SetMieAbsorption(FLinearColor(FVector(1.0 + FRDR2Air::ParticleAbsorption) - Air.ParticleTint));
		Atmosphere.SetMieExponentialDistribution(Air.ParticleHeight / PerKilometre);
		Atmosphere.SetMieAnisotropy(Air.ParticleForward);
		Atmosphere.SetAerialPespectiveViewDistanceScale(DistanceScale);
	}
}

ARDR2WeatherController::ARDR2WeatherController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ARDR2WeatherController::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	AdvanceWeather(0.0f);
}

void ARDR2WeatherController::BeginPlay()
{
	Super::BeginPlay();
	StartAtHeaviestWeather();
	AdvanceWeather(0.0f);
}

void ARDR2WeatherController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvanceWeather(DeltaSeconds);
}

void ARDR2WeatherController::AdvanceWeather(float DeltaSeconds)
{
	if (!FromWeather)
	{
		StartAtHeaviestWeather();
		if (!FromWeather)
		{
			return;
		}
	}
	TakeRequest();
	MoveTransition(DeltaSeconds);
	MoveClouds(DeltaSeconds);
	ShowWeights();
	WriteClouds();
	PlaceSun();
	LightClouds();
	DrawCloudShadow();
}

void ARDR2WeatherController::StartAtHeaviestWeather()
{
	UCurveTable* Heaviest = nullptr;
	float LargestWeight = 0.0f;
	for (const TPair<TObjectPtr<UCurveTable>, float>& Entry : WeatherWeights)
	{
		if (Entry.Key && Entry.Value > LargestWeight)
		{
			Heaviest = Entry.Key;
			LargestWeight = Entry.Value;
		}
	}
	FromWeather = Heaviest;
	ToWeather = Heaviest;
	NextWeather = nullptr;
	Blend = 0.0f;
	if (Heaviest)
	{
		ShowWeights();
	}
}

void ARDR2WeatherController::TakeRequest()
{
	UCurveTable* Requested = nullptr;
	for (const TPair<TObjectPtr<UCurveTable>, float>& Entry : WeatherWeights)
	{
		const float* Shown = ShownWeights.Find(Entry.Key);
		if (Entry.Key && Entry.Value >= 1.0f && (!Shown || *Shown < 1.0f))
		{
			Requested = Entry.Key;
			break;
		}
	}
	if (!Requested)
	{
		return;
	}
	if (FromWeather == ToWeather)
	{
		ToWeather = Requested;
	}
	else
	{
		NextWeather = Requested == ToWeather ? nullptr : Requested;
	}
}

void ARDR2WeatherController::MoveTransition(float DeltaSeconds)
{
	if (FromWeather == ToWeather && NextWeather)
	{
		ToWeather = NextWeather;
		NextWeather = nullptr;
	}
	if (FromWeather != ToWeather)
	{
		Blend = FMath::Min(Blend + DeltaSeconds / FMath::Max(TransitionSeconds, 0.001f), 1.0f);
		if (Blend >= 1.0f)
		{
			FromWeather = ToWeather;
			Blend = 0.0f;
		}
	}
}

void ARDR2WeatherController::MoveClouds(float DeltaSeconds)
{
	const double Travelled = ReadWeather(RDR2WeatherNames::WindSpeed) * DeltaSeconds;
	const double ComingFrom = ReadWeather(RDR2WeatherNames::WindFromDirection);
	const FVector Downwind(-DegreeSine(ComingFrom) * Travelled, -DegreeCosine(ComingFrom) * Travelled, 0.0);

	MapDrift += Downwind;
	const double LargeShare = ReadWeather(RDR2WeatherNames::LargeWindScale);
	LargeNoiseDrift += (Downwind + FVector(0.0, 0.0, ReadWeather(RDR2WeatherNames::LargeRiseSpeed) * DeltaSeconds)) * LargeShare;
	const double DetailShare = ReadWeather(RDR2WeatherNames::DetailWindScale);
	DetailNoiseDrift += (Downwind + FVector(0.0, 0.0, ReadWeather(RDR2WeatherNames::DetailRiseSpeed) * DeltaSeconds)) * DetailShare;
	CirrusDrift += Travelled;
}

void ARDR2WeatherController::ShowWeights()
{
	for (TPair<TObjectPtr<UCurveTable>, float>& Entry : WeatherWeights)
	{
		float Weight = 0.0f;
		if (Entry.Key == FromWeather)
		{
			Weight = FromWeather == ToWeather ? 1.0f : 1.0f - Blend;
		}
		else if (Entry.Key == ToWeather)
		{
			Weight = Blend;
		}
		else if (NextWeather && Entry.Key == NextWeather)
		{
			Weight = 1.0f;
		}
		Entry.Value = Weight;
	}
	ShownWeights = WeatherWeights;
}

void ARDR2WeatherController::WriteClouds() const
{
	UWorld* World = GetWorld();
	UMaterialParameterCollectionInstance* Instance = World && Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
	if (!Instance)
	{
		return;
	}
	for (const FCollectionScalarParameter& Parameter : Collection->ScalarParameters)
	{
		Instance->SetScalarParameterValue(Parameter.ParameterName, ReadWeather(Parameter.ParameterName));
	}
	if (!bLowHaze)
	{
		Instance->SetScalarParameterValue(RDR2WeatherNames::HazeDensity, 0.0f);
	}
	Instance->SetVectorParameterValue(RDR2WeatherNames::ProfileRows, FLinearColor(
		ReadPreset(FromWeather, RDR2WeatherNames::ProfileRow), ReadPreset(ToWeather, RDR2WeatherNames::ProfileRow), Blend, 1.0f));
	const double ComingFrom = ReadWeather(RDR2WeatherNames::WindFromDirection);
	Instance->SetVectorParameterValue(RDR2WeatherNames::Upwind, FVector(DegreeSine(ComingFrom), DegreeCosine(ComingFrom), 0.0));
	Instance->SetVectorParameterValue(RDR2WeatherNames::MapDrift, MapDrift);
	Instance->SetVectorParameterValue(RDR2WeatherNames::LargeNoiseDrift, LargeNoiseDrift);
	Instance->SetVectorParameterValue(RDR2WeatherNames::DetailNoiseDrift, DetailNoiseDrift);
	Instance->SetVectorParameterValue(RDR2WeatherNames::CirrusDrift, FVector(CirrusDrift, 0.0, 0.0));
}

void ARDR2WeatherController::PlaceSun() const
{
	if (!Sun || !SunOrbit)
	{
		return;
	}
	// Towards the sun, game axes: (cos a, sin a cos t, sin a sin t). UE's Y is the game's -Y, and the light shines the other way.
	const double Along = SunOrbit->GetFloatValue(TimeOfDay);
	const double Lifted = DegreeSine(Along);
	const FVector Shining(-DegreeCosine(Along), Lifted * DegreeCosine(SunOrbitTilt), -Lifted * DegreeSine(SunOrbitTilt));
	Sun->SetActorRotation(FRotationMatrix::MakeFromX(Shining).Rotator());
}

void ARDR2WeatherController::LightClouds() const
{
	using namespace RDR2WeatherNames;
	if (!Sun)
	{
		return;
	}
	const double Outside = SunOutsideAir * ReadWeather(SunOutput);
	Sun->GetLightComponent()->SetIntensity(Outside);

	FRDR2Air Air;
	const FVector Shift = RDR2AirScale::GasWavelength / ReadWeatherColor(TEXT("GasWavelength")).ComponentMax(FVector::OneVector);
	Air.GasScattering = RDR2AirScale::GasScattering * Shift * Shift * Shift * Shift / FMath::Max(ReadWeather(GasDivisor), 0.01f);
	Air.GasTint = ReadWeatherColor(TEXT("GasTint"));
	Air.OzoneAbsorption = RDR2AirScale::OzoneAbsorption * ReadWeather(Ozone);
	Air.ParticleScattering = RDR2AirScale::ParticleScattering * ReadWeather(ParticleDensity) * (1.0 + ReadWeather(ParticleGain));
	Air.ParticleTint = ReadWeatherColor(TEXT("ParticleTint"));
	Air.ParticleHeight = 1000.0 * FMath::Max(ReadWeather(ParticleHeight), 0.01f);
	Air.ParticleForward = FMath::Clamp(ReadWeather(ParticleForward), 0.0f, 0.99f);
	if (Sky)
	{
		GiveAir(*Sky->GetComponent(), Air, ReadWeather(AirDistanceScale));
	}

	UWorld* World = GetWorld();
	UMaterialParameterCollectionInstance* Instance = World && Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
	if (!Instance)
	{
		return;
	}
	// Game axes: UE's Y is the game's -Y, and the light shines the other way.
	const FVector Shining = Sun->GetActorForwardVector();
	const FVector ToSun(-Shining.X, Shining.Y, -Shining.Z);
	const FRDR2SunThroughAir SunLeft(Air, ToSun.Z);
	const FRDR2SkyLight SkyLight(Air, ToSun, SunLeft);

	const FVector SkyColor = ReadWeatherColor(TEXT("SkyColor")) * ReadWeather(SkyStrength) * Outside;
	const FVector FromSky = SkyLight.UpperHalf * SkyColor / (UE_DOUBLE_PI * FMath::Max(ReadWeather(SkyDarkening), 0.01f));
	const FVector OnClouds = SunOnCloud(SunLeft, RDR2AirScale::SunlightHeight, ToSun.Z, ReadWeather(SunTintKept), ReadWeather(SunDimmingKept));
	const FVector OnCirrus = SunOnCloud(SunLeft, RDR2AirScale::CirrusHeight, ToSun.Z, 1.0, ReadWeather(CirrusDimming));
	const FVector SunColor = ReadWeatherColor(TEXT("SunColor"));
	const FVector Sunlight = SunColor * ReadWeather(SunStrength) * Outside;
	Instance->SetVectorParameterValue(CloudSunLight, OnClouds * Sunlight);
	Instance->SetVectorParameterValue(CirrusSunLight, OnCirrus * Sunlight);
	Instance->SetVectorParameterValue(CloudSunFill, SkyLight.Zenith * SkyColor * SunColor * ReadWeather(FillStrength));
	Instance->SetVectorParameterValue(CloudSkyLight, FromSky);
	Instance->SetVectorParameterValue(AirInShadow, FromSky.GetSafeNormal(RDR2AirScale::NoLight) * ReadWeather(AirKeptInShadow));
}

void ARDR2WeatherController::DrawCloudShadow() const
{
	UWorld* World = GetWorld();
	UMaterialParameterCollectionInstance* Instance = World && Collection ? World->GetParameterCollectionInstance(Collection) : nullptr;
	if (!Instance || !Sun || World->ViewLocationsRenderedLastFrame.IsEmpty() || !CoverageMap || !CoverageMapMaterial
		|| !ShadowRays || !ShadowRaysMaterial || !CloudShadowMap || !ShadowFilterMaterial)
	{
		return;
	}
	// Game axes: UE's Y is the game's -Y.
	const FVector Shining = Sun->GetActorForwardVector();
	const FVector Down(Shining.X, -Shining.Y, Shining.Z);

	// From the ground below the view up the light to where it leaves the cloud top, on the sphere of the cloud layer whose centre
	// lies PlanetRadius below that ground point.
	const double Top = ReadWeather(RDR2WeatherNames::CloudTop);
	const double HalfB = -RDR2CloudShadow::PlanetRadius * Down.Z;
	const double ToCloudTop = -HalfB + FMath::Sqrt(HalfB * HalfB + Top * (2.0 * RDR2CloudShadow::PlanetRadius + Top));
	const double Reach = ToCloudTop <= RDR2CloudShadow::MaxReach ? ToCloudTop : RDR2CloudShadow::MaxReach;
	const FVector Center = -Down * (Reach * RDR2CloudShadow::PlaneOffset);

	FVector Reference = FVector::ZAxisVector;
	if (FMath::Abs(Down | Reference) > RDR2CloudShadow::ParallelLimit)
	{
		Reference = FVector::XAxisVector;
		if (FMath::Abs(Down | Reference) > RDR2CloudShadow::ParallelLimit)
		{
			Reference = FVector::YAxisVector;
		}
	}
	const FVector Across = (Down ^ Reference).GetSafeNormal();
	const FVector Along = (Down ^ Across).GetSafeNormal();

	Instance->SetVectorParameterValue(RDR2WeatherNames::CloudShadowView, World->ViewLocationsRenderedLastFrame[0]);
	Instance->SetVectorParameterValue(RDR2WeatherNames::CloudShadowCenter, Center);
	Instance->SetVectorParameterValue(RDR2WeatherNames::CloudShadowAcross, Across);
	Instance->SetVectorParameterValue(RDR2WeatherNames::CloudShadowAlong, Along);
	Instance->SetVectorParameterValue(RDR2WeatherNames::CloudShadowDown, Down);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, CoverageMap, CoverageMapMaterial);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, ShadowRays, ShadowRaysMaterial);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, CloudShadowMap, ShadowFilterMaterial);
}

float ARDR2WeatherController::ReadWeather(FName Parameter) const
{
	return FMath::Lerp(ReadPreset(FromWeather, Parameter), ReadPreset(ToWeather, Parameter), Blend);
}

FVector ARDR2WeatherController::ReadWeatherColor(const TCHAR* Name) const
{
	return FVector(ReadWeather(FName(FString(Name) + TEXT("R"))), ReadWeather(FName(FString(Name) + TEXT("G"))), ReadWeather(FName(FString(Name) + TEXT("B"))));
}

float ARDR2WeatherController::ReadPreset(const UCurveTable* Preset, FName Parameter) const
{
	const FRealCurve* Curve = Preset ? Preset->FindCurve(Parameter, CurveContext) : nullptr;
	return Curve ? Curve->Eval(TimeOfDay) : 0.0f;
}
