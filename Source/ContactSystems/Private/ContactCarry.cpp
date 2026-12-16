// CONTACT - ContactSystems

#include "ContactCarry.h"
#include "ContactSoldier.h"
#include "ContactSoldierBody.h"
#include "ContactTestDummy.h"
#include "ContactMovementComponent.h"
#include "ContactLog.h"
#include "ContactStance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

namespace
{
	UContactSoldierBodyComponent* BodyOf(AActor* A)
	{
		if (AContactSoldier* S = Cast<AContactSoldier>(A)) { return S->SoldierBody; }
		if (AContactTestDummy* D = Cast<AContactTestDummy>(A)) { return D->SoldierBody; }
		return nullptr;
	}

	FVector LocationOfBody(AActor* A)
	{
		if (UContactSoldierBodyComponent* B = BodyOf(A)) { if (B->IsRagdoll()) { return B->GetBodyLocation(); } }
		return A->GetActorLocation();
	}

	FVector BoneOrActor(AActor* A, const TCHAR* Bone)
	{
		if (UContactSoldierBodyComponent* B = BodyOf(A))
		{
			if (B->IsRagdoll() && B->GetDriver()) { return B->GetDriver()->GetBoneLocation(Bone, EBoneSpaces::WorldSpace); }
		}
		return A->GetActorLocation();
	}

	float FeetZ(const ACharacter* C)
	{
		return static_cast<float>(C->GetActorLocation().Z - C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	}
}

bool ContactCarry::IsCasualty(const AActor* Actor)
{
	if (const AContactSoldier* S = Cast<AContactSoldier>(Actor))
	{
		return S->Medical && !S->IsHidden() && (S->Medical->IsDeadAnywhere() || S->Medical->IsUnconsciousAnywhere());
	}
	if (const AContactTestDummy* D = Cast<AContactTestDummy>(Actor))
	{
		return D->IsDown();
	}
	return false;
}

const TCHAR* ContactCarry::ModeName(EContactCarryMode Mode)
{
	switch (Mode)
	{
	case EContactCarryMode::Drag: return TEXT("drag");
	case EContactCarryMode::Shoulder: return TEXT("shoulder carry");
	default: return TEXT("none");
	}
}

AActor* ContactCarry::FindCasualtyNear(const AContactSoldier* Carrier, float Reach)
{
	if (!Carrier || !Carrier->GetWorld()) { return nullptr; }
	AActor* Best = nullptr;
	double BestD = Reach;
	auto Consider = [&](AActor* A)
	{
		if (!A || A == Carrier || !ContactCarry::IsCasualty(A)) { return; }
		if (UContactCarryComponent::FindHolder(A)) { return; }
		const FVector At = LocationOfBody(A);
		const FVector D = At - Carrier->GetActorLocation();
		if (FMath::Abs(D.Z) > 160.0) { return; }
		const double Dist = FVector(D.X, D.Y, 0.0).Size();
		if (Dist < BestD) { BestD = Dist; Best = A; }
	};
	for (TActorIterator<AContactSoldier> It(Carrier->GetWorld()); It; ++It) { Consider(*It); }
	for (TActorIterator<AContactTestDummy> It(Carrier->GetWorld()); It; ++It) { Consider(*It); }
	return Best;
}

UContactCarryComponent* UContactCarryComponent::FindHolder(const AActor* Casualty)
{
	if (!Casualty || !Casualty->GetWorld()) { return nullptr; }
	for (TActorIterator<AContactSoldier> It(Casualty->GetWorld()); It; ++It)
	{
		if (It->Carry && It->Carry->GetCarried() == Casualty && It->Carry->IsCarrying()) { return It->Carry; }
	}
	return nullptr;
}

UContactCarryComponent::UContactCarryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(true);
}

void UContactCarryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UContactCarryComponent, Carried);
	DOREPLIFETIME(UContactCarryComponent, Mode);
}

AContactSoldier* UContactCarryComponent::GetSoldier() const
{
	return Cast<AContactSoldier>(GetOwner());
}

void UContactCarryComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GetOwner() && GetOwner()->HasAuthority() && Carried) { Drop(); }
	Super::EndPlay(Reason);
}

void UContactCarryComponent::RequestToggle(bool bShoulder)
{
	AContactSoldier* S = GetSoldier();
	if (!S || S->IsIncapacitated()) { return; }
	if (GetOwner()->HasAuthority())
	{
		ServerToggle_Implementation(bShoulder);
	}
	else
	{
		ServerToggle(bShoulder);
	}
}

void UContactCarryComponent::ServerToggle_Implementation(bool bShoulder)
{
	if (IsCarrying())
	{
		Drop();
		return;
	}
	AContactSoldier* S = GetSoldier();
	if (AActor* C = ContactCarry::FindCasualtyNear(S))
	{
		FString Why;
		if (!TryPickUp(C, bShoulder ? EContactCarryMode::Shoulder : EContactCarryMode::Drag, &Why))
		{
			UE_LOG(LogContact, Display, TEXT("CARRY: %s cannot take hold of %s: %s"), *GetNameSafe(S), *GetNameSafe(C), *Why);
		}
	}
}

