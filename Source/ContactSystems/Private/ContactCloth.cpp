// CONTACT - ContactSystems: cloth.

#include "ContactCloth.h"
#include "ContactMeshKit.h"
#include "ContactWeather.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"

// ---------------------------------------------------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------------------------------------------------

void FContactClothSim::Init(int32 InCols, int32 InRows, float SpacingCm)
{
	Cols = FMath::Max(2, InCols); Rows = FMath::Max(2, InRows); Spacing = SpacingCm;
	const int32 N = Cols * Rows;
	P.SetNumZeroed(N); Prev.SetNumZeroed(N); Pinned.SetNumZeroed(N);
	ParticleMassKg = FMath::Max(1e-4f, GramsPerSquareMetre * 0.001f * FMath::Square(SpacingCm * 0.01f));

	Links.Reset(); Tris.Reset();
	auto AddLink = [this](int32 A, int32 B, float Stiff) { Links.Add({ A, B, 0.f, Stiff }); };
	for (int32 r = 0; r < Rows; ++r)
	for (int32 c = 0; c < Cols; ++c)
	{
		const int32 I = Index(c, r);
		if (c + 1 < Cols) { AddLink(I, Index(c + 1, r), 1.f); }
		if (r + 1 < Rows) { AddLink(I, Index(c, r + 1), 1.f); }
		if (c + 1 < Cols && r + 1 < Rows) { AddLink(I, Index(c + 1, r + 1), 0.9f); AddLink(Index(c + 1, r), Index(c, r + 1), 0.9f); }
		if (c + 2 < Cols) { AddLink(I, Index(c + 2, r), 0.35f); }
		if (r + 2 < Rows) { AddLink(I, Index(c, r + 2), 0.35f); }
		if (c + 1 < Cols && r + 1 < Rows)
		{
			Tris.Add(I); Tris.Add(Index(c + 1, r)); Tris.Add(Index(c, r + 1));
			Tris.Add(Index(c + 1, r)); Tris.Add(Index(c + 1, r + 1)); Tris.Add(Index(c, r + 1));
		}
	}
}

void FContactClothSim::Reset(const FVector& Origin, const FVector& AxisU, const FVector& AxisV)
{
	for (int32 r = 0; r < Rows; ++r)
	for (int32 c = 0; c < Cols; ++c)
	{
		const int32 I = Index(c, r);
		P[I] = Prev[I] = Origin + AxisU.GetSafeNormal() * (c * Spacing) + AxisV.GetSafeNormal() * (r * Spacing);
		Pinned[I] = 0;
	}
	for (FLink& L : Links) { L.Rest = static_cast<float>(FVector::Dist(P[L.A], P[L.B])); }
}

void FContactClothSim::Pin(int32 Col, int32 Row, const FVector& Position) { const int32 I = Index(Col, Row); Pinned[I] = 1; P[I] = Prev[I] = Position; }
void FContactClothSim::Unpin(int32 Col, int32 Row) { Pinned[Index(Col, Row)] = 0; }
void FContactClothSim::MovePin(int32 Col, int32 Row, const FVector& Position) { const int32 I = Index(Col, Row); if (Pinned[I]) { P[I] = Position; } }

void FContactClothSim::Step(float Dt)
{
	float Left = FMath::Min(Dt, 0.1f);
	while (Left > 1e-6f) { const float S = FMath::Min(Left, 1.f / 120.f); Substep(S); Left -= S; }
}

