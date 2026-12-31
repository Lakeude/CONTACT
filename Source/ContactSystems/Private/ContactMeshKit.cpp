// CONTACT - ContactSystems: procedural models

#include "ContactMeshKit.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"

void FContactMeshSection::AddBox(const FTransform& T, const FVector& H)
{
	struct FFace { FVector N; FVector U; FVector V; };
	const FFace Faces[6] =
	{
		{ FVector(1, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1) }, { FVector(-1, 0, 0), FVector(0, 0, 1), FVector(0, 1, 0) },
		{ FVector(0, 1, 0), FVector(0, 0, 1), FVector(1, 0, 0) }, { FVector(0, -1, 0), FVector(1, 0, 0), FVector(0, 0, 1) },
		{ FVector(0, 0, 1), FVector(1, 0, 0), FVector(0, 1, 0) }, { FVector(0, 0, -1), FVector(0, 1, 0), FVector(1, 0, 0) },
	};
	for (const FFace& F : Faces)
	{
		const int32 Base = Vertices.Num();
		const FVector C = F.N * H;
		const FVector UU = F.U * H, VV = F.V * H;
		const FVector P[4] = { C - UU - VV, C + UU - VV, C + UU + VV, C - UU + VV };
		for (int32 i = 0; i < 4; ++i)
		{
			Vertices.Add(T.TransformPosition(P[i]));
			Normals.Add(T.TransformVectorNoScale(F.N));
			UV.Add(FVector2D(i == 1 || i == 2, i >= 2));
			Colors.Add(FLinearColor::White);
		}
		Triangles.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
	}
}

void FContactMeshSection::AddProfile(const FTransform& T, double X0, double X1, double Hy0, double Hz0, double Hy1, double Hz1, double Round, int32 Seg, bool bCaps)
{
	const int32 Base = Vertices.Num();
	auto Rim = [&](double A, double Hy, double Hz, double& Y, double& Z)
	{
		const double C = FMath::Cos(A), S = FMath::Sin(A);
		const double E = 2.0 / Round;
		Y = Hy * FMath::Sign(C) * FMath::Pow(FMath::Abs(C), E);
		Z = Hz * FMath::Sign(S) * FMath::Pow(FMath::Abs(S), E);
	};
	for (int32 r = 0; r < 2; ++r)
	{
		const double X = r == 0 ? X0 : X1;
		const double Hy = r == 0 ? Hy0 : Hy1, Hz = r == 0 ? Hz0 : Hz1;
		for (int32 i = 0; i <= Seg; ++i)
		{
			const double A = 2.0 * PI * i / Seg;
			double Y, Z; Rim(A, Hy, Hz, Y, Z);
			// Outward normal of the superellipse (gradient), blended with the radial direction for stability.
			const double E = Round;
			const double NY = FMath::Sign(Y) * FMath::Pow(FMath::Abs(Y) / FMath::Max(Hy, 1e-6), E - 1.0) / FMath::Max(Hy, 1e-6);
			const double NZ = FMath::Sign(Z) * FMath::Pow(FMath::Abs(Z) / FMath::Max(Hz, 1e-6), E - 1.0) / FMath::Max(Hz, 1e-6);
			const FVector N = T.TransformVectorNoScale(FVector(0, NY, NZ).GetSafeNormal());
			Vertices.Add(T.TransformPosition(FVector(X, Y, Z)));
			Normals.Add(N);
			UV.Add(FVector2D(static_cast<double>(i) / Seg, r));
			Colors.Add(FLinearColor::White);
		}
	}
	const int32 Row = Seg + 1;
	for (int32 i = 0; i < Seg; ++i)
	{
		const int32 A = Base + i, B = A + 1, C = A + Row, D = C + 1;
		Triangles.Append({ A, B, C, B, D, C });
	}
	if (bCaps)
	{
		for (int32 r = 0; r < 2; ++r)
		{
			const double X = r == 0 ? X0 : X1;
			const FVector N = T.TransformVectorNoScale(FVector(r == 0 ? -1 : 1, 0, 0));
			const int32 Center = Vertices.Num();
			Vertices.Add(T.TransformPosition(FVector(X, 0, 0))); Normals.Add(N); UV.Add(FVector2D(0.5, 0.5)); Colors.Add(FLinearColor::White);
			const int32 RingStart = Vertices.Num();
			const int32 Src = Base + r * Row;
			for (int32 i = 0; i <= Seg; ++i) { const FVector P = Vertices[Src + i]; Vertices.Add(P); Normals.Add(N); UV.Add(FVector2D(0.5, 0.5)); Colors.Add(FLinearColor::White); }
			for (int32 i = 0; i < Seg; ++i)
			{
				if (r == 0) { Triangles.Append({ Center, RingStart + i + 1, RingStart + i }); }
				else { Triangles.Append({ Center, RingStart + i, RingStart + i + 1 }); }
			}
		}
	}
}