bool UContactCarryComponent::TryPickUp(AActor* Casualty, EContactCarryMode NewMode, FString* OutWhy)
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) { *OutWhy = Why; } return false; };
	AContactSoldier* S = GetSoldier();
	if (!S || !GetOwner()->HasAuthority()) { return Refuse(TEXT("not the server")); }
	if (NewMode == EContactCarryMode::None) { return Refuse(TEXT("no carry mode")); }
	if (IsCarrying()) { return Refuse(TEXT("already holding somebody")); }
	if (!Casualty || Casualty == S) { return Refuse(TEXT("nobody there")); }
	if (S->IsIncapacitated() || S->IsHidden()) { return Refuse(TEXT("you cannot act")); }
	if (S->GetCurrentStanceLevel() > ContactCarry::MaxCarrierStance) { return Refuse(TEXT("you are down on the ground")); }
	if (!ContactCarry::IsCasualty(Casualty)) { return Refuse(TEXT("they are not a casualty")); }
	if (FindHolder(Casualty)) { return Refuse(TEXT("somebody already has them")); }
	if (FVector::Dist2D(Casualty->GetActorLocation(), S->GetActorLocation()) > ContactCarry::ReachCm + 60.f) { return Refuse(TEXT("out of reach")); }

	Carried = Casualty;
	Mode = NewMode;
	const FVector Fwd = FRotator(0.f, S->GetActorRotation().Yaw, 0.f).Vector();
	TrailDir = -Fwd;
	S->SetAiming(false);
	Hold(Casualty, true);
	UE_LOG(LogContact, Display, TEXT("CARRY: %s takes %s by %s"), *GetNameSafe(S), *GetNameSafe(Casualty), ContactCarry::ModeName(NewMode));
	return true;
}

void UContactCarryComponent::Drop()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	AActor* C = Carried;
	Carried = nullptr;
	Mode = EContactCarryMode::None;
	if (C)
	{
		Hold(C, false);
		Release(C);
		UE_LOG(LogContact, Display, TEXT("CARRY: %s lets go of %s"), *GetNameSafe(GetOwner()), *GetNameSafe(C));
	}
}

void UContactCarryComponent::Hold(AActor* C, bool bOn)
{
	AContactSoldier* S = GetSoldier();
	if (AContactSoldier* CS = Cast<AContactSoldier>(C))
	{
		if (UCharacterMovementComponent* Move = CS->GetCharacterMovement())
		{
			if (bOn) { Move->StopMovementImmediately(); Move->DisableMovement(); }
			else if (Move->MovementMode == MOVE_None) { Move->SetMovementMode(MOVE_Falling); }   // settles onto the ground where they were put down
		}
		if (S)
		{
			CS->GetCapsuleComponent()->IgnoreActorWhenMoving(S, bOn);
			S->GetCapsuleComponent()->IgnoreActorWhenMoving(CS, bOn);
		}
	}
	else if (AContactTestDummy* D = Cast<AContactTestDummy>(C))
	{
		D->SetHeld(bOn);
	}
}

void UContactCarryComponent::Release(AActor* C)
{
	if (UContactSoldierBodyComponent* B = BodyOf(C)) { B->ClearPulls(); }
}

void UContactCarryComponent::OnRep_Carry()
{
	// Nothing to do at once: the tick poses whatever is held, and lets go of whatever stopped being held.
}

void UContactCarryComponent::ServerStep(float DeltaTime)
{
	AContactSoldier* S = GetSoldier();
	AActor* C = Carried;
	ACharacter* CC = Cast<ACharacter>(C);
	const bool bBad = !S || !IsValid(C) || !CC || !ContactCarry::IsCasualty(C) || S->IsIncapacitated() || S->IsHidden()
		|| S->GetCurrentStanceLevel() > ContactCarry::MaxCarrierStance + 0.8f;
	if (bBad)
	{
		Drop();
		return;
	}

	const FVector P = S->GetActorLocation();
	const float Feet = FeetZ(S);
	const float HH = CC->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FVector Target;
	FRotator Rot;
	if (Mode == EContactCarryMode::Drag)
	{
		// The body trails the way the carrier is going: it swings round behind when the carrier turns.
		FVector V = S->GetVelocity();
		V.Z = 0.0;
		if (V.Size() > 35.0)
		{
			const FVector Want = -V.GetSafeNormal();
			const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(TrailDir, Want), -1.0, 1.0));
			const double Step = FMath::DegreesToRadians(150.0) * DeltaTime;
			const double Alpha = Angle > 1e-4 ? FMath::Clamp(Step / Angle, 0.0, 1.0) : 1.0;
			TrailDir = FMath::Lerp(TrailDir, Want, Alpha).GetSafeNormal2D();
			if (TrailDir.IsNearlyZero()) { TrailDir = Want; }
		}
		Target = FVector(P.X + TrailDir.X * ContactCarry::DragTrailCm, P.Y + TrailDir.Y * ContactCarry::DragTrailCm, Feet + HH + 1.f);
		Rot = FRotator(0.f, (-TrailDir).Rotation().Yaw, 0.f);   // head toward the carrier
	}
	else
	{
		Target = P + FVector(0.0, 0.0, 6.0);
		Rot = FRotator(0.f, S->GetActorRotation().Yaw + 90.f, 0.f);
	}
	CC->SetActorLocationAndRotation(Target, Rot, Mode == EContactCarryMode::Drag, nullptr, ETeleportType::None);
}