void FContactClothSim::Substep(float Dt)
{
	Elapsed += Dt;
	const int32 N = P.Num();
	TArray<FVector> Accel; Accel.Init(Gravity, N);

	// Wind: a flat plate in the air stream is pushed along its normal by 1/2 rho Cd A (v.n)|v.n|.
	if (!WindMS.IsNearlyZero())
	{
		for (int32 t = 0; t < Tris.Num(); t += 3)
		{
			const int32 A = Tris[t], B = Tris[t + 1], C = Tris[t + 2];
			const FVector Cross = FVector::CrossProduct(P[B] - P[A], P[C] - P[A]);   // cm^2 * 2
			const double Area2Cm = Cross.Size();
			if (Area2Cm < 1e-6) { continue; }
			const FVector Nrm = Cross / Area2Cm;
			const double AreaM2 = Area2Cm * 0.5 * 1e-4;
			const FVector TriVelMS = ((P[A] - Prev[A]) + (P[B] - Prev[B]) + (P[C] - Prev[C])) / (3.0 * Dt) * 0.01;
			const FVector Centre = (P[A] + P[B] + P[C]) / 3.0;
			const double Mag = WindMS.Size() * Turbulence, Tm = Elapsed;
			const FVector Gust(Mag * FMath::Sin(Tm * 3.1 + Centre.X * 0.031 + Centre.Z * 0.017), Mag * FMath::Sin(Tm * 2.3 + Centre.Z * 0.043 + 1.7), Mag * FMath::Sin(Tm * 3.7 + Centre.Y * 0.029 + Centre.X * 0.02 + 2.1));
			const FVector Rel = WindMS + Gust - TriVelMS;
			const double Vn = FVector::DotProduct(Rel, Nrm);
			const FVector ForceN = Nrm * (0.5 * AirDensity * DragCoefficient * AreaM2 * Vn * FMath::Abs(Vn));
			const FVector AccCmS2 = ForceN / 3.0 / ParticleMassKg * 100.0;
			Accel[A] += AccCmS2; Accel[B] += AccCmS2; Accel[C] += AccCmS2;
		}
	}

	const float Keep = FMath::Max(0.f, 1.f - Damping * Dt);
	for (int32 i = 0; i < N; ++i)
	{
		if (Pinned[i]) { Prev[i] = P[i]; continue; }
		const FVector Vel = (P[i] - Prev[i]) * Keep;
		Prev[i] = P[i];
		P[i] += Vel + Accel[i] * (Dt * Dt);
	}

	for (int32 it = 0; it < ConstraintIterations; ++it)
	{
		for (const FLink& L : Links)
		{
			const FVector D = P[L.B] - P[L.A];
			const float Len = static_cast<float>(D.Size());
			if (Len < 1e-4f) { continue; }
			const float Wa = Pinned[L.A] ? 0.f : 1.f, Wb = Pinned[L.B] ? 0.f : 1.f;
			if (Wa + Wb == 0.f) { continue; }
			const FVector Corr = D * ((Len - L.Rest) / Len * L.Stiffness / (Wa + Wb));
			P[L.A] += Corr * Wa; P[L.B] -= Corr * Wb;
		}
		for (int32 i = 0; i < N; ++i)
		{
			if (Pinned[i]) { continue; }
			if (bGround && P[i].Z < GroundZ + Thickness)
			{
				P[i].Z = GroundZ + Thickness;
				P[i].X = FMath::Lerp(P[i].X, Prev[i].X, GroundFriction); P[i].Y = FMath::Lerp(P[i].Y, Prev[i].Y, GroundFriction);
			}
			for (const FSphere& S : Spheres)
			{
				const FVector D = P[i] - S.Center;
				const double Len = D.Size(), R = S.Radius + Thickness;
				if (Len < R && Len > 1e-4) { P[i] = S.Center + D / Len * R; }
			}
		}
	}
}

float FContactClothSim::MaxStretch() const
{
	float Worst = 0.f;
	for (const FLink& L : Links) { if (L.Rest > 1e-3f && L.Stiffness >= 0.9f) { Worst = FMath::Max(Worst, static_cast<float>(FVector::Dist(P[L.A], P[L.B])) / L.Rest); } }
	return Worst;
}

float FContactClothSim::KineticMeasure() const
{
	float S = 0.f;
	for (int32 i = 0; i < P.Num(); ++i) { S += static_cast<float>(FVector::Dist(P[i], Prev[i])) * 120.f; }
	return S / FMath::Max(1, P.Num());
}

// ---------------------------------------------------------------------------------------------------------------------
// Flag / banner actor
// ---------------------------------------------------------------------------------------------------------------------

AContactCloth::AContactCloth()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;              // spawned by the server so every machine has one; each simulates its own cloth
	SetReplicatingMovement(false);
	PoleMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Pole"));
	SetRootComponent(PoleMesh);
	ClothMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Cloth"));
	ClothMesh->SetupAttachment(PoleMesh);
	ClothMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ClothMesh->SetCastShadow(true);
}

FVector AContactCloth::PinWorld(int32 Col, int32 Row) const
{
	const float Height = Rows * SpacingCm + 120.f;
	if (bFlag) { return GetActorTransform().TransformPosition(FVector(6.f, 0.f, Height - 10.f - Row * SpacingCm)); }
	return GetActorTransform().TransformPosition(FVector(0.f, -(Cols - 1) * SpacingCm * 0.5f + Col * SpacingCm, Height - 6.f));
}

void AContactCloth::BuildPole()
{
	FContactMeshKit Kit;
	FContactMeshSection& S = Kit.Section(TEXT("Obj_Paint"));
	const float Height = Rows * SpacingCm + 120.f;
	if (bFlag)
	{
		S.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f)), 0.0, Height, 3.0, 2.2, 16, true);
		S.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(0, 0, Height)), 0.0, 8.0, 3.6, 3.6, 16, true);
	}
	else
	{
		const float Half = (Cols - 1) * SpacingCm * 0.5f + 12.f;
		S.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(0, -Half, 0)), 0.0, Height, 2.5, 2.5, 12, true);
		S.AddCylinder(FTransform(FRotator(90.f, 0.f, 0.f), FVector(0, Half, 0)), 0.0, Height, 2.5, 2.5, 12, true);
		S.AddCylinder(FTransform(FRotator(0.f, 90.f, 0.f), FVector(0, -Half, Height)), 0.0, Half * 2.0, 2.0, 2.0, 12, true);
	}
	Kit.Build(PoleMesh, true);
}