void FContactMeshSection::AddCylinder(const FTransform& T, double X0, double X1, double R0, double R1, int32 Seg, bool bCaps)
{
	AddProfile(T, X0, X1, R0, R0, R1, R1, 2.0, Seg, bCaps);
}

void FContactMeshSection::AddDisc(const FTransform& T, double Y0, double Y1, double R, int32 Seg)
{
	// Axis along Y: rotate the X-extruded cylinder by 90 degrees about Z.
	const FTransform Rot = FTransform(FRotator(0.f, 90.f, 0.f)) * T;
	AddProfile(Rot, Y0, Y1, R, R, R, R, 2.0, Seg, true);
}

FBox FContactMeshSection::Bounds() const { return FBox(Vertices); }

FContactMeshSection& FContactMeshKit::Section(FName Name)
{
	for (FContactMeshSection& S : Sections) { if (S.MaterialName == Name) { return S; } }
	check(Sections.Num() < 24);
	FContactMeshSection& S = Sections.AddDefaulted_GetRef();
	S.MaterialName = Name;
	return S;
}

void FContactMeshKit::Build(UProceduralMeshComponent* Mesh, bool bCollision) const
{
	if (!Mesh) { return; }
	Mesh->ClearAllMeshSections();
	int32 Index = 0;
	for (const FContactMeshSection& S : Sections)
	{
		if (S.Vertices.Num() == 0) { continue; }
		Mesh->CreateMeshSection_LinearColor(Index, S.Vertices, S.Triangles, S.Normals, S.UV, S.Colors, TArray<FProcMeshTangent>(), bCollision && S.bCollide);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Materials/MI_%s.MI_%s"), *S.MaterialName.ToString(), *S.MaterialName.ToString())))
		{
			Mesh->SetMaterial(Index, M);
		}
		++Index;
	}
}

FBox FContactMeshKit::Bounds() const
{
	FBox B(ForceInit);
	for (const FContactMeshSection& S : Sections) { if (S.Vertices.Num()) { B += S.Bounds(); } }
	return B;
}

int32 FContactMeshKit::TriangleCount() const
{
	int32 N = 0;
	for (const FContactMeshSection& S : Sections) { N += S.Triangles.Num() / 3; }
	return N;
}

namespace ContactModels
{
	FVector RifleRightGrip() { return FVector(-5.5, 0, -6.5); }
	FVector RifleLeftGrip() { return FVector(16.0, 0, -3.5); }
	FVector RifleMuzzle() { return FVector(58.5, 0, 2.2); }
	FVector RpgRightGrip() { return FVector(-2.0, 0, -9.5); }
	FVector RpgLeftGrip() { return FVector(22.0, 0, 1.5); }
	FVector RpgMuzzle() { return FVector(72.0, 0, 0.0); }
	FVector RpgOptic() { return FVector(8.0, 0, 7.5); }

