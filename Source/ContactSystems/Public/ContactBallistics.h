// CONTACT - ContactSystems: external ballistics and a firearm.
//
// Bullets are simulated in flight (gravity, G1 drag by Mach number, air density, wind), traced segment by segment through the world,
// and may be stopped, deflected or pass through materials. Hits convert the energy actually delivered into wounds
// (UContactMedicalComponent). Numbers are approximations of published small-arms data, not a validated ballistic solver.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ContactTypes.h"
#include "ContactBallistics.generated.h"

struct FContactAtmosphere
{
	float TemperatureC = 15.f;
	float PressureHPa = 1013.25f;
	float AltitudeM = 0.f;
	FVector WindMS = FVector::ZeroVector;      // velocity of the air, UE axes, metres per second

	float AirDensity() const;                   // kg/m^3 (dry air, ideal gas)
	float SpeedOfSound() const;                 // m/s
};

struct CONTACTSYSTEMS_API FContactAmmo
{
	FName Name = TEXT("5.56x45 M855");
	float MuzzleVelocityMS = 915.f;
	float MassGrams = 4.02f;
	float BallisticCoefficientG1 = 0.151f;     // lb/in^2
	float DiameterMM = 5.7f;

	float MassKg() const { return MassGrams * 0.001f; }
	float MuzzleEnergyJ() const { return 0.5f * MassKg() * MuzzleVelocityMS * MuzzleVelocityMS; }

	static FContactAmmo M855_556();
	static FContactAmmo M80_762();
	static FContactAmmo FMJ_9mm();
	/** 12 gauge 00 buckshot: one pellet (a shot is several of them). */
	static FContactAmmo Buck_12ga();
	/** PG-7V style warhead: slow, heavy, detonates on impact (see TryFire). */
	static FContactAmmo PG7V_85();
	/** 40x46 mm low-velocity high-explosive grenade: slow enough to watch, so it has to be lobbed. */
	static FContactAmmo HE_40mm();
};

struct FContactBulletState
{
	FVector PositionM = FVector::ZeroVector;
	FVector VelocityMS = FVector::ZeroVector;
	float TimeS = 0.f;
};

namespace ContactBallistics
{
	/** G1 drag function, Cd as a function of Mach number. */
	CONTACTSYSTEMS_API float G1Drag(float Mach);

	/** Advance the bullet by Dt seconds (RK2). */
	CONTACTSYSTEMS_API void Step(FContactBulletState& State, const FContactAmmo& Ammo, const FContactAtmosphere& Air, float Dt);

	struct FTrajectoryPoint { float RangeM; float TimeS; float SpeedMS; float DropM; float DriftM; float EnergyJ; };
	/** Fire along +X from the origin with the barrel elevated by ElevationDeg; sample the trajectory at the given ranges. */
	CONTACTSYSTEMS_API TArray<FTrajectoryPoint> Trajectory(const FContactAmmo& Ammo, const FContactAtmosphere& Air, float ElevationDeg, const TArray<float>& RangesM);

	/** Elevation (degrees) that puts the bullet back on the line of sight at ZeroRangeM, with the sight Height cm above the bore. */
	CONTACTSYSTEMS_API float ZeroElevationDeg(const FContactAmmo& Ammo, const FContactAtmosphere& Air, float ZeroRangeM, float SightHeightM = 0.04f, float MaxElevationDeg = 3.f);

	/** How much of this material the bullet can defeat (mm), at muzzle energy for 5.56. */
	CONTACTSYSTEMS_API float PenetrationLimitMm(EContactSurface Surface);
}

/** What happened to one shot. */
struct FContactShotHit
{
	TWeakObjectPtr<AActor> Actor;
	FVector Location = FVector::ZeroVector;
	FVector Normal = FVector::UpVector;
	float EnergyAtImpactJ = 0.f;
	float SpeedMS = 0.f;
	EContactSurface Surface = EContactSurface::Default;
	bool bPenetrated = false;
	bool bRicochet = false;
	bool bStopped = false;
};

struct FContactShotResult
{
	TArray<FContactShotHit> Hits;
	float TimeOfFlightS = 0.f;
	float RangeCm = 0.f;
	FVector EndLocation = FVector::ZeroVector;
	bool bHitPerson = false;      // a round of this shot landed on a person (a soldier or a test dummy)
	float PersonEnergyJ = 0.f;    // the most energy delivered to one person
};

