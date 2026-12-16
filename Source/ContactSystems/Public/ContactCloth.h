// CONTACT - ContactSystems: cloth.
//
// A mass-spring sheet integrated with position-based Verlet. Structural, shear and bend constraints keep its shape; pinned
// particles follow whatever carries the cloth; the wind pushes on every triangle in proportion to the air speed relative to
// the triangle; it collides with a ground plane and with spheres (a capsule is a chain of spheres). Cloth is cosmetic: it is
// simulated locally on each machine and does not touch gameplay state.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ContactCloth.generated.h"

class UProceduralMeshComponent;

class CONTACTSYSTEMS_API FContactClothSim
{
public:
	struct FSphere { FVector Center; float Radius; };

	/** A Cols x Rows sheet of the given spacing (cm), lying in local XZ... positions are built by the caller via Reset(). */
	void Init(int32 InCols, int32 InRows, float SpacingCm);
	/** Lay the sheet out in a plane: particle (c, r) = Origin + c*AxisU*Spacing + r*AxisV*Spacing. */
	void Reset(const FVector& Origin, const FVector& AxisU, const FVector& AxisV);
	void Pin(int32 Col, int32 Row, const FVector& Position);
	void Unpin(int32 Col, int32 Row);
	/** Move an already pinned particle (the thing carrying it moved). */
	void MovePin(int32 Col, int32 Row, const FVector& Position);

	/** Advance by Dt (the sim sub-steps internally at <= 1/120 s). */
	void Step(float Dt);

	int32 Index(int32 Col, int32 Row) const { return Row * Cols + Col; }
	int32 GetCols() const { return Cols; }
	int32 GetRows() const { return Rows; }
	const TArray<FVector>& Positions() const { return P; }
	float GetSpacing() const { return Spacing; }
	/** Largest edge stretch relative to rest length (1 = at rest). */
	float MaxStretch() const;
	/** Sum of particle speeds in cm/s (a settled sheet is near zero). */
	float KineticMeasure() const;

	FVector Gravity = FVector(0, 0, -980.0);
	FVector WindMS = FVector::ZeroVector;
	float AirDensity = 1.2f;
	/** Gustiness: fraction of the mean wind speed added as swirling cross-flow (real flags flutter because the air is never steady). */
	float Turbulence = 0.3f;
	float DragCoefficient = 1.0f;
	float GramsPerSquareMetre = 180.f;   // light canvas
	float Damping = 0.12f;               // per second
	int32 ConstraintIterations = 12;
	bool bGround = false;
	float GroundZ = 0.f;
	float GroundFriction = 0.6f;
	float Thickness = 0.5f;
	TArray<FSphere> Spheres;

private:
	struct FLink { int32 A, B; float Rest; float Stiffness; };
	void Substep(float Dt);
	int32 Cols = 0, Rows = 0;
	float Spacing = 10.f;
	TArray<FVector> P, Prev;
	TArray<uint8> Pinned;
	TArray<FLink> Links;
	TArray<int32> Tris;
	float ParticleMassKg = 0.01f;
	double Elapsed = 0.0;
};

/** A flag (pinned along the pole) or a banner/tarp (pinned along the top) that moves in the wind. */
UCLASS()
class CONTACTSYSTEMS_API AContactCloth : public AActor
{
	GENERATED_BODY()

public:
	AContactCloth();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> PoleMesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProceduralMeshComponent> ClothMesh;

	UPROPERTY(EditAnywhere, Category = "Contact") int32 Cols = 24;
	UPROPERTY(EditAnywhere, Category = "Contact") int32 Rows = 16;
	UPROPERTY(EditAnywhere, Category = "Contact") float SpacingCm = 8.f;
	/** true: a flag on a pole (pinned along its left edge). false: a banner hung from its top edge. */
	UPROPERTY(EditAnywhere, Category = "Contact") bool bFlag = true;
	UPROPERTY(EditAnywhere, Category = "Contact") FName ClothMaterial = TEXT("Obj_Flag");

	FContactClothSim Sim;
	/** Rebuild the visible mesh from the particles. Called from Tick; public so tests can call it. */
	void UpdateMesh();

private:
	void BuildPole();
	FVector PinWorld(int32 Col, int32 Row) const;
	bool bBuilt = false;
};
