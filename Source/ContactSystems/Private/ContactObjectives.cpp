// CONTACT - ContactSystems: capture points, tickets, respawn waves, forward spawn. See ContactObjectives.h.

#include "ContactObjectives.h"
#include "ContactSoldier.h"
#include "ContactFactions.h"
#include "ContactSquad.h"
#include "ContactMapScenery.h"
#include "ContactLog.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace ContactObjectives
{
	FCaptureStep Step(float Control, int32 Owner, int32 Present0, int32 Present1, float Dt)
	{
		FCaptureStep Out;
		Out.Control = FMath::Clamp(Control, -1.f, 1.f);
		Out.Owner = Owner;
		if (Present0 > 0 && Present1 > 0) { Out.bContested = true; return Out; }
		const int32 N = Present0 + Present1;
		if (N <= 0 || Dt <= 0.f) { return Out; }
		const int32 Side = Present0 > 0 ? 0 : 1;
		const float Rate = (1.f + 0.25f * (FMath::Min(N, 4) - 1)) / CaptureSeconds;
		Out.Control = FMath::Clamp(Out.Control + (Side == 0 ? -1.f : 1.f) * Rate * Dt, -1.f, 1.f);
		// An owner loses the point as soon as the other side has pushed the control through the middle; a side gains it only at full control.
		if (Out.Owner == 0 && Out.Control > 0.f) { Out.Owner = -1; }
		if (Out.Owner == 1 && Out.Control < 0.f) { Out.Owner = -1; }
		if (Out.Control <= -1.f && Out.Owner != 0) { Out.Owner = 0; Out.bCaptured = true; }
		if (Out.Control >= 1.f && Out.Owner != 1) { Out.Owner = 1; Out.bCaptured = true; }
		return Out;
	}

	double NextWaveTime(double DeathTime, float WaitSeconds, float Wave)
	{
		const double Earliest = DeathTime + FMath::Max(WaitSeconds, 0.f);
		if (Wave <= 0.f) { return Earliest; }
		return FMath::CeilToDouble(Earliest / Wave) * Wave;
	}
}

namespace
{
	const TCHAR* SideName(int32 Side) { return Side == 0 ? TEXT("BLUE") : (Side == 1 ? TEXT("RED") : TEXT("NEUTRAL")); }
	FColor SideColour(int32 Side) { return Side == 0 ? FColor(90, 150, 255) : (Side == 1 ? FColor(255, 90, 80) : FColor(220, 220, 220)); }
}

// ====================================================================================================================== capture point

AContactCapturePoint::AContactCapturePoint()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(5.f);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Pole = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pole"));
	Pole->SetupAttachment(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cyl.Succeeded()) { Pole->SetStaticMesh(Cyl.Object); }
	Pole->SetRelativeLocation(FVector(0, 0, 400.f));
	Pole->SetRelativeScale3D(FVector(0.25f, 0.25f, 4.f));   // 25 cm across, 8 m tall
	Pole->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pole->SetCastShadow(false);
	Sign = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Sign"));
	Sign->SetupAttachment(Root);
	Sign->SetRelativeLocation(FVector(0, 0, 900.f));
	Sign->SetWorldSize(130.f);
	Sign->SetHorizontalAlignment(EHTA_Center);
	Sign->SetCastShadow(false);
}

void AContactCapturePoint::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactCapturePoint, PointName);
	DOREPLIFETIME(AContactCapturePoint, OwnerSide);
	DOREPLIFETIME(AContactCapturePoint, bContested);
	DOREPLIFETIME(AContactCapturePoint, ControlPct);
	DOREPLIFETIME(AContactCapturePoint, RadiusCm);
}

void AContactCapturePoint::BeginPlay()
{
	Super::BeginPlay();
	OnRep_State();
}

FString AContactCapturePoint::Describe() const
{
	const int32 Pct = FMath::Abs(static_cast<int32>(ControlPct));
	if (bContested) { return FString::Printf(TEXT("%s\ncontested"), *PointName.ToString()); }
	if (OwnerSide >= 0) { return FString::Printf(TEXT("%s\nheld by %s"), *PointName.ToString(), SideName(OwnerSide)); }
	if (Pct == 0) { return FString::Printf(TEXT("%s\nneutral"), *PointName.ToString()); }
	return FString::Printf(TEXT("%s\n%s %d%%"), *PointName.ToString(), SideName(ControlPct < 0 ? 0 : 1), Pct);
}