/** The weapons a soldier can carry. Each has its own model, ammunition, handling and sound (see ContactWeapons). */
enum class EContactWeapon : uint8
{
	Carbine, Marksman, Pistol, Shotgun, Rpg,
	// Mega Weapon Pack rifles (CC0) — each has its own imported mesh
	ShortCarbine, StandardRifle, LongBarrelRifle, BullpupRifle, PistonCarbine,
	WoodStockRifle, FoldingStockRifle, BattleRifle, BullpupBattleRifle, SuppressedRifle,
	MarksmanRifleAlt, TankerCarbine, CarryHandleRifle, HeavyTriRailCarbine, SemiAutoMarksman,
	BattleMarksman, BullpupMarksman, WoodBoltSniper, ChassisBoltSniper, FoldingChassisSniper,
	HeavyBarrelSniper, SuppressedBoltSniper, AntiMaterielRifle, LeverActionRifle,
	// Mega Weapon Pack pistols / revolvers (CC0)
	CompactPistol, ServicePistolAlt, LongSlidePistol, SubcompactPistol, MachinePistol,
	TargetPistol, ServiceRevolver, MagnumRevolver, SnubRevolver, SingleActionRevolver,
	BreakTopRevolver, FlarePistol,
	GrenadeLauncher,
	Count
};

struct FContactWeaponSpec
{
	FName Name = TEXT("Rifle 5.56");
	FContactAmmo Ammo;
	float RoundsPerMinute = 800.f;
	int32 MagazineSize = 30;
	float ReloadSeconds = 2.0f;                // the reload clip is laid out for 2 s (magazine out about 0.2 s in, home about 1.1 s in)
	float SpreadMOA = 3.f;                     // hip-fire grouping of the weapon itself
	float RecoilPitchDeg = 0.45f;
	float RecoilYawDeg = 0.18f;
	float MuzzleHeightCm = 0.f;                // origin offset from the camera, applied by the caller
	int32 MaxRangeM = 800;
	// ---- what distinguishes one weapon from another ----
	EContactWeapon Kind = EContactWeapon::Carbine;
	bool bAutomatic = true;                    // false: one round per pull of the trigger
	int32 Pellets = 1;                         // a shotgun throws several projectiles per shot
	float PelletSpreadDeg = 0.f;               // half-angle of the cone the pellets are spread in (on top of SpreadMOA)
	float ShellReloadSeconds = 0.f;            // > 0: loaded one round at a time (the reload takes this long per round) instead of by magazine
	float DrawSeconds = 0.6f;                  // time to bring it up after switching to it
	int32 TracerEvery = 0;                     // one round in this many is a tracer (0: none are loaded)
	float BlastJoules = 0.f;                   // > 0: the round detonates where it lands
	float ArmDistanceM = 0.f;                  // > 0: it bursts on the first thing it touches, but only once it has flown this far
	int32 DefaultZeroM = 0;                    // what the sights are set to when it is handed out (0: the shot leaves along the line of sight)
};

namespace ContactWeapons
{
	CONTACTSYSTEMS_API FContactWeaponSpec SpecFor(EContactWeapon Kind);
	/** Imported model slug (Content/Models, Docs/ASSETS.md). */
	CONTACTSYSTEMS_API const TCHAR* ModelSlug(EContactWeapon Kind);
	CONTACTSYSTEMS_API const TCHAR* DisplayName(EContactWeapon Kind);
	/** Both hands are on a long gun; a sidearm is held in one hand with the other steadying it. */
	CONTACTSYSTEMS_API bool IsSidearm(EContactWeapon Kind);
	/** Any long gun that uses the rifle visual slot (carbines, battle rifles, snipers, …). */
	CONTACTSYSTEMS_API bool IsRifleFamily(EContactWeapon Kind);
	CONTACTSYSTEMS_API EContactWeapon Sanitise(int32 Kind);
	/** The guns whose model has a bipod under the barrel. Written down here because a dedicated server draws no models. */
	CONTACTSYSTEMS_API bool HasBipod(EContactWeapon Kind);
	/** The ranges this weapon's sights can be set to, metres, nearest first. 0 = no correction. */
	CONTACTSYSTEMS_API TArray<int32> ZeroSteps(const FContactWeaponSpec& Spec);
	/** How far above the line of sight a shot leaves with the sights set to ZeroM (degrees; worked out once per weapon and setting). */
	CONTACTSYSTEMS_API float ZeroElevation(const FContactWeaponSpec& Spec, int32 ZeroM);
}

