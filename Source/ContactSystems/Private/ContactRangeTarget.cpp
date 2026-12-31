// CONTACT - ContactSystems: a target board. See ContactRangeTarget.h.

#include "ContactRangeTarget.h"
#include "ContactAudio.h"
#include "ContactMeshKit.h"
#include "ContactTerrain.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** Front is +X, so a disc's axis is already the right way round. */
	void Disc(FContactMeshSection& S, double X, double Z, double R) { S.AddCylinder(FTransform(FVector(0.0, 0.0, Z)), X - 0.3, X, R, R, 28, true); }
	void Plate(FContactMeshSection& S, double X, double Y, double Z, double HalfY, double HalfZ, double HalfX = 0.8) { S.AddBox(FTransform(FVector(X, Y, Z)), FVector(HalfX, HalfY, HalfZ)); }
}

AContactRangeTarget::AContactRangeTarget()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetCanBeDamaged(false);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(GetRootComponent());
	Board = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Board"));
	Board->SetupAttachment(Hinge);
	Board->bUseComplexAsSimpleCollision = true;
	Holes = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Holes"));
	Holes->SetupAttachment(Hinge);
	Holes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Holes->SetCastShadow(false);
}

AContactRangeTarget* AContactRangeTarget::Spawn(UWorld* World, const FVector& Ground, float YawDeg, EContactTargetFace InFace, bool bInUp)
{
	if (!World) { return nullptr; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactRangeTarget* T = World->SpawnActor<AContactRangeTarget>(Ground, FRotator(0.f, YawDeg, 0.f), P);
	if (!T) { return nullptr; }
	T->Home = Ground;
	T->Face = InFace;
	T->BuildFace();
	T->bUp = bInUp;
	T->Tilt = bInUp ? 0.f : 1.f;
	T->Hinge->SetRelativeRotation(FRotator(T->Tilt * 88.f, 0.f, 0.f));
	T->Board->SetCollisionEnabled(bInUp ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	return T;
}

float AContactRangeTarget::CentreHeight() const { return Face == EContactTargetFace::Paper ? 130.f : (Face == EContactTargetFace::Vehicle ? 105.f : 115.f); }

void AContactRangeTarget::BuildFace()
{
	FContactMeshKit Kit;
	FContactMeshSection& Post = Kit.Section(TEXT("Int_WoodDark"));
	FContactMeshSection& Black = Kit.Section(TEXT("Int_MatteBlack"));
	if (Face == EContactTargetFace::Paper)
	{
		FContactMeshSection& White = Kit.Section(TEXT("Int_TrimWhite"));
		for (const double Y : { -44.0, 44.0 }) { Plate(Post, -3.0, Y, 90.0, 3.0, 92.0, 2.0); }
		Plate(White, 0.0, 0.0, 130.0, 50.0, 50.0);
		Disc(Black, 1.2, 130.0, 25.0);
		Disc(White, 1.5, 130.0, 15.0);
		Disc(Black, 1.8, 130.0, 13.5);
		Disc(White, 2.1, 130.0, 4.0);
	}
	else if (Face == EContactTargetFace::Vehicle)
	{
		FContactMeshSection& Paint = Kit.Section(TEXT("Obj_Paint"));
		for (const double Y : { -170.0, 0.0, 170.0 }) { Plate(Post, -4.0, Y, 90.0, 5.0, 92.0, 3.0); }
		Plate(Paint, 0.0, 0.0, 95.0, 220.0, 50.0, 1.5);
		Plate(Paint, 0.0, -20.0, 175.0, 110.0, 32.0, 1.5);
		for (const double Y : { -140.0, 140.0 }) { Disc(Black, 2.2, 50.0, 42.0); Black.AddCylinder(FTransform(FVector(0.0, Y, 50.0)), 1.6, 2.4, 42.0, 42.0, 24, true); }
	}
	else
	{
		const bool bHostile = Face == EContactTargetFace::Hostile;
		FContactMeshSection& Cloth = Kit.Section(bHostile ? TEXT("Int_RugRed") : TEXT("Int_BlanketNavy"));
		Plate(Post, -3.0, 0.0, 45.0, 4.0, 46.0, 2.0);
		Plate(Cloth, 0.0, 0.0, 106.0, 23.0, 34.0);
		Plate(Cloth, 0.0, 0.0, 143.0, 16.0, 5.0);
		Plate(Cloth, 0.0, 0.0, 159.0, 10.0, 13.0);
		if (bHostile)
		{
			// A long gun held across the chest.
			Black.AddBox(FTransform(FRotator(0.f, 0.f, 24.f), FVector(1.4, 0.0, 116.0)), FVector(0.8, 34.0, 3.2));
			Black.AddBox(FTransform(FRotator(0.f, 0.f, 24.f), FVector(1.4, 4.0, 108.0)), FVector(0.8, 3.0, 9.0));
		}
		else
		{
			// Both hands up and open.
			FContactMeshSection& White = Kit.Section(TEXT("Int_TrimWhite"));
			for (const double Y : { -30.0, 30.0 }) { Plate(Cloth, 0.0, Y, 140.0, 5.0, 26.0); Plate(White, 0.4, Y, 172.0, 6.0, 8.0); }
			Plate(White, 1.0, 0.0, 112.0, 14.0, 4.0);
		}
	}
	Board->ClearAllMeshSections();
	Kit.Build(Board, true);
	Board->SetCollisionResponseToAllChannels(ECR_Block);
	Board->SetCollisionEnabled(bUp ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Board->BodyInstance.SetPhysMaterialOverride(ContactMaterials::PhysicalFor(EContactSurface::Wood));
}

void AContactRangeTarget::SetFace(EContactTargetFace NewFace)
{
	if (NewFace == Face) { return; }
	Face = NewFace;
	ClearHits();
	BuildFace();
}

void AContactRangeTarget::SetUp(bool bNewUp)
{
	if (bNewUp == bUp) { return; }
	bUp = bNewUp;
	Board->SetCollisionEnabled(bUp ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);   // flat on the ground it is nothing to hit or trip on
}

void AContactRangeTarget::SetRail(const FVector& Direction, float HalfLengthCm, float SpeedCmS)
{
	RailDir = Direction.GetSafeNormal();
	RailHalf = HalfLengthCm;
	RailSpeed = SpeedCmS;
}

void AContactRangeTarget::MoveTo(const FVector& Ground)
{
	Home = Ground;
	SetActorLocation(Ground);
}

void AContactRangeTarget::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Want = bUp ? 0.f : 1.f;
	if (bHideWhenDown) { SetActorHiddenInGame(!bUp && Tilt > 0.35f); }
	if (Tilt != Want)
	{
		Tilt = FMath::FInterpConstantTo(Tilt, Want, DeltaSeconds, bUp ? 2.5f : 4.f);
		Hinge->SetRelativeRotation(FRotator(FMath::SmoothStep(0.f, 1.f, Tilt) * 88.f, 0.f, 0.f));
	}
	if (RailHalf > 0.f && RailSpeed > 0.f)
	{
		RailAt += RailSign * RailSpeed * DeltaSeconds;
		if (FMath::Abs(RailAt) >= RailHalf) { RailAt = FMath::Sign(RailAt) * RailHalf; RailSign = -FMath::Sign(RailAt); }
		SetActorLocation(Home + RailDir * RailAt);
	}
}

void AContactRangeTarget::TakeRound(const FVector& At, const FVector& Direction, AActor* By)
{
	if (!bUp) { return; }
	const FVector Local = GetActorTransform().InverseTransformPosition(At);
	if (Hits.Num() < 200) { Hits.Add(FVector2D(-Local.Y, Local.Z - CentreHeight())); }   // the shooter looks at the front, so the board's right is on their left
	if (UContactAudioSubsystem* A = UContactAudioSubsystem::Get(GetWorld())) { A->PlayAt(ContactAudio::ESound::BulletImpact, At, 0.8f, EContactSurface::Wood, true); }
	if (Face == EContactTargetFace::Paper) { DrawHoles(); }
	else { SetUp(false); }
	OnHit.Broadcast(this, false);
}

void AContactRangeTarget::TakeBlast(const FVector& Center, float LethalCm, AActor* By)
{
	if (!bUp || Face == EContactTargetFace::Paper) { return; }
	const FVector Middle = GetActorLocation() + FVector(0.0, 0.0, CentreHeight());
	if (FVector::Dist(Middle, Center) > LethalCm * 2.f) { return; }
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(RangeTargetBlast), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Center + FVector(0.0, 0.0, 12.0), Middle, ECC_Visibility, Q)) { return; }   // the wall took it
	SetUp(false);
	OnHit.Broadcast(this, true);
}