void AContactCapturePoint::OnRep_State()
{
	if (!Sign) { return; }
	Sign->SetText(FText::FromString(Describe()));
	Sign->SetTextRenderColor(bContested ? FColor(255, 200, 60) : SideColour(OwnerSide >= 0 ? OwnerSide : (ControlPct < 0 ? 0 : (ControlPct > 0 ? 1 : -1))));
}

void AContactCapturePoint::CountPresent(int32& OutSide0, int32& OutSide1, bool bOnlyPlayerControlled) const
{
	OutSide0 = OutSide1 = 0;
	const FVector C = GetActorLocation();
	for (TActorIterator<AContactSoldier> It(GetWorld()); It; ++It)
	{
		const AContactSoldier* S = *It;
		if (!S || S->IsHidden() || S->IsIncapacitated()) { continue; }   // inside a vehicle (hidden), dead, out cold: holds nothing
		if (bOnlyPlayerControlled) { const AController* Ctl = S->GetController(); if (!Ctl || !Ctl->IsPlayerController()) { continue; } }
		const FVector D = S->GetActorLocation() - C;
		if (D.SizeSquared2D() > FMath::Square(RadiusCm) || FMath::Abs(D.Z) > 900.0) { continue; }
		(S->GetFaction().Side == 0 ? OutSide0 : OutSide1) += 1;
	}
}

bool AContactCapturePoint::Advance(int32 Side0, int32 Side1, float Dt)
{
	const ContactObjectives::FCaptureStep R = ContactObjectives::Step(ControlExact, OwnerSide, Side0, Side1, Dt);
	ControlExact = R.Control;
	const int8 NewPct = static_cast<int8>(FMath::RoundToInt(R.Control * 100.f));
	const int8 NewOwner = static_cast<int8>(R.Owner);
	if (NewPct != ControlPct || NewOwner != OwnerSide || R.bContested != bContested)
	{
		ControlPct = NewPct; OwnerSide = NewOwner; bContested = R.bContested;
		OnRep_State();
	}
	return R.bCaptured;
}

void AContactCapturePoint::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && GetNetMode() != NM_Client)
	{
		int32 P0 = 0, P1 = 0;
		CountPresent(P0, P1, true);
		if (Advance(P0, P1, DeltaSeconds))
		{
			UE_LOG(LogContact, Display, TEXT("CONTACT: %s taken by %s"), *PointName.ToString(), SideName(OwnerSide));
			if (AContactMatchInfo* M = AContactMatchInfo::Find(GetWorld())) { M->AddTickets(OwnerSide, ContactObjectives::CaptureBonusTickets); }
		}
	}
	// The sign faces whoever looks at it.
	if (GetNetMode() != NM_DedicatedServer && Sign)
	{
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			FVector L; FRotator R; PC->GetPlayerViewPoint(L, R);
			const FVector To = L - Sign->GetComponentLocation();
			Sign->SetWorldRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)), 0.f));
		}
	}
}

// ====================================================================================================================== match

AContactMatchInfo::AContactMatchInfo()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
}

void AContactMatchInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AContactMatchInfo, Tickets);
	DOREPLIFETIME(AContactMatchInfo, Winner);
}

AContactMatchInfo* AContactMatchInfo::Find(const UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<AContactMatchInfo> It(const_cast<UWorld*>(World)); It; ++It) { return *It; }
	return nullptr;
}

AContactMatchInfo* AContactMatchInfo::SetupFor(AContactMapScenery* Map)
{
	if (!Map || !Map->HasAuthority() || !Map->GetWorld()) { return nullptr; }
	const ContactMaps::FLayout& L = ContactMaps::GetLayout(Map->Layout);
	if (!L.bMassive) { return nullptr; }
	if (AContactMatchInfo* Old = Find(Map->GetWorld())) { return Old; }
	AContactMatchInfo* M = Map->GetWorld()->SpawnActor<AContactMatchInfo>();
	if (!M) { return nullptr; }
	for (const ContactMaps::FSite& S : L.Sites)
	{
		if (S.bBase) { continue; }
		M->AddPoint(S.Name, FVector(S.At.X, S.At.Y, Map->GroundZ(S.At.X, S.At.Y)));
	}
	UE_LOG(LogContact, Display, TEXT("CONTACT: round set up with %d capture points on %s"), M->GetPoints().Num(), *Map->Layout.ToString());
	return M;
}