UCLASS(ClassGroup = "Contact")
class CONTACTSYSTEMS_API UContactWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UContactWeaponComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	FContactWeaponSpec Spec;
	FContactAtmosphere Atmosphere;

	/** Simulate one bullet through the world (authority only has an effect on health). Pure with respect to weapon state. */
	FContactShotResult SimulateBullet(const FVector& OriginCm, const FVector& DirectionNormal, bool bApplyDamage, const AActor* IgnoreActor) const;

	/** Authority: fire if the weapon is ready. Returns true if a round was fired. */
	bool TryFire(const FVector& OriginCm, const FVector& AimDirection, double NowSeconds);
	void StartReload(double NowSeconds);

	// ---- what is carried and what is in the hands ----
	/** Which weapons this person carries (a bit per EContactWeapon) and how much ammunition each has. Authority: sets them all, with the first carried weapon in hand. */
	struct FKitEntry { EContactWeapon Kind = EContactWeapon::Carbine; int32 Magazines = 6; };
	void SetCarried(const TArray<FKitEntry>& Entries);
	bool Carries(EContactWeapon Kind) const { return (RepCarried & (1ull << static_cast<int32>(Kind))) != 0; }
	EContactWeapon GetActiveKind() const { return ContactWeapons::Sanitise(RepActive); }
	/** Takes a carried weapon in hand (authority applies it at once, a client asks the server). Returns false if it is not carried or already in hand. */
	bool SelectWeapon(EContactWeapon Kind, double NowSeconds);
	/** The next carried weapon after the one in hand. */
	EContactWeapon NextCarried() const;
	bool IsDrawing(double NowSeconds) const { return NowSeconds < DrawEndsAt; }
	/** Let go of the trigger (a semi-automatic weapon needs a fresh pull for every round). */
	void ReleaseTrigger() { bTriggerLatched = false; }
	UFUNCTION(Server, Reliable) void ServerSelectWeapon(uint8 Kind);
	int32 GetRoundsFor(EContactWeapon Kind) const;
	int32 GetReserveFor(EContactWeapon Kind) const;
	/** Authority / owner: put rounds into that weapon's spare (or the one in hand). Used when taking ammo from a vehicle or a crate. */
	void SetReserveFor(EContactWeapon Kind, int32 Rounds);

	// ---- the sights ----
	/** The range the sights of the weapon in hand are set to, metres (0 = no correction). Owner and server only. */
	int32 GetZeroM() const { return RepZeroM; }
	/** Turns the sights one setting up (+1) or down (-1) and tells the shooter the new one. */
	void StepZero(int32 Direction);
	UFUNCTION(Server, Reliable) void ServerStepZero(int8 Direction);

	int32 GetRoundsInMagazine() const { return RoundsInMag; }
	int32 GetReserveRounds() const { return Reserve; }
	bool IsReloading(double NowSeconds) const { return NowSeconds < ReloadEndsAt; }
	int32 GetShotsFired() const { return ShotsFired; }
	const FContactShotResult& GetLastShot() const { return LastShot; }
	void SetAmmoCount(int32 InMag, int32 InReserve) { RoundsInMag = InMag; Reserve = InReserve; }
	void SetRandomSeed(int32 Seed) { Random.Initialize(Seed); }

	UFUNCTION(Server, Reliable, WithValidation) void ServerRequestFire(FVector_NetQuantizeNormal AimDirection);
	UFUNCTION(Server, Reliable) void ServerRequestReload();
	/** Everyone hears and sees the shot: muzzle blast at the barrel, the supersonic crack along the bullet path, the impact. */
	UFUNCTION(NetMulticast, Unreliable) void MulticastShot(FVector_NetQuantize Muzzle, FVector_NetQuantize End, uint8 SurfaceId, bool bHit, uint16 FlightMs, bool bTracer);
	/** Only the shooter: one of the rounds just landed on a person (the hit marker). bHeavy = a lot of energy was delivered. */
	UFUNCTION(Client, Unreliable) void ClientHitConfirm(bool bHeavy);

	/** Everyone sees and hears the reload: the sound, and the animation of the magazine coming out and a fresh one going in (Seconds long). */
	UFUNCTION(NetMulticast, Reliable) void MulticastReload(FVector_NetQuantize Where, float Seconds, bool bFromEmpty);

	/** Ask to fire from the camera of the owning character (client or authority). */
	void PullTrigger();

private:
	FRandomStream Random;
	// Known only to the owner (and the server): other players cannot see how many rounds you have left.
	UPROPERTY(Replicated) int32 RoundsInMag = 30;
	UPROPERTY(Replicated) int32 Reserve = 150;
	/** The weapon in the hands and the set that is carried: everybody sees these (they decide which model is drawn and how it sounds). */
	UPROPERTY(ReplicatedUsing = OnRep_Active) uint8 RepActive = 0;
	UPROPERTY(Replicated) uint64 RepCarried = 1;
	UFUNCTION() void OnRep_Active();
	void LoadSpecFor(EContactWeapon Kind);
	/** Ammunition of the weapons that are not in hand (the one in hand lives in RoundsInMag / Reserve). */
	int32 StoredMag[static_cast<int32>(EContactWeapon::Count)] = {};
	int32 StoredReserve[static_cast<int32>(EContactWeapon::Count)] = {};
	int32 StoredZero[static_cast<int32>(EContactWeapon::Count)] = {};
	UPROPERTY(Replicated) int32 RepZeroM = 0;
	double DrawEndsAt = 0.0;
	bool bTriggerLatched = false;
	int32 ShotsFired = 0;
	double NextShotAt = 0.0;
	double ReloadEndsAt = 0.0;
	double NextDryClickAt = 0.0;
	FContactShotResult LastShot;
};
