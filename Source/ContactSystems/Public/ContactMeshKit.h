// CONTACT - ContactSystems: building 3D models from code (no external modelling tool).
//
// Everything here is plain parametric geometry: rounded-rectangle extrusions, cylinders and boxes, assembled into
// per-material sections of a ProceduralMeshComponent. The gun, the vehicle and the wheels are made with it.

#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class UMaterialInterface;

struct CONTACTSYSTEMS_API FContactMeshSection
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	TArray<FLinearColor> Colors;
	UMaterialInterface* Material = nullptr;
	FName MaterialName;
	bool bCollide = true;   // sections that never need collision (foliage) are skipped when the kit is built with collision

	/** Flat-shaded box. */
	void AddBox(const FTransform& T, const FVector& HalfExtents);
	/** Smooth-shaded rounded-rectangle prism extruded along local X (superellipse cross-section; Roundness 2 = ellipse, >4 = nearly square). */
	void AddProfile(const FTransform& T, double X0, double X1, double HalfY0, double HalfZ0, double HalfY1, double HalfZ1, double Roundness = 4.0, int32 Segments = 20, bool bCaps = true);
	/** Cylinder (or cone) along local X. */
	void AddCylinder(const FTransform& T, double X0, double X1, double R0, double R1, int32 Segments = 24, bool bCaps = true);
	/** Cylinder whose axis is local Y (wheels). */
	void AddDisc(const FTransform& T, double Y0, double Y1, double Radius, int32 Segments = 32);
	/** Lumpy ellipsoid (leaf clump, bush, boulder): Noise is the radial displacement fraction; FlatBottom (0..1) flattens the underside. */
	void AddBlob(const FTransform& T, const FVector& Radii, int32 Rings, int32 Segs, float Noise, int32 Seed, float FlatBottom = 0.f);
	FBox Bounds() const;
};

class CONTACTSYSTEMS_API FContactMeshKit
{
public:
	/** Sections are handed out by reference while a model is assembled, so the array must never reallocate. */
	FContactMeshKit() { Sections.Reserve(24); }
	FContactMeshSection& Section(FName Name);
	TArray<FContactMeshSection> Sections;
	/** Creates the sections on the component (materials looked up by MaterialName: "/Game/Materials/MI_<name>"). */
	void Build(UProceduralMeshComponent* Mesh, bool bCollision) const;
	FBox Bounds() const;
	int32 TriangleCount() const;
};

namespace ContactModels
{
	/** Assault rifle, origin at the pistol grip's top, +X forward, +Z up, centimetres. */
	CONTACTSYSTEMS_API FContactMeshKit BuildRifle();
	/** RPG-7 launcher with a loaded PG-7V: tube, wooden heat shields, pistol grip, rear venturi and warhead. Same frame as the rifle. */
	CONTACTSYSTEMS_API FContactMeshKit BuildRpg();
	/** Positions on the rifle (local space) where the right wrist and left wrist rest, and the muzzle. */
	CONTACTSYSTEMS_API FVector RifleRightGrip();
	CONTACTSYSTEMS_API FVector RifleLeftGrip();
	CONTACTSYSTEMS_API FVector RifleMuzzle();
	CONTACTSYSTEMS_API FVector RpgRightGrip();
	CONTACTSYSTEMS_API FVector RpgLeftGrip();
	CONTACTSYSTEMS_API FVector RpgMuzzle();
	CONTACTSYSTEMS_API FVector RpgOptic();
	/** Single-shot 40 mm grenade launcher with a stock and a ladder sight (origin at the top of the pistol grip, +X forward). */
	CONTACTSYSTEMS_API FContactMeshKit BuildGrenadeLauncher();
	CONTACTSYSTEMS_API FVector LauncherRightGrip();
	CONTACTSYSTEMS_API FVector LauncherLeftGrip();
	CONTACTSYSTEMS_API FVector LauncherMuzzle();
	CONTACTSYSTEMS_API FVector LauncherSight();
	/** Cargo truck body (origin at the centre of the chassis floor, +X forward) and one wheel (axis Y, origin at hub). */
	CONTACTSYSTEMS_API FContactMeshKit BuildTruckBody();
	CONTACTSYSTEMS_API FContactMeshKit BuildWheel(double Radius, double Width);

	/** Worn equipment, each built around its own origin (+X forward, +Z up, centimetres) and attached to one bone of the body. */
	CONTACTSYSTEMS_API FContactMeshKit BuildHelmet();
	CONTACTSYSTEMS_API FContactMeshKit BuildPlateCarrier();
	CONTACTSYSTEMS_API FContactMeshKit BuildPatrolPack();
	CONTACTSYSTEMS_API FContactMeshKit BuildUtilityBelt();
	CONTACTSYSTEMS_API FContactMeshKit BuildKneePad();
}