	FVector LauncherRightGrip() { return FVector(-2.0, 0, -5.0); }
	FVector LauncherLeftGrip() { return FVector(20.0, 0, 0.3); }
	FVector LauncherMuzzle() { return FVector(38.0, 0, 2.5); }
	FVector LauncherSight() { return FVector(4.0, 0, 8.0); }

	FContactMeshKit BuildGrenadeLauncher()
	{
		// A break-open 40 mm launcher, about 70 cm over all: a short fat barrel on a small receiver, a pistol grip and a tube stock.
		FContactMeshKit K;
		FContactMeshSection& Metal = K.Section(TEXT("Int_MatteBlack"));   // Obj_GunMetal is blotchy brown at this size
		FContactMeshSection& Poly = K.Section(TEXT("Veh_Rubber"));
		FContactMeshSection& Rubber = K.Section(TEXT("Obj_Rubber"));
		const FTransform Bore(FVector(0, 0, 2.5));

		Metal.AddCylinder(Bore, 5.0, 38.0, 2.5, 2.5, 28, false);
		Metal.AddCylinder(Bore, 5.0, 8.0, 2.9, 2.9, 28);          // breech ring
		Metal.AddCylinder(Bore, 36.4, 38.0, 2.75, 2.75, 28, false);
		Rubber.AddCylinder(Bore, 37.5, 37.7, 2.45, 2.45, 28);     // the dark of the bore

		// Receiver, hinge and trigger.
		Metal.AddProfile(FTransform(FVector(0, 0, 1.0)), -7.0, 7.0, 2.1, 3.2, 2.3, 3.6, 4.0, 20);
		Metal.AddDisc(FTransform(FVector(7.0, 0, -1.6)), -2.7, 2.7, 1.1, 18);
		Metal.AddBox(FTransform(FRotator(12.f, 0, 0), FVector(2.4, 0, -4.0)), FVector(0.3, 0.35, 1.4));
		Metal.AddBox(FTransform(FVector(2.6, 0, -6.0)), FVector(2.8, 0.45, 0.2));
		Metal.AddBox(FTransform(FVector(5.3, 0, -4.4)), FVector(0.2, 0.45, 1.7));
		Metal.AddBox(FTransform(FVector(-5.0, 0, 5.0)), FVector(1.5, 0.7, 0.5));   // barrel latch

		// Fore-end under the barrel, where the other hand goes.
		Poly.AddProfile(FTransform(FVector(0, 0, 0.9)), 10.0, 30.0, 2.75, 2.1, 2.6, 1.9, 3.0, 20);
		for (int32 i = 0; i < 6; ++i) { Rubber.AddBox(FTransform(FVector(12.5 + i * 3.0, 0, -1.1)), FVector(0.5, 2.0, 0.25)); }

		// Pistol grip and stock.
		Poly.AddBox(FTransform(FRotator(-16.f, 0, 0), FVector(-2.6, 0, -7.2)), FVector(2.0, 1.45, 4.6));
		Rubber.AddBox(FTransform(FRotator(-16.f, 0, 0), FVector(-2.6, 0, -7.4)), FVector(2.1, 1.3, 3.4));
		Metal.AddCylinder(FTransform(FVector(0, 0, 1.6)), -28.0, -7.0, 1.3, 1.3, 20);
		Poly.AddProfile(FTransform(FVector(0, 0, 0.2)), -29.0, -17.0, 1.7, 4.6, 1.6, 2.6, 3.0, 18);
		Rubber.AddBox(FTransform(FVector(-29.8, 0, -0.4)), FVector(0.8, 1.7, 5.4));

		// Ladder sight: two uprights to look between, and a post at the muzzle that stands level with their middle.
		Metal.AddBox(FTransform(FVector(4.0, 0, 5.1)), FVector(1.2, 1.3, 0.5));
		Metal.AddBox(FTransform(FVector(4.0, 1.15, 7.4)), FVector(0.18, 0.16, 2.0));
		Metal.AddBox(FTransform(FVector(4.0, -1.15, 7.4)), FVector(0.18, 0.16, 2.0));
		Metal.AddBox(FTransform(FVector(4.0, 0, 6.6)), FVector(0.15, 1.1, 0.12));
		Metal.AddBox(FTransform(FVector(4.0, 0, 9.3)), FVector(0.18, 1.3, 0.14));
		Metal.AddBox(FTransform(FVector(35.0, 0, 5.5)), FVector(0.9, 0.7, 0.5));
		Metal.AddBox(FTransform(FVector(35.0, 0, 7.0)), FVector(0.2, 0.14, 1.0));
		return K;
	}