AContactCapturePoint* AContactMatchInfo::AddPoint(FName Name, const FVector& Where)
{
	if (!HasAuthority() || !GetWorld()) { return nullptr; }
	FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AContactCapturePoint* Pt = GetWorld()->SpawnActor<AContactCapturePoint>(Where, FRotator::ZeroRotator, P);
	if (Pt) { Pt->PointName = Name; Pt->OnRep_State(); }
	return Pt;
}

TArray<AContactCapturePoint*> AContactMatchInfo::GetPoints() const
{
	TArray<AContactCapturePoint*> Out;
	for (TActorIterator<AContactCapturePoint> It(GetWorld()); It; ++It) { Out.Add(*It); }
	return Out;
}

int32 AContactMatchInfo::PointsHeldBy(int32 Side) const
{
	int32 N = 0;
	for (const AContactCapturePoint* P : GetPoints()) { if (P->OwnerSide == Side) { ++N; } }
	return N;
}

void AContactMatchInfo::AddTickets(int32 Side, int32 N)
{
	if (!HasAuthority() || Side < 0 || Side > 1 || IsOver()) { return; }
	Tickets[Side] += N;
	if (Tickets[Side] >= ContactObjectives::TicketsToWin)
	{
		Tickets[Side] = ContactObjectives::TicketsToWin;
		Winner = static_cast<int8>(Side);
		UE_LOG(LogContact, Display, TEXT("CONTACT: round won by %s (%d to %d)"), SideName(Side), Tickets[0], Tickets[1]);
	}
}

void AContactMatchInfo::Accrue(float Dt)
{
	if (!HasAuthority() || IsOver()) { return; }
	TicketClock += Dt;
	while (TicketClock >= ContactObjectives::TicketIntervalSeconds)
	{
		TicketClock -= ContactObjectives::TicketIntervalSeconds;
		for (int32 Side = 0; Side < 2; ++Side) { AddTickets(Side, PointsHeldBy(Side)); }
	}
}

void AContactMatchInfo::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority()) { Accrue(DeltaSeconds); }
}

bool AContactMatchInfo::FindForwardSpawn(const UWorld* World, const AController* Player, int32 Side, FVector& OutWhere, FString* OutWhy)
{
	auto Why = [&](const TCHAR* T) { if (OutWhy) { *OutWhy = T; } };
	if (!World || !Player) { Why(TEXT("no player")); return false; }
	// 1. beside the squad leader, if the leader is up and about
	if (const UContactSquadSubsystem* Squads = UContactSquadSubsystem::Get(World))
	{
		if (const AContactSquadInfo* Squad = Squads->FindSquadOf(Player->PlayerState))
		{
			const APlayerState* Leader = Squad->GetLeader();
			if (Leader && Leader != Player->PlayerState)
			{
				const AContactSoldier* LS = Cast<AContactSoldier>(Leader->GetPawn());
				if (LS && !LS->IsIncapacitated() && !LS->IsHidden())
				{
					const FVector Back = -LS->GetActorForwardVector().GetSafeNormal2D();
					OutWhere = LS->GetActorLocation() + Back * 350.0 + LS->GetActorRightVector() * FMath::FRandRange(-150.0, 150.0);
					Why(TEXT("beside the squad leader"));
					return true;
				}
			}
		}
	}
	// 2. at the nearest point this side holds (the one closest to the enemy's end of the map is not known here: the nearest to where they fell is not either, so any)
	const AContactMatchInfo* M = Find(World);
	if (M)
	{
		const AContactCapturePoint* Best = nullptr; int32 N = 0;
		for (const AContactCapturePoint* P : M->GetPoints())
		{
			if (P->OwnerSide != Side || P->bContested) { continue; }
			if (!Best || FMath::RandRange(0, N) == 0) { Best = P; }   // a uniform pick among those held
			++N;
		}
		if (Best)
		{
			const double A = FMath::FRandRange(0.0, 2.0 * PI), R = FMath::FRandRange(300.0, 1200.0);
			OutWhere = Best->GetActorLocation() + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.0);
			Why(TEXT("at a point the side holds"));
			return true;
		}
	}
	Why(TEXT("at the base"));
	return false;
}
