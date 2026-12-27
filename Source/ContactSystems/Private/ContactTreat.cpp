// CONTACT - ContactSystems: treating a casualty. See ContactTreat.h.
#include "ContactTreat.h"
#include "ContactSoldier.h"
#include "ContactCarry.h"
#include "ContactLog.h"
#include "ContactRoles.h"
#include "ContactLogistics.h"
#include "ContactBuild.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

float ContactTreat::Duration(EContactTreatment Kind, bool bSelf, bool bMedic)
{
	float S = 1.f;
	switch (Kind)
	{
	case EContactTreatment::Tourniquet: S = TourniquetSeconds; break;
	case EContactTreatment::Dressing:   S = DressingSeconds; break;
	case EContactTreatment::Morphine:   S = MorphineSeconds; break;
	default: break;
	}
	if (bSelf) { S *= SelfFactor; }
	if (bMedic) { S *= MedicFactor; }
	return S;
}

const TCHAR* ContactTreat::Name(EContactTreatment Kind)
{
	switch (Kind)
	{
	case EContactTreatment::Tourniquet: return TEXT("tourniquet");
	case EContactTreatment::Dressing:   return TEXT("dressing");
	case EContactTreatment::Morphine:   return TEXT("morphine");
	default: return TEXT("nothing");
	}
}

FString ContactTreat::Describe(EContactTreatment Kind, EContactBodyRegion Region)
{
	if (Kind == EContactTreatment::Morphine) { return TEXT("morphine"); }
	return FString::Printf(TEXT("%s on the %s"), Name(Kind), LexToString(Region));
}

bool ContactTreat::Apply(FContactMedicalModel& Model, EContactTreatment Kind, EContactBodyRegion Region)
{
	switch (Kind)
	{
	case EContactTreatment::Tourniquet: return Model.ApplyTourniquet(Region);
	case EContactTreatment::Dressing:   return Model.PackWound(Region);
	case EContactTreatment::Morphine:   Model.ApplyMorphine(); return true;
	default: return false;
	}
}

AContactSoldier* ContactTreat::FindPatientNear(const AContactSoldier* Treater, float Reach)
{
	if (!Treater || !Treater->GetWorld()) { return nullptr; }
	AContactSoldier* Best = nullptr;
	float BestScore = -1.f;
	for (TActorIterator<AContactSoldier> It(Treater->GetWorld()); It; ++It)
	{
		AContactSoldier* P = *It;
		if (P == Treater || !P->Medical || P->IsHidden()) { continue; }
		const FContactMedicalModel& M = P->Medical->GetModel();
		if (M.IsDead()) { continue; }
		EContactBodyRegion R;
		if (M.NextTreatment(R) == EContactTreatment::None) { continue; }
		const FVector D = P->GetActorLocation() - Treater->GetActorLocation();
		if (FMath::Abs(D.Z) > 160.0 || FVector(D.X, D.Y, 0.0).Size() > Reach) { continue; }
		const float Score = M.GetBleedRateMlPerSec() + (M.IsConscious() ? 0.f : 5.f) - 0.001f * static_cast<float>(D.Size());
		if (Score > BestScore) { BestScore = Score; Best = P; }
	}
	return Best;
}

UContactTreatComponent::UContactTreatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(true);
}

void UContactTreatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UContactTreatComponent, RepKind);
	DOREPLIFETIME(UContactTreatComponent, RepRegion);
	DOREPLIFETIME(UContactTreatComponent, RepProgressQ);
	DOREPLIFETIME(UContactTreatComponent, RepPatient);
}

AContactSoldier* UContactTreatComponent::GetSoldier() const { return Cast<AContactSoldier>(GetOwner()); }

void UContactTreatComponent::RequestToggle()
{
	if (!GetOwner()) { return; }
	if (GetOwner()->HasAuthority()) { ServerToggle_Implementation(); }
	else { ServerToggle(); }
}

void UContactTreatComponent::ServerToggle_Implementation()
{
	if (IsTreating()) { Cancel(TEXT("stopped")); return; }
	AContactSoldier* S = GetSoldier();
	if (!S) { return; }
	AContactSoldier* Patient = ContactTreat::FindPatientNear(S, ContactTreat::ReachCm);
	if (!Patient) { Patient = S; }
	FString Why;
	if (!TryBegin(Patient, &Why))
	{
		UE_LOG(LogContact, Display, TEXT("TREAT: %s cannot treat %s: %s"), *GetNameSafe(S), *GetNameSafe(Patient), *Why);
		if (S->IsPlayerControlled()) { S->ClientNotice(Patient == S ? FString::Printf(TEXT("Nothing to treat on yourself (%s)"), *Why) : FString::Printf(TEXT("Cannot treat: %s"), *Why)); }
	}
}