void AContactRangeTarget::ClearHits()
{
	Hits.Reset();
	Holes->ClearAllMeshSections();
}

void AContactRangeTarget::DrawHoles()
{
	FContactMeshKit Kit;
	FContactMeshSection& Dark = Kit.Section(TEXT("Int_MatteBlack"));
	FContactMeshSection& Rim = Kit.Section(TEXT("Int_RugRed"));
	for (const FVector2D& H : Hits)
	{
		const FTransform At(FVector(0.0, -H.X, H.Y + CentreHeight()));
		Rim.AddCylinder(At, 2.2, 2.5, 1.5, 1.5, 10, true);
		Dark.AddCylinder(At, 2.4, 2.8, 0.7, 0.7, 8, true);
	}
	Holes->ClearAllMeshSections();
	Kit.Build(Holes, false);
	Holes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

float AContactRangeTarget::GroupSizeCm(const TArray<FVector2D>& Of)
{
	double Widest = 0.0;
	for (int32 i = 0; i < Of.Num(); ++i) { for (int32 k = i + 1; k < Of.Num(); ++k) { Widest = FMath::Max(Widest, FVector2D::Distance(Of[i], Of[k])); } }
	return static_cast<float>(Widest);
}

FVector2D AContactRangeTarget::GroupCentre(const TArray<FVector2D>& Of)
{
	FVector2D Sum = FVector2D::ZeroVector;
	for (const FVector2D& H : Of) { Sum += H; }
	return Of.Num() ? Sum / Of.Num() : Sum;
}