	FContactMeshKit BuildRpg()
	{
		// RPG-7 proportions (~95 cm launcher + protruding PG-7V). Origin at the pistol-grip top, +X forward, +Z up.
		FContactMeshKit K;
		FContactMeshSection& Metal = K.Section(TEXT("Obj_GunMetal"));
		FContactMeshSection& Wood = K.Section(TEXT("Obj_Polymer"));   // heat shields / grip panels (polymer MI doubles as stained wood)
		FContactMeshSection& Rubber = K.Section(TEXT("Obj_Rubber"));
		FContactMeshSection& Paint = K.Section(TEXT("Obj_Paint"));    // olive warhead
		const FTransform Id;

		// Smoothbore launch tube (~40 mm).
		Metal.AddCylinder(Id, -28.0, 48.0, 2.35, 2.35, 28, false);
		Metal.AddCylinder(Id, -28.0, -26.5, 2.55, 2.55, 24);   // breech ring
		Metal.AddCylinder(Id, 46.0, 48.0, 2.55, 2.55, 24);     // muzzle ring

		// Rear venturi / nozzle (flared).
		Metal.AddCylinder(Id, -42.0, -28.0, 4.8, 2.45, 28);
		Metal.AddCylinder(Id, -44.0, -42.0, 5.1, 4.8, 24);

		// Wooden heat shields (two halves with ribs).
		Wood.AddProfile(FTransform(FVector(0, 0, 0)), 2.0, 28.0, 3.6, 3.2, 3.6, 3.2, 3.5, 20, false);
		for (int32 i = 0; i < 7; ++i)
		{
			const double X = 4.0 + i * 3.4;
			Wood.AddBox(FTransform(FVector(X, 0, 3.35)), FVector(0.35, 3.2, 0.35));
			Wood.AddBox(FTransform(FVector(X, 0, -3.35)), FVector(0.35, 3.2, 0.35));
		}
		Wood.AddBox(FTransform(FVector(15.0, 3.55, 0)), FVector(11.0, 0.45, 2.6));   // right cheek
		Wood.AddBox(FTransform(FVector(15.0, -3.55, 0)), FVector(11.0, 0.45, 2.6));  // left cheek

		// Forward handgrip (wood).
		Wood.AddBox(FTransform(FRotator(8.f, 0, 0), FVector(22.0, 0, -5.5)), FVector(2.2, 1.6, 4.0));
		Rubber.AddBox(FTransform(FRotator(8.f, 0, 0), FVector(22.0, 0, -8.8)), FVector(2.0, 1.45, 1.0));

		// Trigger housing and pistol grip.
		Metal.AddBox(FTransform(FVector(-1.5, 0, -3.8)), FVector(5.5, 2.0, 2.4));
		Metal.AddBox(FTransform(FVector(1.5, 0, -6.5)), FVector(0.3, 0.4, 1.5));   // trigger
		Metal.AddBox(FTransform(FVector(-1.0, 0, -8.5)), FVector(4.0, 0.25, 0.25)); // guard
		Wood.AddBox(FTransform(FRotator(-18.f, 0, 0), FVector(-2.0, 0, -11.0)), FVector(2.1, 1.7, 5.8));
		Rubber.AddBox(FTransform(FRotator(-18.f, 0, 0), FVector(-1.6, 0, -10.5)), FVector(2.2, 1.55, 4.2));

		// Iron sight / PGO mount on the left.
		Metal.AddBox(FTransform(FVector(8.0, -2.8, 4.2)), FVector(3.5, 0.7, 1.0));
		Metal.AddBox(FTransform(FVector(8.0, -2.8, 6.2)), FVector(0.6, 0.6, 1.6));
		Metal.AddBox(FTransform(FVector(6.0, -2.8, 7.6)), FVector(2.4, 0.9, 0.45));
		Metal.AddCylinder(FTransform(FVector(8.0, -2.8, 7.2)), -1.2, 1.2, 1.1, 1.1, 16); // optic body (simplified)

		// Shoulder brace / rear rest.
		Metal.AddBox(FTransform(FVector(-20.0, 0, -2.5)), FVector(1.2, 6.5, 0.6));
		Metal.AddBox(FTransform(FVector(-20.0, 6.0, -0.5)), FVector(1.0, 0.5, 2.5));
		Metal.AddBox(FTransform(FVector(-20.0, -6.0, -0.5)), FVector(1.0, 0.5, 2.5));

		// ---- PG-7V rocket (loaded) ----
		Paint.AddCylinder(Id, 48.0, 62.0, 4.2, 4.2, 24);                 // body
		Paint.AddCylinder(Id, 62.0, 72.0, 4.2, 0.35, 24);                 // ogive
		Metal.AddCylinder(Id, 44.0, 48.0, 2.2, 4.0, 20);                  // booster adapter
		Metal.AddCylinder(Id, 40.0, 44.0, 1.6, 2.2, 16);                  // nozzle stub in tube
		for (int32 i = 0; i < 4; ++i)
		{
			const FTransform Fin = FTransform(FRotator(0, 0, 90.f * i), FVector(52.0, 0, 0));
			Metal.AddBox(Fin, FVector(4.5, 0.12, 3.8));
		}
		Metal.AddBox(FTransform(FVector(58.0, 0, 4.4)), FVector(1.2, 0.8, 0.35)); // piezo fuse tip ring
		return K;
	}