bool UContactTreatComponent::NextStep(AContactSoldier* Patient)
{
	AContactSoldier* S = GetSoldier();
	if (!S || !Patient || !Patient->Medical) { return false; }
	EContactBodyRegion Region;
	const EContactTreatment Kind = Patient->Medical->GetModel().NextTreatment(Region);
	if (Kind == EContactTreatment::None) { return false; }
	RepKind = static_cast<uint8>(Kind);
	RepRegion = static_cast<uint8>(Region);
	RepPatient = Patient;
	Progress = 0.f;
	RepProgressQ = 0;
	StepSeconds = ContactTreat::Duration(Kind, Patient == S, S->GetRole() == EContactRole::Medic);
	return true;
}

bool UContactTreatComponent::TryBegin(AContactSoldier* Patient, FString* OutWhy)
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	AContactSoldier* S = GetSoldier();
	if (!S || !GetOwner()->HasAuthority()) { return Refuse(TEXT("not the server")); }
	if (IsTreating()) { return Refuse(TEXT("already treating")); }
	if (!Patient || !Patient->Medical) { return Refuse(TEXT("nobody there")); }
	if (S->IsIncapacitated() || S->IsHidden() || S->IsMantling()) { return Refuse(TEXT("you cannot act")); }
	if (S->Carry && S->Carry->IsCarrying()) { return Refuse(TEXT("your hands are full")); }
	if (S->GetVehicle()) { return Refuse(TEXT("not from a vehicle seat")); }
	if (Patient->Medical->GetModel().IsDead()) { return Refuse(TEXT("they are dead")); }
	if (Patient != S && FVector::Dist2D(Patient->GetActorLocation(), S->GetActorLocation()) > ContactTreat::ReachCm + 60.f) { return Refuse(TEXT("out of reach")); }
	if (!NextStep(Patient)) { return Refuse(TEXT("nothing to treat")); }
	if (S->Build && S->Build->MedicalSupplies <= 0 && !ContactLogistics::HasMedicalAvailable(S))
	{
		return Refuse(TEXT("no medical supplies; take some from a supply vehicle or a supply store"));
	}
	UE_LOG(LogContact, Display, TEXT("TREAT: %s begins %s on %s (%.1f s)"), *GetNameSafe(S), *ContactTreat::Describe(GetKind(), GetRegion()), *GetNameSafe(Patient), StepSeconds);
	return true;
}

void UContactTreatComponent::Cancel(const TCHAR* Why)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsTreating()) { return; }
	UE_LOG(LogContact, Display, TEXT("TREAT: %s stops: %s"), *GetNameSafe(GetOwner()), Why ? Why : TEXT("done"));
	RepKind = 0;
	RepProgressQ = 0;
	RepPatient = nullptr;
	Progress = 0.f;
}

void UContactTreatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsTreating()) { return; }
	AContactSoldier* S = GetSoldier();
	AContactSoldier* P = Cast<AContactSoldier>(RepPatient);
	if (!S || !IsValid(P) || !P->Medical) { Cancel(TEXT("patient gone")); return; }
	if (S->IsIncapacitated() || S->IsStaggering() || S->IsHidden() || S->GetVehicle()) { Cancel(TEXT("cannot go on")); return; }
	if (S->Carry && S->Carry->IsCarrying()) { Cancel(TEXT("hands full")); return; }
	if (P->IsHidden() && P != S) { Cancel(TEXT("patient taken away")); return; }
	if (P->Medical->GetModel().IsDead()) { Cancel(TEXT("the patient died")); return; }
	if (P != S && FVector::Dist2D(P->GetActorLocation(), S->GetActorLocation()) > ContactTreat::ReachCm + 80.f) { Cancel(TEXT("moved apart")); return; }
	if (FVector(S->GetVelocity().X, S->GetVelocity().Y, 0.0).Size() > ContactTreat::MaxMoveCmS) { Cancel(TEXT("moved")); return; }

	Progress += DeltaTime;
	RepProgressQ = static_cast<uint8>(FMath::Clamp(Progress / StepSeconds, 0.f, 1.f) * 255.f);
	if (Progress < StepSeconds) { return; }

	if (!ContactLogistics::ConsumeMedical(S)) { Cancel(TEXT("no medical supplies left")); return; }
	const bool bDone = ContactTreat::Apply(P->Medical->GetModel(), GetKind(), GetRegion());
	UE_LOG(LogContact, Display, TEXT("TREAT: %s finished %s on %s%s"), *GetNameSafe(S), *ContactTreat::Describe(GetKind(), GetRegion()), *GetNameSafe(P), bDone ? TEXT("") : TEXT(" (no effect)"));
	if (!bDone || !NextStep(P)) { Cancel(TEXT("done")); }
}
