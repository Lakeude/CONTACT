// CONTACT - ContactSystems: a target on the Training Range. A flat board on a hinge: it stands up, falls when it is hit, and can run along a rail.
// It is a piece of wood. It sees nothing, decides nothing and never shoots back; the range (ContactTrainingStations.cpp) tells it when to stand up.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactRangeTarget.generated.h"

class UProceduralMeshComponent;

/** What is painted on the board. */
enum class EContactTargetFace : uint8
{
	Paper,      // rings on a white sheet: stays up and keeps every hole
	Hostile,    // a red figure holding a weapon
	Friendly,   // a blue figure with empty hands
	Vehicle,    // the side of a vehicle on a plywood sheet
};

UCLASS()
class CONTACTSYSTEMS_API AContactRangeTarget : public AActor
{
	GENERATED_BODY()

public:
	AContactRangeTarget();
	virtual void Tick(float DeltaSeconds) override;

	/** The board faces along YawDeg: put the shooter on that side of it. */
	static AContactRangeTarget* Spawn(UWorld* World, const FVector& Ground, float YawDeg, EContactTargetFace Face, bool bUp = true);

	void SetFace(EContactTargetFace NewFace);
	EContactTargetFace GetFace() const { return Face; }
	void SetUp(bool bNewUp);
	bool IsUp() const { return bUp; }
	/** Runs to and fro along the ground, HalfLengthCm either side of where it was put. Speed 0 stops it. */
	void SetRail(const FVector& Direction, float HalfLengthCm, float SpeedCmS);
	void SetRailSpeed(float SpeedCmS) { RailSpeed = SpeedCmS; }
	/** Out of sight once it is down: for places with a wall right behind it. */
	bool bHideWhenDown = false;
	/** Moves it to another place on the ground (the zeroing boards change distance). */
	void MoveTo(const FVector& Ground);

	/** A round went through (or into) it. */
	void TakeRound(const FVector& At, const FVector& Direction, AActor* By);
	/** A charge went off here: it goes down if it is close enough and nothing stands between them. */
	void TakeBlast(const FVector& Center, float LethalCm, AActor* By);

	/** Every hit since the last clear, cm from the middle of the board as the shooter sees it (X right, Y up). */
	const TArray<FVector2D>& GetHits() const { return Hits; }
	void ClearHits();
	/** The widest distance between two holes, cm (0 with fewer than two). */
	static float GroupSizeCm(const TArray<FVector2D>& Of);
	static FVector2D GroupCentre(const TArray<FVector2D>& Of);

	DECLARE_MULTICAST_DELEGATE_TwoParams(FHitSignature, AContactRangeTarget*, bool /*bByBlast*/);
	FHitSignature OnHit;

	/** The middle of the board above the ground. */
	float CentreHeight() const;

private:
	void BuildFace();
	void DrawHoles();

	UPROPERTY() TObjectPtr<USceneComponent> Hinge;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Board;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> Holes;
	EContactTargetFace Face = EContactTargetFace::Hostile;
	bool bUp = true;
	float Tilt = 0.f;   // 0 standing, 1 flat on its back
	TArray<FVector2D> Hits;
	FVector Home = FVector::ZeroVector, RailDir = FVector::ZeroVector;
	float RailHalf = 0.f, RailSpeed = 0.f, RailAt = 0.f, RailSign = 1.f;
};