void UContactCarryComponent::PoseCasualty(AActor* C, float DeltaTime)
{
	AContactSoldier* S = GetSoldier();
	UContactSoldierBodyComponent* Body = BodyOf(C);
	if (!S || !Body || !Body->IsRagdoll()) { return; }
	const FVector P = S->GetActorLocation();
	const float Feet = FeetZ(S);
	const FRotator Yaw(0.f, S->GetActorRotation().Yaw, 0.f);
	if (Mode == EContactCarryMode::Drag)
	{
		FVector Dir = FVector(C->GetActorLocation().X - P.X, C->GetActorLocation().Y - P.Y, 0.0).GetSafeNormal();
		if (Dir.IsNearlyZero()) { Dir = TrailDir; }
		// The shoulders ride about waist height in the carrier's hands, the head a little higher; the legs trail on the ground.
		Body->SetPull(0, TEXT("spine_03"), FVector(P.X + Dir.X * 62.f, P.Y + Dir.Y * 62.f, Feet + 38.f), 60.f, 4000.f);
		Body->SetPull(1, TEXT("head"), FVector(P.X + Dir.X * 40.f, P.Y + Dir.Y * 40.f, Feet + 48.f), 40.f, 3000.f);
	}
	else
	{
		// Draped across both shoulders, head down one side and legs down the other.
		const FVector Right = Yaw.RotateVector(FVector(0.0, 1.0, 0.0));
		Body->SetPull(0, TEXT("spine_03"), P - Right * 22.f + FVector(0.0, 0.0, 66.0), 90.f, 6000.f);
		Body->SetPull(1, TEXT("pelvis"), P + Right * 24.f + FVector(0.0, 0.0, 70.0), 90.f, 6000.f);
	}
}

void UContactCarryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AContactSoldier* S = GetSoldier();
	if (!S) { return; }

	if (GetOwner()->HasAuthority() && Carried) { ServerStep(DeltaTime); }

	const bool bHolding = IsCarrying();
	Blend = FMath::FInterpTo(Blend, bHolding ? 1.f : 0.f, DeltaTime, 7.f);
	if (UContactMovementComponent* Move = S->GetContactMovement())
	{
		Move->Modifiers.CarrySpeedScale = !bHolding ? 1.f : (Mode == EContactCarryMode::Drag ? ContactCarry::DragSpeedScale : ContactCarry::ShoulderSpeedScale);
	}

	// Cosmetic, on every machine: pose the casualty's body in the carrier's hands, or let a body that is no longer held go.
	if (bHolding)
	{
		LastCasualty = Carried;
		if (GetNetMode() != NM_DedicatedServer) { PoseCasualty(Carried, DeltaTime); }
	}
	else if (LastCasualty.IsValid())
	{
		Release(LastCasualty.Get());
		LastCasualty.Reset();
	}
}

void UContactCarryComponent::BuildPose(FContactActionPose& Out) const
{
	AContactSoldier* S = GetSoldier();
	if (!S || Blend < 0.01f || !Carried) { return; }
	Out.Reset();
	Out.Alpha = Blend;
	Out.bFreezeLocomotion = false;
	const FVector P = S->GetActorLocation();
	const float Reach = 105.f;
	auto Reachable = [&](const FVector& Point)
	{
		const double Dist = FVector::Dist(Point, P + FVector(0.0, 0.0, 40.0));
		return FMath::Clamp(static_cast<float>((Reach - Dist) / 25.0), 0.f, 1.f);
	};
	AActor* C = Carried;
	if (Mode == EContactCarryMode::Drag)
	{
		Out.HandWorld[0] = BoneOrActor(C, TEXT("upperarm_l"));
		Out.HandWorld[1] = BoneOrActor(C, TEXT("upperarm_r"));
		Out.LeanDeg = -9.f;   // leaning back into the weight
	}
	else
	{
		Out.HandWorld[0] = BoneOrActor(C, TEXT("upperarm_l"));
		Out.HandWorld[1] = BoneOrActor(C, TEXT("thigh_r"));
		Out.LeanDeg = 7.f;    // bent under it
	}
	for (int32 h = 0; h < 2; ++h)
	{
		Out.HandAlpha[h] = Reachable(Out.HandWorld[h]);
		Out.GripCurl[h] = 0.75f;
	}
}