void AContactCloth::BeginPlay()
{
	Super::BeginPlay();
	BuildPole();
	Sim.Init(Cols, Rows, SpacingCm);
	Sim.bGround = true;
	Sim.GroundZ = static_cast<float>(GetActorLocation().Z);
	const FVector Origin = PinWorld(0, 0);
	if (bFlag) { Sim.Reset(Origin, GetActorForwardVector(), -GetActorUpVector()); }
	else { Sim.Reset(Origin, GetActorRightVector(), -GetActorUpVector()); }
	for (int32 r = 0; r < Rows; ++r) { for (int32 c = 0; c < Cols; ++c) { if ((bFlag && c == 0) || (!bFlag && r == 0)) { Sim.Pin(c, r, PinWorld(c, r)); } } }
	// A flag hanging from its pole sags into folds; give it some slack so it is not a stretched plate.
	bBuilt = true;
	UpdateMesh();
}

void AContactCloth::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bBuilt) { return; }
	if (const UContactEnvironmentSubsystem* Env = UContactEnvironmentSubsystem::Get(GetWorld())) { Sim.WindMS = Env->GetEnvironment().WindMS; }
	for (int32 r = 0; r < Rows; ++r) { for (int32 c = 0; c < Cols; ++c) { if ((bFlag && c == 0) || (!bFlag && r == 0)) { Sim.MovePin(c, r, PinWorld(c, r)); } } }
	if (bFlag && Sim.WindMS.Size2D() > 0.5)
	{
		// A flag turns on its pole until it streams downwind.
		const float Want = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Sim.WindMS.Y, Sim.WindMS.X)));
		const float Yaw = GetActorRotation().Yaw;
		SetActorRotation(FRotator(0.f, Yaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(Yaw, Want), -90.f * DeltaSeconds, 90.f * DeltaSeconds), 0.f));
	}
	Sim.Step(DeltaSeconds);
	if (GetNetMode() != NM_DedicatedServer) { UpdateMesh(); }
}

void AContactCloth::UpdateMesh()
{
	const TArray<FVector>& P = Sim.Positions();
	const int32 N = P.Num();
	TArray<FVector> V; V.SetNumUninitialized(N * 2);
	TArray<FVector> Nr; Nr.SetNumUninitialized(N * 2);
	TArray<FVector2D> UV; UV.SetNumUninitialized(N * 2);
	TArray<FLinearColor> Col; Col.Init(FLinearColor::White, N * 2);
	const FTransform Inv = GetActorTransform();
	for (int32 r = 0; r < Rows; ++r)
	for (int32 c = 0; c < Cols; ++c)
	{
		const int32 I = Sim.Index(c, r);
		const FVector L = Inv.InverseTransformPosition(P[I]);
		const FVector Right = P[Sim.Index(FMath::Min(c + 1, Cols - 1), r)] - P[Sim.Index(FMath::Max(c - 1, 0), r)];
		const FVector Down = P[Sim.Index(c, FMath::Min(r + 1, Rows - 1))] - P[Sim.Index(c, FMath::Max(r - 1, 0))];
		FVector Normal = Inv.InverseTransformVectorNoScale(FVector::CrossProduct(Right, Down).GetSafeNormal());
		if (Normal.IsNearlyZero()) { Normal = FVector(0, 1, 0); }
		V[I] = L + Normal * 0.15f;           V[I + N] = L - Normal * 0.15f;
		Nr[I] = Normal;                      Nr[I + N] = -Normal;
		UV[I] = UV[I + N] = FVector2D(c / float(Cols - 1), r / float(Rows - 1));
	}
	if (ClothMesh->GetNumSections() == 0)
	{
		TArray<int32> Tri;
		for (int32 r = 0; r + 1 < Rows; ++r)
		for (int32 c = 0; c + 1 < Cols; ++c)
		{
			const int32 A = Sim.Index(c, r), B = Sim.Index(c + 1, r), C = Sim.Index(c, r + 1), D = Sim.Index(c + 1, r + 1);
			Tri.Add(A); Tri.Add(B); Tri.Add(C); Tri.Add(B); Tri.Add(D); Tri.Add(C);
			Tri.Add(A + N); Tri.Add(C + N); Tri.Add(B + N); Tri.Add(B + N); Tri.Add(C + N); Tri.Add(D + N);
		}
		ClothMesh->CreateMeshSection_LinearColor(0, V, Tri, Nr, UV, Col, TArray<FProcMeshTangent>(), false);
		const FString Path = FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), *ClothMaterial.ToString(), *ClothMaterial.ToString());
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *Path)) { ClothMesh->SetMaterial(0, M); }
	}
	else
	{
		ClothMesh->UpdateMeshSection_LinearColor(0, V, Nr, UV, Col, TArray<FProcMeshTangent>());
	}
}
