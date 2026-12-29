// CONTACT - ContactSystems: particles (dust, smoke, fire, flashes, sparks) and spent cartridge cases.
//
// A small CPU particle system, because the project has no Niagara assets and none are needed for this: every particle is one instance of a
// camera-facing quad (alpha blended or additive, soft edged, coloured per instance by M_ContactParticle / M_ContactParticleAdd), every spent case is
// one instance of an imported cartridge mesh (CC0 Flat Ammunition: 9x19 / 5.56x45 / 12 gauge) that really falls, bounces and comes to rest.
// The quality setting (contact.fx.quality 0..3, Settings > Video > Effects) scales how many particles each effect makes.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ContactTypes.h"
#include "ContactFx.generated.h"

namespace ContactFx
{
	/** 0 low .. 3 ultra (contact.fx.quality). */
	CONTACTSYSTEMS_API int32 Quality();
	/** How many of N particles an effect makes at the current quality. */
	CONTACTSYSTEMS_API int32 Scaled(int32 N);
	/** The tint of the dust a surface throws up (alpha 0 = it throws none: wet or hard bare surfaces). */
	CONTACTSYSTEMS_API FLinearColor DustColour(EContactSurface Surface, float Wetness);

	/** One simulated puff. Public so that tests can read it. */
	struct FParticle
	{
		FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;
		float Age = 0.f, Life = 0.f;
		float Size0 = 10.f, Size1 = 10.f;        // cm, at birth and at death
		float Roll = 0.f, RollRate = 0.f;        // degrees, degrees per second
		FLinearColor Colour0 = FLinearColor::White, Colour1 = FLinearColor::White;
		float Alpha = 1.f;                       // peak opacity
		float Drag = 1.f;                        // 1/s
		float Rise = 0.f;                        // cm/s^2, up (hot smoke), negative = falls
		float Wind = 1.f;                        // how much the wind pushes it (0..1)
		bool bCollide = false;                   // blood droplets: line-trace and stain on impact
		bool bFlatOnGround = false;              // blood puddle: lie on the surface instead of facing the camera
		FVector FlatNormal = FVector::UpVector;
		bool bAlive = false;
	};

	enum class ECasing : uint8 { Pistol, Rifle, Shotgun };

	/** Which rounds are drawn in flight on this machine (contact.tracers): 0 none, 1 the tracer rounds a weapon is loaded with, 2 every round. */
	CONTACTSYSTEMS_API int32 TracerMode();

	/** A glowing round in flight. It only shows where a shot went: the shot itself has already been worked out by the server. */
	struct FTracer
	{
		FVector From = FVector::ZeroVector, To = FVector::ZeroVector;
		float Age = 0.f, Flight = 0.f;           // seconds
		bool bAlive = false, bDrawn = false;
		/** Where it is T seconds after leaving the muzzle: along the line, lifted by the arc gravity makes of it. */
		CONTACTSYSTEMS_API FVector At(float T) const;
	};
}

