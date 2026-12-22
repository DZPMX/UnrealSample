#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RDR2WeatherController.generated.h"

class ADirectionalLight;
class ASkyAtmosphere;
class UCurveFloat;
class UCurveTable;
class UMaterialInterface;
class UMaterialParameterCollection;
class UTextureRenderTarget2D;

/**
 * Drives the volumetric and high clouds from weather presets, in the editor as well as in play.
 *
 * A preset is a curve table: one row per parameter, time of day on the horizontal axis. Every frame the controller writes
 * the current weather at the current hour into the parameter collection, moves the clouds with its wind, turns the sun
 * to the hour, gives the sky the weather's air, works out the light the clouds get through it and draws the game's cloud
 * shadow map for the view rendered last. At most two weathers take part at a time, the current one and the one it is
 * changing into, as in RDR2.
 * Abstract: BP_RDR2WeatherController supplies the presets, the parameter collection, the sun orbit and the cloud shadow
 * map's render targets and materials.
 */
UCLASS(Abstract, Blueprintable)
class RDR2WEATHER_API ARDR2WeatherController : public AActor
{
	GENERATED_BODY()

public:
	ARDR2WeatherController();

	/**
	 * 每个天气预设的权重。给某个预设 1，就按过渡时长从当前天气变过去，其余自动归 0；过渡中两种天气的权重显示混合进度。
	 * 过渡中又给另一个预设 1，它保持 1 等着，当前过渡走完再变过去。只认 1，填别的数会被改回。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "天气权重"))
	TMap<TObjectPtr<UCurveTable>, float> WeatherWeights;

	/** 时刻，小时，0 到 24。预设的每个参数都随时刻变化，太阳也跟着转。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "时刻", ClampMin = "0", ClampMax = "24", UIMin = "0", UIMax = "24"))
	float TimeOfDay = 12.0f;

	/** 换天气用多少秒。0 是立刻换。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "过渡时长", ClampMin = "0", Units = "s"))
	float TransitionSeconds = 30.0f;

	/** 随时刻转动的太阳。不填就不转。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "太阳"))
	TObjectPtr<ADirectionalLight> Sun;

	/** 随天气变化的天空大气：空气和霾的浓度、颜色、臭氧，以及空气看起来有多厚。不填就不改它，云照样按天气的空气受光。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "天空大气"))
	TObjectPtr<ASkyAtmosphere> Sky;

	/** 大气层外的阳光照度。太阳的强度是它乘天气在这个时刻的倍率，夜里是 0。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "大气层外阳光", ClampMin = "0", Units = "lux"))
	float SunOutsideAir = 10.0f;

	/** 原作在云下面加的一层低空薄雾，越靠近地面越浓。关掉后阵雨的暗部会偏暗、偏冷。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "天气", meta = (DisplayName = "低空薄雾"))
	bool bLowHaze = true;

	/** 云材质读的参数集合。每个标量参数在每份预设里都有同名的一行。 */
	UPROPERTY(EditDefaultsOnly, Category = "天气数据", meta = (DisplayName = "参数集合"))
	TObjectPtr<UMaterialParameterCollection> Collection;

	/** 时刻对应太阳在轨道上的角度，度：0 在正东地平线，180 在正西地平线。 */
	UPROPERTY(EditDefaultsOnly, Category = "天气数据", meta = (DisplayName = "太阳轨道"))
	TObjectPtr<UCurveFloat> SunOrbit;

	/** 太阳轨道面的倾角，度，从正北量起。轨道面经过正东和正西的地平线。 */
	UPROPERTY(EditDefaultsOnly, Category = "天气数据", meta = (DisplayName = "太阳轨道倾角", Units = "deg"))
	float SunOrbitTilt = 0.0f;

	/** 原作的覆盖图：两层云的水平覆盖，512 格一个 32 公里周期。每帧画，云影光线读它。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "覆盖图"))
	TObjectPtr<UTextureRenderTarget2D> CoverageMap;

	/** 画覆盖图的材质。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "覆盖图材质"))
	TObjectPtr<UMaterialInterface> CoverageMapMaterial;

	/** 云影原图：每个纹素一条沿阳光穿过云层的光线，记下光被挡掉处的深度。每帧画。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "云影原图"))
	TObjectPtr<UTextureRenderTarget2D> ShadowRays;

	/** 画云影原图的材质。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "云影光线材质"))
	TObjectPtr<UMaterialInterface> ShadowRaysMaterial;

	/** 云读的云影图：云影原图过滤后的结果。每帧画。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "云影图"))
	TObjectPtr<UTextureRenderTarget2D> CloudShadowMap;

	/** 把云影原图过滤成云影图的材质。 */
	UPROPERTY(EditDefaultsOnly, Category = "云影", meta = (DisplayName = "云影过滤材质"))
	TObjectPtr<UMaterialInterface> ShadowFilterMaterial;

	/** 推进一帧：接收新给的 1，走过渡，按风移动云，写参数集合，转太阳，画云影图。Tick 每帧调用它；关掉 Tick 时可以手动调用。 */
	UFUNCTION(BlueprintCallable, Category = "天气")
	void AdvanceWeather(float DeltaSeconds);

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

private:
	/** Settles on the preset with the largest weight, without a transition. */
	void StartAtHeaviestWeather();
	/** Takes a weight newly set to 1 as a request for that weather. */
	void TakeRequest();
	void MoveTransition(float DeltaSeconds);
	void MoveClouds(float DeltaSeconds);
	/** Writes the weights back so that they show the current mix, and remembers them to tell new requests from them. */
	void ShowWeights();
	void WriteClouds() const;
	void PlaceSun() const;
	/** Sets the sun's strength, gives the sky the weather's air and writes the light the clouds get through it. Does nothing without a sun. */
	void LightClouds() const;
	/**
	 * Works out the cloud shadow map's frame for the first view rendered last frame and the sun, writes it to the collection
	 * and draws the coverage map, the shadow rays and the filtered map, in that order. Does nothing without a sun, a rendered
	 * view or any of the six cloud shadow assets; the map then keeps what it last held.
	 */
	void DrawCloudShadow() const;
	/** The parameter's value in the current mix at the current hour. */
	float ReadWeather(FName Parameter) const;
	/** The three rows of a colour, named after it with R, G and B at the end. */
	FVector ReadWeatherColor(const TCHAR* Name) const;
	float ReadPreset(const UCurveTable* Preset, FName Parameter) const;

	/** The weather being left; the current weather when no transition runs. */
	UPROPERTY(Transient)
	TObjectPtr<UCurveTable> FromWeather;

	/** The weather being changed into; equal to FromWeather when no transition runs. */
	UPROPERTY(Transient)
	TObjectPtr<UCurveTable> ToWeather;

	/** A weather asked for during a transition, started once that transition ends. */
	UPROPERTY(Transient)
	TObjectPtr<UCurveTable> NextWeather;

	/** The weights as the controller last wrote them. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UCurveTable>, float> ShownWeights;

	/** Progress from FromWeather to ToWeather, 0 to 1. */
	float Blend = 0.0f;

	/** Distances the wind has carried the clouds, metres, game axes (x east, y north, z up). */
	FVector MapDrift = FVector::ZeroVector;
	FVector LargeNoiseDrift = FVector::ZeroVector;
	FVector DetailNoiseDrift = FVector::ZeroVector;
	/** The high clouds move east only. */
	double CirrusDrift = 0.0;
};
