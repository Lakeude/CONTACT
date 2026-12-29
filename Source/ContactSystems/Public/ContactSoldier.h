// CONTACT - ContactSystems: the full soldier: body + medical + weapon + radio + loadout + the rifle model.

#pragma once

#include "CoreMinimal.h"
#include "ContactCharacter.h"
#include "ContactMedical.h"
#include "ContactBallistics.h"
#include "ContactRadio.h"
#include "ContactModels.h"
#include "ContactFactions.h"
#include "ContactWeaponAnim.h"
#include "ContactRoles.h"
#include "ContactHandling.h"
#include "ContactGrenade.h"
#include "ContactWeaponContact.h"
#include "ContactSoldier.generated.h"

class UProceduralMeshComponent;
class UTextRenderComponent;

UCLASS()
class CONTACTSYSTEMS_API AContactSoldier : public AContactCharacter
{
	GENERATED_BODY()

public:
	AContactSoldier(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UContactMedicalComponent> Medical;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UContactWeaponComponent> Weapon;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UContactRadioComponent> Radio;
	/** The rifle, built from code (ContactModels::BuildRifle). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UProceduralMeshComponent> RifleMesh;
	/** RPG-7 stand-in (ContactModels::BuildRpg) when no imported launcher is configured. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UProceduralMeshComponent> RpgMesh;

	/** The 40 mm grenade launcher (ContactModels::BuildGrenadeLauncher): there is no imported model of one. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<UProceduralMeshComponent> LauncherMesh;

	/** Anchor for the imported rifle model (assault-rifle, CC0). Moved to the held-item transform every tick. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<USceneComponent> RifleAnchor;
	/** Anchors of the other weapon models (pistol, shotgun, RPG), moved to the held-item transform while that weapon is in hand. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<USceneComponent> PistolAnchor;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<USceneComponent> ShotgunAnchor;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<USceneComponent> RpgAnchor;
	const FContactModelInstance& GetRifleModel() const { return RifleModel; }
	/** The model of the weapon in the hands (the rifle's for the carbine and the marksman rifle). */
	const FContactModelInstance& GetHeldModel() const { return Visuals[ShownVisual].Model; }
	EContactWeapon GetShownWeapon() const { return ShownKind; }
	/** True when the imported rifle replaced the procedural stand-in. */
	bool UsesImportedRifle() const { return RifleModel.Meshes.Num() > 0; }
	/** The sight the shooter looks through, in the held weapon's own frame (the imported model's "sight" marker, else the procedural red dot). */
	FVector GetOpticLocal() const { return OpticLocal; }
	/** Shows the model of this weapon and hides the others (normally driven from the weapon component; public for tests). */
	void ShowWeapon(EContactWeapon Kind);

	/** Worn equipment (helmet, plate carrier, pack, belt, knee pads): built from code and attached to the skeleton's bones by DressBody. */
	const TArray<TObjectPtr<UProceduralMeshComponent>>& GetWornGear() const { return WornGear; }
	/** Builds and attaches the worn gear. Safe to call twice (the second call does nothing); not run on a dedicated server. */
	void DressBody();
	/** The same kit on any mannequin (the TEST map's dummies wear it too). Owner owns the components. */
	static void DressSkeleton(AActor* Owner, USkeletalMeshComponent* Body, TArray<TObjectPtr<UProceduralMeshComponent>>& Gear, TArray<TObjectPtr<UProceduralMeshComponent>>& Flag);
	static void ApplyFactionKit(const FContactFaction& F, const TArray<TObjectPtr<UProceduralMeshComponent>>& Gear, const TArray<TObjectPtr<UProceduralMeshComponent>>& Flag);
	/** Puts the privacy FaceMarker on the *visible* face (soldier Head bone), not the invisible mannequin head — call every tick while a body is bound. */
	static void SyncFaceMarker(UStaticMeshComponent* Marker, class UContactSoldierBodyComponent* Body, AActor* Owner);

	/** Standard rifleman kit (mass and armour) is applied at BeginPlay unless this is false. */
	UPROPERTY(EditAnywhere, Category = "Contact") bool bApplyStandardLoadout = true;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Called by the weapon when a round leaves the barrel (all machines): recoil animation, muzzle effects. */
	void NotifyShotFired();
	/** On every machine that shows the shot: the muzzle flash and gas, and the spent case thrown out of the weapon (the shotgun's on its pump stroke). */
	void PlayShotEffects();
	/** Called on every machine when the weapon starts a reload (the server's decision): plays the reload clip. */
	void NotifyReloadStarted(float Seconds, bool bFromEmpty);
	bool IsReloadAnimating() const { return ReloadPlayer.IsPlaying(); }
	/** 0..1 through the reload clip (0 when none is playing). */
	float GetReloadPhase() const { return ReloadPlayer.IsPlaying() ? ReloadPlayer.Phase() : 0.f; }
	/** 0..1 through the inspect clip (0 when none is playing). */
	float GetInspectPhase() const { return InspectPlayer.IsPlaying() ? InspectPlayer.Phase() : 0.f; }
	/** 0..1: how far into the run-with-the-rifle-held-low pose this soldier is (sprinting). */
	float GetSprintPose() const { return SprintAlpha; }

	/** The rifle, its magazine and what the hands are doing, for the current pose (world space). */
	struct FHandsFrame
	{
		FTransform Rifle;
		FTransform Magazine;        // the magazine's centre; it leaves the rifle when it is drawn or held
		bool bMagazineVisible = true;
		float BoltBack = 0.f;       // 0..1 from the clips
		float LeftOnMagazine = 0.f; // 0..1: the left hand has left the foregrip for the magazine
		float Read = 0.f;           // 0..1: the writing on the magazine faces the lens
		float MagazineDrawnCm = 0.f;
		float MagazineFree = 0.f;
		FTransform FreeRifle;       // where the rifle would be with nothing in its way
		FContactGunHolder Holder;
	};
	FHandsFrame ComputeHands() const;
	/** World transform of the rifle for the current pose. */
	FTransform ComputeRifleTransform() const;
	/** Where the rifle goes when the sights are up: the optic on the chest camera's axis, an eye relief in front of the lens. Identity without a chest camera. */
	FTransform ComputeAdsRifleTransform() const;
	/** World transform of the magazine's centre for the current pose (it is out of the rifle during an inspection and a reload). */
	FTransform ComputeMagazineTransform() const { return ComputeHands().Magazine; }
	/** The rifle's pitch for a raw control/replicated pitch (0..360 wraps): 350 is 10 degrees DOWN, not up. */
	static float RiflePitchFromRaw(float RawPitchDeg);
	FVector GetMuzzleLocation() const;

	// ---- the weapon against the world (ContactWeaponContact.h) ----
	const FContactWeaponContact& GetWeaponContact() const { return Contact; }
	/** The outline of the weapon in hand that is swept against the world. */
	const FContactGunShape& GetGunShape() const { return Visuals[ShownVisual].Shape; }
	/** Something is holding the barrel too far off the line of aim for a shot to go there. */
	bool IsWeaponObstructed() const;
	/** The aim, turned as far as whatever the barrel is leaning on has turned it. */
	FVector TurnShotWithBarrel(const FVector& Aim) const;
	/** Aiming is held, but there is no room to bring the sights up here. They come up by themselves once there is. */
	bool AreSightsBlocked() const { return bSightsBlocked; }
	/** Beyond this the weapon is not pointing at what the shooter is looking at. */
	static constexpr float MaxShotTurnDeg = 15.f;
	float GetRecoilKick() const { return Kick; }

	/** Hauling or dragging a casualty (also does the pickup and drop). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<class UContactCarryComponent> Carry;

	// ---- incapacitation ----
	/** Out cold, dead, or thrown about (see GoLimp): no walking, firing, climbing or carrying. */
	virtual bool IsIncapacitated() const override;
	/** Thrown or knocked down and still limp (a ragdoll that the player cannot move). */
	bool IsLimp() const;
	/**
	 * Authority. Throws the body limp for Seconds: a ragdoll in the hands of the physics engine, whether it is conscious or not (a crash, a blast).
	 * LaunchVelocity (cm/s) is given to the capsule so the body flies where the server says; the ragdoll is leashed to the capsule.
	 */
	void GoLimp(float Seconds, const FVector& LaunchVelocity);
	/** How long somebody who was shot, but not killed, lies there before getting up. */
	static constexpr float DownSeconds = 1.6f;
	UFUNCTION() void OnRep_Limp();
	UFUNCTION() void OnRep_Pelvis();
	/** Can the hands work a weapon right now (not out cold, not thrown about, not mid-climb, not holding a casualty)? */
	bool CanUseWeapon() const;
	/** True while the third-person body on this machine is a ragdoll that was made because of unconsciousness or a throw (not death). */
	bool IsTemporarilyRagdoll() const { return bTempRagdoll; }

	// ---- role (kit) ----
	/** Authority: sets the role (replicated: every machine then applies its mass and armour). The weapons are handed out by ContactRoles::Apply. */
	void SetRole(EContactRole NewRole);
	EContactRole GetRole() const { return static_cast<EContactRole>(FMath::Clamp<int32>(RoleIndex, 0, static_cast<int32>(EContactRole::Count) - 1)); }
	UFUNCTION() void OnRep_Role();

	// ---- faction (country) ----
	/** Which country this soldier fights for (index into ContactFactions). Set by the server from the player's choice. */
	void SetFaction(int32 Index);
	int32 GetFactionIndex() const { return ContactFactions::Sanitise(FactionIndex); }
	const FContactFaction& GetFaction() const { return ContactFactions::Get(FactionIndex); }
	/** Tints the cloth and gear and sets the flag patch on the plate carrier. Cosmetic; not run on a dedicated server. */
	void ApplyFaction();
	const TArray<TObjectPtr<UProceduralMeshComponent>>& GetFlagStripes() const { return FlagStripes; }

	// ---- inspecting the weapon ----
	// There is no ammunition counter on the screen. To know how many rounds are left you bring the rifle up and look at the magazine.
	/** Starts a check of the magazine (cancelled by firing, aiming, sprinting or reloading). */
	void StartInspect();
	void CancelInspect();
	bool IsInspecting() const { return bInspecting; }
	/** 0 = nothing happening, 1 = the inspection clip fully in charge of the rifle (the magazine is out and in front of the lens). */
	float GetInspectAlpha() const { return InspectPlayer.Weight(); }
	/** What the soldier reads off the magazine; empty unless an inspection is in progress and the magazine is in front of the lens. */
	FString GetInspectReadout() const;
	/** True while the magazine has been drawn out and held up to the lens far enough for the writing on it to be read. */
	bool CanReadMagazine() const { return bInspecting && Weapon && HandsRead >= 0.95f; }
	/** The two lines printed on the side of the magazine (rounds in it, spare magazines); empty when it cannot be read. Rounds first. */
	bool GetMagazineLabels(FString& OutRounds, FString& OutSpare) const;
	/** The text components drawn on the magazine (owner-only, hidden unless the magazine can be read). */
	UTextRenderComponent* GetMagazineRoundsLabel() const { return MagRoundsLabel; }
	UTextRenderComponent* GetMagazineSpareLabel() const { return MagSpareLabel; }
	/** Where the centre of the magazine sits when it is in the rifle, in the rifle's own frame. */
	FVector GetMagazineCentreLocal() const { return MagCentreLocal; }
	/** The lens-side of the aim: aiming braces the weapon, so the picture calms and the chest follows the head exactly. */
	virtual float GetAimBrace() const override { return AimAlpha; }
	/** The inspection clip's length (seconds): the magazine is drawn out, turned over in front of the lens, and put back. */
	static constexpr float InspectSeconds = 3.0f;
	/** Aim down the sights: the rifle comes up into the chest camera's view, fire is tighter, you move slower. Owner calls this; it is replicated. */
	void SetAiming(bool bWantAim);
	bool IsAiming() const { return bAiming; }
	/** 0 = rifle at the hip, 1 = shouldered and sighted (smoothed). */
	float GetAimAlpha() const { return AimAlpha; }
	/** How much wider than the weapon's rated grouping a shot lands right now (hip fire and moving are worse). */
	float GetSpreadMultiplier() const;

	// ---- the bipod ----
	/** Owner: put the bipod of the weapon in hand down, or fold it up again. The server decides whether there is anything to rest it on. */
	void ToggleBipod();
	bool IsBipodDown() const { return bBipodDown; }
	/** 0 folded .. 1 down and taking the weight (smoothed; what the legs and the steadiness follow). */
	float GetBipodAlpha() const { return BipodAlpha; }
	/** Could it be put down right now? OutWhy says what is wrong when it could not. */
	bool CanRestBipod(FString* OutWhy = nullptr) const;
	/** Multiplies the kick of the view: a gun standing on its own legs hardly climbs. */
	float GetBipodRecoilScale() const { return FMath::Lerp(1.f, 0.35f, BipodAlpha); }
	/** Turning farther than this from where the bipod was set down picks it up. */
	static constexpr float BipodArcDeg = 50.f;
	UFUNCTION(Server, Reliable) void ServerToggleBipod();

	// ---- panic and being shot at ----
	/** 0..1: panic from firing and from rounds coming at this soldier. Fades over a few seconds. */
	float GetPanic() const { return Panic; }
	void AddPanic(float Amount);
	/** Half-angle in degrees that panic adds to where a round goes, so a panicked shooter sprays. */
	float GetPanicSpreadDeg() const;
	/** A round passed close by or struck this soldier: panic, a flinch of the view, and a startled little hop. */
	void NotifyUnderFire(float Strength, bool bStruck);
	void UpdatePanic(float DeltaSeconds);
	UFUNCTION(Server, Reliable) void ServerSetAiming(bool bWantAim);

	// ---- grenades ----
	/** Frag / smoke / flash counts left on this soldier (authority + owner). */
	int32 GetGrenadeCount(EContactGrenadeKind Kind) const;
	EContactGrenadeKind GetSelectedGrenade() const { return static_cast<EContactGrenadeKind>(SelectedGrenade); }
	/** Owner: cycle Frag → Smoke → Flash (skips empty). */
	void CycleGrenade();
	/** Owner: throw the selected grenade (server-authoritative). */
	void ThrowGrenade();
	UFUNCTION(Server, Reliable) void ServerThrowGrenade(uint8 KindQ, FVector_NetQuantize Start, FVector_NetQuantize Velocity);
	UFUNCTION(Server, Reliable) void ServerCycleGrenade();
	/** Authority: give starting throwable counts (from role kit). */
	void GiveGrenades(int32 Frag, int32 Smoke, int32 Flash);

	// ---- leaning and breath ----
	/** Owner: -1 = lean left, +1 = lean right (the controller reads the Q / E keys). The body decides whether the lean is allowed right now. */
	void SetLeanInput(float In) { LeanInput = FMath::Clamp(In, -1.f, 1.f); }
	/** Owner: the hold-breath key is down. Only steadies a shouldered weapon, and only for a few seconds. */
	void SetHoldBreath(bool bHold);
	/** -1..1, smoothed; the camera and the body read it (see FContactBodyMotion::Lean). */
	virtual float GetLeanAmount() const override { return LeanAlpha; }
	/** How far the eye and the muzzle have moved sideways (cm, + right): shots start from here, so a lean is a real peek. */
	float GetLeanOffsetCm() const { return LeanAlpha * ContactHandling::LeanLateralCm; }
	const ContactHandling::FBreath& GetBreath() const { return Breath; }
	/** Server to the owner: a line of text on their screen (why something was refused). Runs directly on a listen/standalone host. */
	UFUNCTION(Client, Reliable) void ClientNotice(const FString& Text);
	UFUNCTION(Server, Unreliable) void ServerSetLean(int8 Q);
	UFUNCTION(Server, Reliable) void ServerSetHoldBreath(bool bHold);

	// ---- riding in a vehicle ----
	/** The vehicle this soldier sits in (set by the vehicle; replicated), or null on foot. */
	class AContactVehicle* GetVehicle() const { return RepVehicle; }
	void SetVehicle(class AContactVehicle* V) { RepVehicle = V; }
	/** Medics and the Treat key: begin / stop treating the nearest casualty (or yourself). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<class UContactTreatComponent> Treat;
	/** Field building: take Build/Ammo from vehicles (F menu), place pieces with T. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Contact") TObjectPtr<class UContactBuildComponent> Build;

	UFUNCTION() void OnRep_Faction();
	UFUNCTION() void OnRep_Inspecting();
	UFUNCTION(Server, Reliable) void ServerSetInspecting(bool bOn);

private:
	struct FWeaponVisual;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> WornGear;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> FlagStripes;
	UPROPERTY(ReplicatedUsing = OnRep_Faction) uint8 FactionIndex = 0;
	UPROPERTY(ReplicatedUsing = OnRep_Role) uint8 RoleIndex = 0;
	UPROPERTY(ReplicatedUsing = OnRep_Limp) uint8 RepLimpSerial = 0;
	UPROPERTY(Replicated) uint8 RepLimpTenths = 0;
	/** Soft-shared death / limp pelvis so remote corpses do not drift forever apart (pose itself stays local Chaos). */
	UPROPERTY(ReplicatedUsing = OnRep_Pelvis) FVector_NetQuantize RepPelvis = FVector::ZeroVector;
	UPROPERTY(Replicated) uint8 FragCount = 2;
	UPROPERTY(Replicated) uint8 SmokeCount = 1;
	UPROPERTY(Replicated) uint8 FlashCount = 1;
	UPROPERTY(Replicated) uint8 SelectedGrenade = 0;
	double LimpUntil = -1.0;
	uint8 SeenLimpSerial = 0;
	bool bTempRagdoll = false;
	bool bStaggerFall = false;                 // this time he went down losing his balance
	FTransform RifleInHand = FTransform::Identity, LimpRifle = FTransform::Identity;
	float LimpRifleAlpha = 0.f;
	float PelvisRepClock = 0.f;
	uint8 SeenHitSerial = 0;
	bool bHitSerialInit = false;
	void UpdateRagdollState(bool bAlive);
	void UpdateHitReaction(float DeltaSeconds);
	bool bInspecting = false;
	/** What the owner is doing, for everybody else's copy of this soldier (so they see the magazine come out). */
	UPROPERTY(ReplicatedUsing = OnRep_Inspecting) bool bRepInspecting = false;
	void BeginInspectLocal();
	ContactWeaponAnim::FClipPlayer InspectPlayer;
	ContactWeaponAnim::FClipPlayer ReloadPlayer;
	float SprintAlpha = 0.f;            // rifle carried low while sprinting
	FVector SwayOffset = FVector::ZeroVector;   // the rifle lags a little behind a quick turn of the view
	/** Muzzle lag, in degrees (X = pitch, Y = yaw): the barrel tip swings a little behind turns and movement, pivoting about the firing hand. */
	FVector2D TipSwayDeg = FVector2D::ZeroVector;
	FVector2D TipSwayVel = FVector2D::ZeroVector;
	float PrevViewYaw = 0.f, PrevViewPitch = 0.f;
	bool bHavePrevView = false;
	float HandsRead = 0.f;
	float RadioHandAlpha = 0.f;         // the left hand goes to the shoulder while the radio is keyed
	bool bRifleShown = true, bMagShown = true;
	ContactWeaponAnim::EClip FreezeClip = ContactWeaponAnim::EClip::None;   // development: -ContactAnimFreeze=inspect:0.5 holds a clip at a phase for a screenshot
	float FreezePhase = 0.f;
	bool bFreezeSprint = false;
	USceneComponent* MagGeoPivot = nullptr;   // the imported rifle's magazine mesh pivot (moved about its centre)
	FVector MagPivotRel = FVector::ZeroVector;
	FVector MagGeoRestRel = FVector::ZeroVector;
	UPROPERTY(Replicated) bool bAiming = false;
	UPROPERTY(Replicated) bool bBipodDown = false;
	float BipodAlpha = 0.f;
	float BipodYaw = 0.f, BipodStance = 0.f;     // where it was set down (server)
	FVector BipodAt = FVector::ZeroVector;
	TWeakObjectPtr<USceneComponent> BipodLegs;   // the hinge of the held model's bipod
	FRotator BipodFolded = FRotator::ZeroRotator, BipodStanding = FRotator::ZeroRotator;
	FString BipodSlug;
	void UpdateBipod(float DeltaSeconds);
	void PoseBipodLegs();
	float AimAlpha = 0.f;
	float AimMoveAlpha = 0.f;           // the same without regard to walls: walking speed depends on it, and the server does not know whose sights are blocked
	FContactWeaponContact Contact;
	FQuat ContactTurn = FQuat::Identity;
	float ContactTurnDeg = 0.f, ContactYaw = 0.f;
	bool bContactOut = false, bSightsBlocked = false;
	float ContactWait = 0.f;   // since the last solve: somebody far away is not solved every frame
	float SightsCheckIn = 0.f, VehicleCheckIn = 0.f;
	void MeasureGunShape(FWeaponVisual& V, const FString& Slug) const;
	void UpdateSights(float DeltaSeconds);
	void UpdateWeaponContact(bool bGunOut, float DeltaSeconds);
	/** The gun is swept for one owner only: this soldier and whatever hangs on it never count as an obstacle. */
	FCollisionQueryParams ContactParams() const;
	float LeanInput = 0.f, LeanAlpha = 0.f;
	int8 LastSentLeanQ = 0;
	UPROPERTY(Replicated) int8 RepLeanQ = 0;                  // everybody else's copy of the lean, in hundredths
	bool bWantHoldBreath = false;
	ContactHandling::FBreath Breath;
	UPROPERTY(Replicated) TObjectPtr<class AContactVehicle> RepVehicle;
	float BreathPhase = 0.f;
	bool bCouldSprint = true;       // to hear the moment the legs give out (the winded gasp)
	double LastBreathSoundAt = -10.0;
	float PrevWaterDepthCm = 0.f;
	double LastWaterSplashAt = -10.0;
	float Kick = 0.f;
	float Panic = 0.f;
	float PanicTime = 0.f;
	float PanicViewPitch = 0.f;
	float PanicViewYaw = 0.f;
	float PanicWanderPitch = 0.f;
	float PanicWanderYaw = 0.f;
	float PanicWanderTargetPitch = 0.f;
	float PanicWanderTargetYaw = 0.f;
	float PanicWanderClock = 0.f;
	float FlinchPitch = 0.f;
	float FlinchYaw = 0.f;
	float FlinchPitchVel = 0.f;
	float FlinchYawVel = 0.f;
	float HopCooldown = 0.f;
	/** Recoil movement of the weapon itself: pushed back into the shoulder, muzzle rising, with a little roll. Springs back after each shot. */
	float WeaponRecoilBack = 0.f;
	float WeaponRecoilBackVel = 0.f;
	float WeaponRecoilPitch = 0.f;
	float WeaponRecoilPitchVel = 0.f;
	float WeaponRecoilYaw = 0.f;
	float WeaponRecoilYawVel = 0.f;
	float WeaponRecoilRoll = 0.f;
	float WeaponRecoilRollVel = 0.f;
	float WeaponRecoilSide = 0.f;
	float WeaponRecoilSideVel = 0.f;
	void UpdateWeaponRecoil(float DeltaSeconds);
	FContactModelInstance RifleModel;
	UPROPERTY() TObjectPtr<UTextRenderComponent> MagRoundsLabel;
	UPROPERTY() TObjectPtr<UTextRenderComponent> MagSpareLabel;
	FVector MagCentreLocal = FVector(6.f, 0.f, -9.f);   // centre of the magazine in the rifle's own frame (cm)
	FVector MagRoundsRel = FVector(0.f, 3.1f, 1.f);     // where the writing sits, relative to the magazine's centre (on its right face)
	FVector MagSpareRel = FVector(0.f, 3.1f, -3.f);
	FString ShownRounds, ShownSpare;
	void UpdateMagazineLabels(const FTransform& MagazineWorld);
	FVector BoltRestRelative = FVector::ZeroVector;
	FVector OpticLocal = FVector(3.f, 0.f, 6.9f);
	FVector MuzzleLocal = FVector(55.2f, 0.f, 5.8f);
	FVector EjectLocal = FVector(12.1f, 3.2f, 4.3f);   // the ejection port, from the model's "shell_eject" marker when it has one
	float MuzzleFlash = 0.f;
	UPROPERTY() TObjectPtr<class UPointLightComponent> MuzzleLight;   // lights the soldier's surroundings for the instant of a shot

	// ---- what each weapon looks like in the hands ----
	// The members above (OpticLocal, MuzzleLocal, MagCentreLocal, the magazine and action pivots, the grips) describe the weapon in hand: they are
	// loaded from the profile of the weapon on show whenever it changes. Visuals[0] is the rifle (the carbine, and the marksman rifle which has no model
	// of its own), [1] the pistol, [2] the shotgun, [3] the RPG.
	struct FWeaponVisual
	{
		FContactModelInstance Model;
		USceneComponent* Anchor = nullptr;
		USceneComponent* ActionPivot = nullptr;   // bolt, slide or pump: moves straight back
		FVector ActionRest = FVector::ZeroVector;
		USceneComponent* MagGeo = nullptr;        // the magazine (or the shell) part
		FVector MagPivotRel = FVector::ZeroVector, MagGeoRestRel = FVector::ZeroVector, MagCentre = FVector::ZeroVector, MagRounds = FVector::ZeroVector, MagSpare = FVector::ZeroVector;
		FVector Optic = FVector::ZeroVector, Muzzle = FVector::ZeroVector, RightGrip = FVector::ZeroVector, LeftGrip = FVector::ZeroVector;
		FContactGunShape Shape;
		bool bShapeTried = false;
		bool bHoldTried = false;
		bool bHoldMeasured = false;
		float GuardLeft = 0.f, GuardRight = 0.f, GuardBottom = 0.f, GuardTop = 0.f;
		float GripLeft = 0.f, GripRight = 0.f, GripBack = 0.f, GripFront = 0.f;
		float GripBottom = 0.f, GripTop = 0.f;
		float ForegripBottom = 0.f;
		bool bStockGrip = false;
		bool bVerticalForegrip = false;
		/** Where each hand goes on this weapon, at the hip [0] and in the sights [1], found on its real surface. */
		struct FSeat { FVector RightWrist, RightFinger, RightKnuckle, LeftWrist, LeftFinger, LeftKnuckle; };
		FSeat Seat[2] = {};
		FContactHold Hold;
		FVector HoldLeftAnchor = FVector::ZeroVector;   // where the support grip was when it was measured
		float LeftSlideCm = 0.f;                        // how far behind its marker the support hand holds, on guns longer than the arm
		/** 0 long gun, 1 sidearm, 2 shotgun, 3 launcher. Chooses the support-hand grip style. */
		int32 HoldClass = 0;
		FVector Eject = FVector(8.f, 3.2f, 4.f);   // the ejection port (the model's "shell_eject" marker)
		FVector Hip = FVector::ZeroVector, Ads = FVector::ZeroVector;   // the weapon's place relative to the chest, carried at the hip and shouldered (cm)
		/** How far the mesh extends behind the optic along weapon −X (cm). Drives ADS eye relief so the stock clears the near clip. */
		float StockBehindOpticCm = 36.f;
		/** ADS FOV as a fraction of hip FOV (1 = none). Reflex ~0.85, LPVO ~0.48, sniper ~0.28. */
		float AdsFovScale = 0.85f;
		float LabelScale = 1.f;
		bool bMagHiddenAtRest = false;            // a shell is only in sight while it is in the hand
		bool bValid = false;
	};
	static constexpr int32 VisualCount = 4;
	FWeaponVisual Visuals[4];
	int32 ShownVisual = 0;
	EContactWeapon ShownKind = EContactWeapon::Carbine;
	/** Optic/stock nodes hidden while aiming, rebuilt only when the held model changes. */
	FString AdsOccluderSlug;
	TSet<FName> AdsOccluderNodes;
	int8 AdsCullState = -1;
	/** The scoped rifles are solid models: what the owner sees while aiming is a copy with the way through the scope opened, an eyepiece and a crosshair. */
	struct FScopeCut { TWeakObjectPtr<UStaticMeshComponent> Whole; TWeakObjectPtr<UProceduralMeshComponent> Open; };
	TArray<FScopeCut> ScopeCuts;
	TWeakObjectPtr<UProceduralMeshComponent> ScopeEyepiece;
	void BuildScopeCuts(const FWeaponVisual& V, const FString& Slug);
	bool bProceduralRifle = false;
	FVector ActiveHip = ContactWeaponAnim::HipOffset(), ActiveAds = FVector(42.f, 0.4f, -15.f);
	float StockBehindOpticCm = 36.f;
	float ActionBackSeconds = -1.f;     // seconds since a pump-action gun was fired (the pump is worked after the shot), or < 0
	double ShownAt = -100.0;            // when the weapon on show was brought up
	float DrawLower = 0.f;              // 1 just after taking a weapon out, falling to 0 as it comes up
	static int32 VisualIndexFor(EContactWeapon Kind);
	/** ADS offset that puts Optic on the view axis; EyeX clears StockBehind past the near clip. */
	static FVector AdsOffsetForOptic(const FVector& Optic, float StockBehindCm = 36.f);
	/** Centreline + look-through point (rear of optic mesh), not the pack connector. */
	static FVector SanitizeOpticLocal(FVector Optic, const FVector& Muzzle, const FString& Slug = FString());
	/** Mesh extent behind the optic (cm), from the imported model bounds. */
	static float MeasureStockBehindOptic(const FString& Slug, const FVector& Optic);
	/** Eye relief that keeps the sights and the firing grip in front of the lens, with the stock near the shoulder. */
	static float AdsEyeReliefCm(float StockBehindCm);
	/** Hip→ADS FOV scale from imported optic geometry (iron / reflex / LPVO / sniper). */
	static float AdsFovScaleForSlug(const FString& Slug);
	void MeasureHoldSurfaces(FWeaponVisual& V);
	/** Finds the hand seats and builds the shape the fingers close on, from the weapon's trigger, backstrap and surface. */
	void BuildHold(FWeaponVisual& V, const FString& Slug);
	/** How far ahead of the firing grip the support wrist is, cm: what decides how close a long gun has to be held. */
	float SupportWristAheadCm() const;
	/** How far in front of the lens the arms would like the sight, cm, and how much closer than the carbine the gun is held. */
	float AdsSightAheadCm(float& OutCloser) const;
	void ApplyHoldSeat(const FWeaponVisual& V, const FVector& RightGrip, const FVector& LeftGrip);
	void BuildVisuals();
	void BuildSidearmOrShotgunVisual(int32 Index, const TCHAR* Slug, USceneComponent* Anchor);
	void BuildRpgVisual();
	/** Rebuild the rifle/pistol visual when the selected kind uses a different model slug. */
	void EnsureVisualFor(EContactWeapon Kind);
	FWeaponVisual SnapshotActive() const;
	void LoadActive(const FWeaponVisual& V);
	float ActionBackCm(const FHandsFrame& Frame) const;
	FString LoadedSlug[4];
};