UCLASS()
class CONTACTSYSTEMS_API UContactFxSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UContactFxSubsystem* Get(const UWorld* World);
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UContactFxSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual void Deinitialize() override;

	// ---- effects (all are no-ops on a dedicated server) ----
	/** A single puff, for effects that are not covered below. */
	void Emit(const ContactFx::FParticle& P, bool bAdditive);
	/** Dust kicked off a surface: puffs thrown out along the normal. Strength 0..1 scales number, size and speed. */
	void Dust(const FVector& Where, const FVector& Normal, float Strength, const FLinearColor& Tint);
	/** A drifting puff of smoke. */
	void Smoke(const FVector& Where, const FVector& Velocity, float SizeCm, float LifeS, const FLinearColor& Colour, float Alpha);
	/** A fireball with a rising black column, sparks and a ground shock of dust. */
	void Explosion(const FVector& Where, float RadiusCm);
	/** A burning engine or wreck: flames and dark smoke, a little per call (call every frame while it burns). */
	void Burning(const FVector& Where, float Intensity, float Dt);
	/** A muzzle blast: a bright flash, a puff of gas and unburnt-powder sparks. Scale ~1 for a rifle. */
	void MuzzleFlash(const FVector& Where, const FVector& Direction, float Scale);
	/** Hot sparks flying off Normal (a bullet on metal, a rotor strike). */
	void Sparks(const FVector& Where, const FVector& Normal, int32 Count, float Speed = 600.f);
	/** Air pushed down by a rotor: dust on the ground ring under the hub. Call every frame; it makes its own rate. */
	void RotorWash(const FVector& HubWorld, float RotorRadiusCm, float Strength, float Dt, const FVector& AircraftVelocityCmS);
	/** A bullet striking a surface: dust (or none, on wet ground), and sparks off metal. Normal points out of the surface. */
	void Impact(const FVector& Where, const FVector& Normal, EContactSurface Surface, float Strength);
	/** Flesh hit: arterial mist + heavier droplets that fall and stain (Normal = outgoing / exit side). Strength ~0..2 from energy. */
	void BloodSpray(const FVector& Where, const FVector& Normal, float Strength);
	/** Ongoing wound drip while bleeding; call each frame with Bleed01 from medical bleed rate. */
	void BloodDrip(const FVector& Where, float Bleed01, float Dt);
	/** Grow a match-long puddle under a body that has been bleeding on the spot (AmountCm/sec scaled by Bleed01). */
	void BloodPoolGrow(const FVector& BodyWorld, float Bleed01, float Dt);
	/** Deprecated: puddles use solid mesh planes in ContactDamage (particle planes drew as green boxes). Kept as a no-op. */
	void BloodGroundSplat(const FVector& Where, const FVector& Normal, float SizeCm);
	/** The ground end of RotorWash (public for tests): the dust a rotor of S (0..~1.5, already scaled by height) raises from this surface. */
	void RotorWashAt(const FVector& GroundPoint, float Height, EContactSurface Surface, float RotorRadiusCm, float S, float Dt, const FVector& AircraftVelocityCmS);
	/** A spent cartridge case leaving the weapon. */
	void EjectCasing(const FVector& Where, const FVector& Velocity, ContactFx::ECasing Kind);
	/** A tracer round burning its way from the muzzle to where the shot ended, taking FlightS to get there. */
	void Tracer(const FVector& Muzzle, const FVector& End, float FlightS);

	// ---- for tests and the performance overlay ----
	int32 NumAlpha() const { int32 N = 0; for (const ContactFx::FParticle& P : Alpha) { N += P.bAlive ? 1 : 0; } return N; }
	int32 NumAdditive() const { int32 N = 0; for (const ContactFx::FParticle& P : Additive) { N += P.bAlive ? 1 : 0; } return N; }
	int32 NumTracers() const { int32 N = 0; for (const ContactFx::FTracer& T : Tracers) { N += T.bAlive ? 1 : 0; } return N; }
	int32 NumCasings() const;
	int32 NumCasingsAtRest() const;
	/** The highest point any live casing has fallen from, and the lowest it has been: lets a test see that they fall. */
	bool GetCasingExtents(float& OutMinZ, float& OutMaxZ) const;
	const TArray<ContactFx::FParticle>& GetAlphaParticles() const { return Alpha; }
	/** Kills everything (tests). */
	void Clear();

private:
	struct FCasing
	{
		FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;
		FQuat Rot = FQuat::Identity;
		FVector Spin = FVector::ZeroVector;   // rad/s
		float Age = 0.f, RestFor = 0.f;
		float LengthCm = 4.f, DiameterCm = 1.f;
		ContactFx::ECasing Kind = ContactFx::ECasing::Rifle;
		bool bAlive = false, bAtRest = false;
	};

	void EnsureRendering();
	void Simulate(TArray<ContactFx::FParticle>& Pool, int32& Live, float Dt, const FVector& Wind);
	void Draw(TArray<ContactFx::FParticle>& Pool, class UInstancedStaticMeshComponent* Comp, const FVector& Camera, bool bAdditive);
	void StepCasings(float Dt);
	void DrawCasings();
	void StepTracers(float Dt, const FVector& Camera);
	UStaticMesh* LoadCasingMesh(ContactFx::ECasing Kind) const;
	ContactFx::FParticle& Take(TArray<ContactFx::FParticle>& Pool, int32& Cursor);

	TArray<ContactFx::FParticle> Alpha, Additive;
	TArray<FCasing> Casings;
	TArray<ContactFx::FTracer> Tracers;
	int32 TracerCursor = 0;
	bool bTracersDrawnLast = false;
	int32 AlphaCursor = 0, AdditiveCursor = 0, CasingCursor = 0;
	int32 AlphaLive = 0, AdditiveLive = 0;
	bool bRenderingReady = false;
	bool bAnyDrawnLast = false;
	bool bCasingRifleImported = false, bCasingPistolImported = false, bCasingShotgunImported = false;
	FRandomStream Random{ 1234 };

	UPROPERTY() TObjectPtr<AActor> Holder;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> AlphaComp;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> AdditiveComp;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> TracerComp;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> CasingRifleComp;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> CasingPistolComp;
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> CasingShotgunComp;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> AlphaMaterial;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> AdditiveMaterial;
};
