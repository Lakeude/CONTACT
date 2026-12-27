// CONTACT - ContactSystems: objectives for the massive maps. Capture points at the map's named places, tickets for the side that holds them,
// respawn waves, and a forward spawn at your squad leader or at a point your side holds.
//
// Human players only: a point is captured by soldiers that a PLAYER is controlling (an unpossessed body counts for nothing). No AI takes part.
// Nothing here is a player count: it counts soldiers standing in a circle.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Info.h"
#include "ContactObjectives.generated.h"

class AContactSoldier;
class UTextRenderComponent;
class UStaticMeshComponent;

namespace ContactObjectives
{
	/** Seconds one soldier alone needs to take a neutral point to full control (each extra soldier, up to 4, adds 25 %). Taking it from the other side's full control takes twice that. */
	inline constexpr float CaptureSeconds = 30.f;
	inline constexpr float PointRadiusCm = 2500.f;
	/** Every this many seconds each point a side holds gives it one ticket; the first side to TicketsToWin wins the round. */
	inline constexpr float TicketIntervalSeconds = 5.f;
	/** Long round: first side to this many tickets wins (hours of play when points are contested). */
	inline constexpr int32 TicketsToWin = 40000;
	inline constexpr int32 CaptureBonusTickets = 250;
	/** Dead players are started again only at the next wave (see NextWaveTime) once a round with points is on. */
	inline constexpr float WaveSeconds = 20.f;

	struct FCaptureStep
	{
		float Control = 0.f;       // -1 = side 0 holds it fully, +1 = side 1, 0 = nobody
		int32 Owner = -1;          // -1 neutral, 0 or 1
		bool bContested = false;   // both sides are on it: nothing moves
		bool bCaptured = false;    // Owner just changed to a side (not to neutral) this step
	};

	/** One step of capture. Present0 / Present1 = the soldiers of each side standing on the point. Pure. */
	CONTACTSYSTEMS_API FCaptureStep Step(float Control, int32 Owner, int32 Present0, int32 Present1, float Dt);
	/** When a player who died at DeathTime may start again: after WaitSeconds, at the next multiple of WaveSeconds (WaveSeconds <= 0 = no waves). Pure. */
	CONTACTSYSTEMS_API double NextWaveTime(double DeathTime, float WaitSeconds, float Wave);
}

/** One capture point: a pole and a sign at a place, a circle on the ground. The server decides, everybody sees the result. */
UCLASS()
class CONTACTSYSTEMS_API AContactCapturePoint : public AActor
{
	GENERATED_BODY()

public:
	AContactCapturePoint();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;

	UPROPERTY(Replicated, ReplicatedUsing = OnRep_State) FName PointName;
	UPROPERTY(Replicated, ReplicatedUsing = OnRep_State) int8 OwnerSide = -1;
	UPROPERTY(Replicated, ReplicatedUsing = OnRep_State) bool bContested = false;
	/** Control * 100, -100..100. */
	UPROPERTY(Replicated, ReplicatedUsing = OnRep_State) int8 ControlPct = 0;
	UPROPERTY(Replicated) float RadiusCm = ContactObjectives::PointRadiusCm;

	float GetControl() const { return ControlPct / 100.f; }
	/** Server: counts the soldiers of each side inside the circle. Alive and awake only. bOnlyPlayerControlled = false is for tests. */
	void CountPresent(int32& OutSide0, int32& OutSide1, bool bOnlyPlayerControlled = true) const;
	/** Server: one capture step with these numbers (a tick calls it; tests call it directly). Returns true when the owner changed to a side. */
	bool Advance(int32 Side0, int32 Side1, float Dt);
	/** What the sign says: "ALPHA  held by side 1" / "BRAVO  contested 60%" / "CHARLIE  neutral". */
	FString Describe() const;

	UFUNCTION() void OnRep_State();

	UPROPERTY() TObjectPtr<UTextRenderComponent> Sign;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Pole;

private:
	float ControlExact = 0.f;
};

/** The round: scores, the winner, the points. Spawned on the server of a massive map; replicated to everyone. */
UCLASS()
class CONTACTSYSTEMS_API AContactMatchInfo : public AInfo
{
	GENERATED_BODY()

public:
	AContactMatchInfo();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated) int32 Tickets[2] = { 0, 0 };
	/** -1 while the round is on, else the side that won. */
	UPROPERTY(Replicated) int8 Winner = -1;

	static AContactMatchInfo* Find(const UWorld* World);
	/** Server: the match info (made if need be) with a point at every named, non-base place of a massive map. Does nothing on other maps. */
	static AContactMatchInfo* SetupFor(class AContactMapScenery* Map);
	/** Server: makes a point (tests and SetupFor). */
	AContactCapturePoint* AddPoint(FName Name, const FVector& Where);
	/** All the points of the world, in the order they were made. */
	TArray<AContactCapturePoint*> GetPoints() const;
	bool IsOver() const { return Winner >= 0; }
	int32 PointsHeldBy(int32 Side) const;
	/** Server: gives tickets as time passes (a tick calls it; tests call it with a step of their own). */
	void Accrue(float Dt);
	void AddTickets(int32 Side, int32 N);

	/** Where a player of this side who has just died should start again: next to their alive squad leader, else at a point the side holds, else null (the base). */
	static bool FindForwardSpawn(const UWorld* World, const class AController* Player, int32 Side, FVector& OutWhere, FString* OutWhy = nullptr);

private:
	float TicketClock = 0.f;
};