	FContactMeshKit BuildRifle()
	{
		FContactMeshKit K;
		FContactMeshSection& Metal = K.Section(TEXT("Obj_GunMetal"));
		FContactMeshSection& Poly = K.Section(TEXT("Obj_Polymer"));
		FContactMeshSection& Rubber = K.Section(TEXT("Obj_Rubber"));
		FContactMeshSection& Glass = K.Section(TEXT("Obj_Glass"));
		const FTransform Id;

		// Receivers.
		Metal.AddProfile(Id, -8.5, 10.5, 2.0, 2.5, 2.0, 2.5, 5.0, 20);                                      // upper
		Metal.AddProfile(FTransform(FVector(0, 0, -4.4)), -9.0, 6.5, 1.9, 2.4, 1.9, 2.4, 5.0, 20);          // lower
		Metal.AddBox(FTransform(FVector(11.2, 0, 1.4)), FVector(1.0, 2.1, 1.6));                           // ejection/forward-assist block
		Metal.AddBox(FTransform(FVector(-3.0, 2.05, 1.4)), FVector(4.0, 0.15, 1.2));                       // ejection port cover (right side)
		// Top rail, charging handle, rear sight.
		Metal.AddBox(FTransform(FVector(8.0, 0, 3.0)), FVector(17.0, 1.15, 0.45));
		for (int32 i = 0; i < 12; ++i) { Metal.AddBox(FTransform(FVector(-8.0 + i * 2.6, 0, 3.55)), FVector(0.55, 1.2, 0.18)); } // rail slots
		Metal.AddBox(FTransform(FVector(-9.2, 0, 2.4)), FVector(1.8, 1.0, 0.7));
		Metal.AddBox(FTransform(FVector(-5.5, 0, 4.6)), FVector(0.6, 1.1, 1.0));
		Metal.AddBox(FTransform(FVector(-5.5, 0, 5.9)), FVector(0.3, 1.1, 0.3));
		// Free-float handguard (octagonal), barrel, gas block, front sight, flash hider.
		Poly.AddProfile(Id, 10.5, 40.0, 3.3, 3.3, 3.1, 3.1, 2.6, 16);
		for (int32 i = 0; i < 6; ++i) { Poly.AddBox(FTransform(FVector(14.0 + i * 4.2, 0, -3.5)), FVector(0.6, 2.0, 0.35)); } // vent ribs
		Metal.AddCylinder(Id, 40.0, 54.5, 0.95, 0.95, 16);
		Metal.AddBox(FTransform(FVector(38.5, 0, 2.2)), FVector(1.8, 1.0, 1.1));
		Metal.AddBox(FTransform(FVector(38.5, 0, 4.3)), FVector(0.35, 0.35, 1.5));
		Metal.AddCylinder(Id, 54.5, 58.5, 1.45, 1.45, 14);
		for (int32 i = 0; i < 4; ++i) { Metal.AddBox(FTransform(FRotator(0, 0, 0), FVector(56.4, 0, 0)) * FTransform(FRotator(0, 0, 45.f * i)), FVector(1.3, 0.12, 1.7)); }
		// Magazine (curved: three stacked, tilted segments), magwell.
		Metal.AddBox(FTransform(FVector(2.0, 0, -7.0)), FVector(3.0, 2.3, 1.4));
		Poly.AddBox(FTransform(FRotator(-2.f, 0, 0), FVector(2.2, 0, -12.0)), FVector(2.5, 1.75, 4.4));
		Poly.AddBox(FTransform(FRotator(-7.f, 0, 0), FVector(1.2, 0, -19.0)), FVector(2.5, 1.75, 3.2));
		Poly.AddBox(FTransform(FRotator(-13.f, 0, 0), FVector(-0.4, 0, -24.6)), FVector(2.5, 1.75, 2.8));
		Rubber.AddBox(FTransform(FRotator(-13.f, 0, 0), FVector(-0.9, 0, -27.8)), FVector(2.65, 1.85, 0.7));
		// Pistol grip and trigger.
		Poly.AddBox(FTransform(FRotator(-17.f, 0, 0), FVector(-7.2, 0, -10.0)), FVector(2.0, 1.75, 5.5));
		Rubber.AddBox(FTransform(FRotator(-17.f, 0, 0), FVector(-6.6, 0, -9.5)), FVector(2.12, 1.55, 4.0));
		Metal.AddBox(FTransform(FVector(-1.2, 0, -8.9)), FVector(0.25, 0.35, 1.2));                         // trigger
		Metal.AddBox(FTransform(FVector(-3.0, 0, -11.2)), FVector(3.6, 0.3, 0.25));                         // guard bottom
		Metal.AddBox(FTransform(FVector(0.2, 0, -9.7)), FVector(0.25, 0.3, 2.0));                           // guard front
		// Buffer tube and adjustable stock with rubber butt pad.
		Metal.AddCylinder(Id, -23.0, -8.5, 1.75, 1.75, 16);
		Poly.AddProfile(FTransform(FVector(0, 0, -3.5)), -37.5, -17.5, 2.15, 3.6, 2.15, 4.9, 3.0, 16);
		Rubber.AddProfile(FTransform(FVector(0, 0, -3.5)), -39.0, -37.5, 2.2, 5.0, 2.2, 5.0, 3.0, 16);
		// Red-dot optic.
		Poly.AddProfile(FTransform(FVector(3.0, 0, 6.8)), -3.4, 4.4, 1.5, 1.7, 1.5, 1.7, 3.0, 16);
		Metal.AddBox(FTransform(FVector(3.0, 0, 4.5)), FVector(3.2, 1.3, 0.7));
		Glass.AddProfile(FTransform(FVector(3.0, 0, 6.9)), 4.4, 4.6, 1.3, 1.45, 1.3, 1.45, 2.0, 16);
		Glass.AddProfile(FTransform(FVector(3.0, 0, 6.9)), -3.6, -3.4, 1.3, 1.45, 1.3, 1.45, 2.0, 16);
		return K;
	}

	FContactMeshKit BuildTruckBody()
	{
		FContactMeshKit K;
		FContactMeshSection& Paint = K.Section(TEXT("Obj_Paint"));
		FContactMeshSection& Rubber = K.Section(TEXT("Obj_Rubber"));
		FContactMeshSection& Glass = K.Section(TEXT("Obj_Glass"));
		FContactMeshSection& Metal = K.Section(TEXT("Obj_GunMetal"));
		FContactMeshSection& Fabric = K.Section(TEXT("Obj_Fabric"));
		const FTransform Id;
		// Frame and floor (origin: centre of the chassis floor).
		Metal.AddBox(FTransform(FVector(0, 0, 0)), FVector(290, 95, 12));
		// Hood and engine bay.
		Paint.AddProfile(FTransform(FVector(0, 0, 40)), 120.0, 290.0, 92.0, 38.0, 90.0, 34.0, 3.2, 20);
		// Cab.
		Paint.AddProfile(FTransform(FVector(0, 0, 70)), 20.0, 125.0, 96.0, 45.0, 96.0, 45.0, 3.4, 20);
		Glass.AddBox(FTransform(FVector(123.0, 0, 92.0)), FVector(1.5, 84.0, 24.0));                         // windscreen
		Glass.AddBox(FTransform(FVector(72.0, 95.5, 90.0)), FVector(38.0, 1.0, 22.0));                       // side windows
		Glass.AddBox(FTransform(FVector(72.0, -95.5, 90.0)), FVector(38.0, 1.0, 22.0));
		// Cargo bed with canvas tilt.
		Paint.AddBox(FTransform(FVector(-130.0, 0, 20.0)), FVector(150.0, 100.0, 6.0));
		Paint.AddBox(FTransform(FVector(-130.0, 100.0, 50.0)), FVector(150.0, 4.0, 28.0));
		Paint.AddBox(FTransform(FVector(-130.0, -100.0, 50.0)), FVector(150.0, 4.0, 28.0));
		Paint.AddBox(FTransform(FVector(-278.0, 0, 50.0)), FVector(4.0, 100.0, 28.0));
		Fabric.AddProfile(FTransform(FVector(-130.0, 0, 110.0)), -148.0, 148.0, 98.0, 38.0, 98.0, 38.0, 2.4, 20);
		// Bumper, grille, lights, exhaust.
		Metal.AddBox(FTransform(FVector(296.0, 0, 8.0)), FVector(8.0, 98.0, 8.0));
		Metal.AddBox(FTransform(FVector(291.0, 0, 38.0)), FVector(2.5, 55.0, 24.0));
		Glass.AddBox(FTransform(FVector(292.0, 70.0, 40.0)), FVector(2.0, 12.0, 8.0));
		Glass.AddBox(FTransform(FVector(292.0, -70.0, 40.0)), FVector(2.0, 12.0, 8.0));
		Metal.AddCylinder(FTransform(FVector(60.0, 98.0, 40.0)), 0.0, 70.0, 4.0, 4.0, 12);
		Rubber.AddBox(FTransform(FVector(230.0, 0, -10.0)), FVector(10.0, 100.0, 2.0)); // mud flap
		return K;
	}

	FContactMeshKit BuildWheel(double R, double W)
	{
		FContactMeshKit K;
		FContactMeshSection& Rubber = K.Section(TEXT("Obj_Rubber"));
		FContactMeshSection& Metal = K.Section(TEXT("Obj_GunMetal"));
		const FTransform Id;
		Rubber.AddDisc(Id, -W * 0.5, W * 0.5, R, 36);
		Metal.AddDisc(Id, -W * 0.5 - 1.0, W * 0.5 + 1.0, R * 0.58, 20);
		return K;
	}
}
