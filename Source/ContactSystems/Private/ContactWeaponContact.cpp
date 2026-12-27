// CONTACT - ContactSystems: a held weapon meeting the world. See ContactWeaponContact.h.

#include "ContactWeaponContact.h"
#include "ContactVehicle.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

namespace
{
	constexpr float kSkinCm = 0.6f;          // daylight kept between the weapon and what it touches
	constexpr float kBoreRadius = 2.2f;
	constexpr float kOutlineRadius = 1.6f;
	constexpr float kHandRadius = 4.f;
	constexpr float kLeadSeconds = 0.17f;    // sees a wall coming this long before the body gets there: about what it takes to bring a rifle in
	constexpr float kSideLeadSeconds = 0.34f;
	constexpr float kTurnLeadSeconds = 0.12f;
	constexpr float kFastestPushed = 7.f;   // whole movements a second, with being pushed out of something on top
	constexpr float kFastestIn = 6.5f;       // whole movements a second: quick hands, not a jump
	constexpr float kNowhere = 2.f;

	FCollisionObjectQueryParams SolidThings()
	{
		FCollisionObjectQueryParams O;
		O.AddObjectTypesToQuery(ECC_WorldStatic);
		O.AddObjectTypesToQuery(ECC_WorldDynamic);
		O.AddObjectTypesToQuery(ECC_PhysicsBody);
		O.AddObjectTypesToQuery(ECC_Vehicle);
		O.AddObjectTypesToQuery(ECC_Destructible);
		O.AddObjectTypesToQuery(AContactVehicle::WeaponSolidChannel);
		return O;
	}

	/** Trigger volumes, people and loose rubble do not stop a weapon. */
	bool StopsAWeapon(const UPrimitiveComponent* C)
	{
		if (!C) { return false; }
		if (C->GetCollisionObjectType() == AContactVehicle::WeaponSolidChannel) { return true; }
		const AActor* Owner = C->GetOwner();
		if (Owner && Owner->IsA<ACharacter>()) { return false; }
		if (const AContactVehicle* Vehicle = Cast<AContactVehicle>(Owner); Vehicle && Vehicle->IsWeaponSolid()) { return false; }   // its drawn hull counts, not the box it drives with
		if (C->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block && C->GetCollisionResponseToChannel(ECC_WorldStatic) != ECR_Block) { return false; }
		return !(C->IsSimulatingPhysics() && C->Bounds.SphereRadius < 35.f);
	}

	struct FTuck
	{
		FVector Grip;            // world
		double Pitch, Yaw;       // of the barrel, from the way the chest faces
		double YawFrom;          // how far in it has to be before it starts to turn aside
	};

	/**
	 * Where the weapon ends up when it is held right in. Way is a position along down (0) - left (1) - up (2), and anything between: the barrel's angle to
	 * the side follows from its size and how far it is tipped, so that it stays beside the body and never swings out in front on its way from one to another.
	 */
	FTuck Tucked(const FContactGunShape& Shape, const FContactGunHolder& H, float Way)
	{
		static const FVector Long[] = { FVector(11.0, 13.0, -27.0), FVector(13.0, 11.0, -25.0), FVector(13.0, 10.0, -25.0) };
		static const FVector Short[] = { FVector(16.0, 5.0, -27.0), FVector(18.0, 6.0, -15.0), FVector(17.0, 6.0, -17.0) };
		const FVector* Table = Shape.bSidearm ? Short : Long;
		const int32 I = FMath::Clamp(FMath::FloorToInt(Way), 0, 1);
		const double U = FMath::Clamp(static_cast<double>(Way) - I, 0.0, 1.0);
		FVector At = FMath::Lerp(Table[I], Table[I + 1], U);
		At.X = FMath::Min(At.X, FMath::Max(9.0, static_cast<double>(H.Radius) - 13.0));
		const double GripZ = FMath::Max(H.ChestZ + At.Z, H.FloorZ + 11.0);
		const double Length = FMath::Max(8.f, Shape.FrontX - static_cast<float>(Shape.Grip.X));
		const double Room = FMath::Max(3.0, H.Radius - At.X - 5.0);
		// Muzzle to the ground as steeply as the height of the grip allows: kneeling or lying there is less room under it.
		const double Down = -FMath::Min(Shape.bSidearm ? 50.0 : 76.0, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((GripZ - H.FloorZ - 8.0) / Length, 0.0, 1.0))));
		const double Level = FMath::Max(-14.0, Down);
		const double Pitch = I == 0 ? FMath::Lerp(Down, Level, U) : FMath::Lerp(Level, 70.0, U);
		// How far out in front its farthest part would be if it were tipped like this and pointed straight ahead (muzzle down, that may well be the scope).
		const double C = FMath::Cos(FMath::DegreesToRadians(Pitch)), S = FMath::Sin(FMath::DegreesToRadians(Pitch));
		double Out = 1.0;
		for (const FContactGunProbe& P : Shape.Probes)
		{
			for (const FVector& End : { P.From, P.To }) { Out = FMath::Max(Out, (End.X - Shape.Grip.X) * C - (End.Z - Shape.Grip.Z) * S); }
		}
		const double Aside = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Room / Out, 0.0, 1.0)));
		FTuck Out2;
		Out2.Grip = FVector(H.Axis.X, H.Axis.Y, 0.0) + H.Yaw.RotateVector(FVector(At.X, At.Y, 0.0));
		Out2.Grip.Z = GripZ;
		Out2.Pitch = Pitch;
		Out2.Yaw = -FMath::Clamp(Aside, 8.0, 80.0);
		// Lowered, it dips straight down first and only then comes across the body: beside the edge of a wall there is no room to swing it sideways.
		const double Steep = FMath::Clamp((-Pitch - 14.0) / 30.0, 0.0, 1.0);
		Out2.YawFrom = I == 0 ? 0.25 * Steep : 0.0;
		return Out2;
	}
}

void FContactGunShape::Build(const TArray<FVector>& Points, const FVector& RightGrip, const FVector& LeftGrip, const FVector& Muzzle, bool bIsSidearm)
{
	Probes.Reset();
	Grip = RightGrip;
	bSidearm = bIsSidearm;
	FrontX = static_cast<float>(Muzzle.X);
	RearX = static_cast<float>(RightGrip.X) - (bSidearm ? 4.f : 24.f);
	double RearZ = Muzzle.Z - 3.0;
	for (const FVector& P : Points) { FrontX = FMath::Max(FrontX, static_cast<float>(P.X)); RearX = FMath::Min(RearX, static_cast<float>(P.X)); }

	constexpr double Slice = 2.0;
	const int32 Num = FMath::Clamp(FMath::CeilToInt((FrontX - Grip.X) / Slice), 1, 200);
	TArray<double> Top, Bottom;
	Top.Init(Muzzle.Z, Num);
	Bottom.Init(Muzzle.Z, Num);
	double RearSum = 0.0; int32 RearCount = 0;
	for (const FVector& P : Points)
	{
		if (P.X < RearX + 3.0) { RearSum += P.Z; ++RearCount; }
		const int32 I = FMath::FloorToInt((P.X - Grip.X) / Slice);
		if (I < 0 || I >= Num) { continue; }
		Top[I] = FMath::Max(Top[I], P.Z);
		Bottom[I] = FMath::Min(Bottom[I], P.Z);
	}
	if (RearCount > 0) { RearZ = RearSum / RearCount; }
	if (!bSidearm)
	{
		// The support hand is part of what has to fit.
		for (int32 I = 0; I < Num; ++I)
		{
			const double X = Grip.X + (I + 0.5) * Slice;
			if (X > LeftGrip.X - 6.0 && X < LeftGrip.X + 5.0) { Bottom[I] = FMath::Min(Bottom[I], LeftGrip.Z - 3.5); }
		}
	}

	Probes.Add({ FVector(Grip.X, 0.0, Muzzle.Z), FVector(FMath::Max(Grip.X + 1.0, static_cast<double>(FrontX) - kBoreRadius), 0.0, Muzzle.Z), kBoreRadius, true });
	Probes.Add({ FVector(Grip.X, 0.0, FMath::Lerp(Grip.Z, Muzzle.Z, 0.5)), FVector(FMath::Min(Grip.X - 1.0, static_cast<double>(RearX) + 2.4), 0.0, RearZ), 2.4f, false });

	// What stands above the barrel (a scope, a front sight) and hangs below it (a magazine, a foregrip): runs of about the same height.
	struct FRun { int32 A, B; double Z; };
	for (const double Side : { 1.0, -1.0 })
	{
		const TArray<double>& Edge = Side > 0.0 ? Top : Bottom;
		TArray<FRun> Runs;
		for (int32 I = 0; I < Num; ++I)
		{
			const double Out = (Edge[I] - Muzzle.Z) * Side;
			if (Out < kBoreRadius + 0.6) { continue; }
			if (Runs.Num() > 0 && Runs.Last().B == I - 1 && FMath::Abs(Runs.Last().Z - Out) < 3.0) { Runs.Last().B = I; Runs.Last().Z = FMath::Max(Runs.Last().Z, Out); }
			else { Runs.Add({ I, I, Out }); }
		}
		while (Runs.Num() > 4)
		{
			// Too many steps to sweep each frame: join the neighbours that differ least.
			int32 Best = 0;
			for (int32 I = 1; I + 1 < Runs.Num(); ++I) { if (FMath::Abs(Runs[I].Z - Runs[I + 1].Z) < FMath::Abs(Runs[Best].Z - Runs[Best + 1].Z)) { Best = I; } }
			Runs[Best].B = Runs[Best + 1].B;
			Runs[Best].Z = FMath::Max(Runs[Best].Z, Runs[Best + 1].Z);
			Runs.RemoveAt(Best + 1);
		}
		for (const FRun& R : Runs)
		{
			const double Z = Muzzle.Z + Side * (R.Z - kOutlineRadius);
			const double A = Grip.X + R.A * Slice, B = FMath::Min(Grip.X + (R.B + 1) * Slice, static_cast<double>(FrontX)) - kOutlineRadius;
			Probes.Add({ FVector(A, 0.0, Z), FVector(FMath::Max(A + 0.5, B), 0.0, Z), kOutlineRadius, false });
		}
	}
	bValid = true;
}

/** One free pose and everything needed to ask whether some displacement of it is clear; Ahead is the same a moment later, and half way there. */
struct FContactWeaponContact::FQuery
{
	const UWorld* World = nullptr;
	const FContactGunShape* Shape = nullptr;
	FTransform Free, AheadFree[2];
	FContactGunHolder Holder, AheadHolder[2];
	int32 Ahead = 0;
	FCollisionQueryParams Params;
	FCollisionObjectQueryParams Objects;

	void LookAhead(const FVector& Move, double TurnDeg)
	{
		for (int32 i = 0; i < Ahead; ++i)
		{
			const double Part = static_cast<double>(i + 1) / Ahead;
			const FQuat Swing(FVector::UpVector, FMath::DegreesToRadians(TurnDeg * Part));
			AheadHolder[i] = Holder;
			AheadHolder[i].Yaw = Swing * Holder.Yaw;
			AheadHolder[i].Axis = Holder.Axis + Move * Part;
			AheadFree[i] = FTransform((Swing * Free.GetRotation()).GetNormalized(), AheadHolder[i].Axis + Swing.RotateVector(Free.GetLocation() - Holder.Axis), Free.GetScale3D());
		}
	}

	/** Leaves only things that stop a weapon to be hit. False when there is nothing anywhere near. */
	bool Gather()
	{
		Params.bTraceComplex = true;   // the surface that is drawn, which is also what stops bullets
		Objects = SolidThings();
		const float Reach = Shape->FrontX - static_cast<float>(Shape->Grip.X) + 14.f;
		const FVector Grip = Free.TransformPosition(Shape->Grip);
		const FVector Far = Ahead > 0 ? AheadFree[Ahead - 1].TransformPosition(Shape->Grip) : Grip;
		TArray<FOverlapResult> Near;
		World->OverlapMultiByObjectType(Near, (Grip + Far) * 0.5, FQuat::Identity, Objects, FCollisionShape::MakeSphere(Reach + static_cast<float>(FVector::Dist(Grip, Far)) * 0.5f), Params);
		bool bAny = false;
		for (const FOverlapResult& O : Near)
		{
			UPrimitiveComponent* C = O.GetComponent();
			if (StopsAWeapon(C)) { bAny = true; }
			else if (C) { Params.AddIgnoredComponent(C); }
		}
		return bAny;
	}

	bool Open(const FVector& From, const FVector& To, float Radius, bool bMeetsFloor) const
	{
		FHitResult Hit;
		if (!World->SweepSingleByObjectType(Hit, From, To, FQuat::Identity, Objects, FCollisionShape::MakeSphere(Radius), Params)) { return true; }
		return !bMeetsFloor && Hit.ImpactNormal.Z > 0.7;
	}

	bool ClearAt(const FTransform& Gun, const FContactGunHolder& H) const
	{
		const FVector Grip = Gun.TransformPosition(Shape->Grip);
		if (!Open(FVector(H.Axis.X, H.Axis.Y, Grip.Z), Grip, kHandRadius, false)) { return false; }
		for (const FContactGunProbe& P : Shape->Probes)
		{
			if (!Open(Gun.TransformPosition(P.From), Gun.TransformPosition(P.To), P.Radius + kSkinCm, P.bMeetsFloor)) { return false; }
		}
		return true;
	}
};

FTransform FContactWeaponContact::PlaceAlong(const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, float InWay, float T)
{
	if (T <= 0.f) { return Free; }
	T = FMath::Min(T, 1.f);
	// Touched, it first gives straight back into the shoulder, as far as there is room between the grip and the body; then it is turned away and brought in.
	const FVector Grip = Free.TransformPosition(Shape.Grip);
	const double Ahead = FVector::DotProduct(Grip - Holder.Axis, Holder.Yaw.GetForwardVector());
	const double Back = Shape.bSidearm ? FMath::Clamp(Ahead - 11.0, 0.0, 10.0) * FMath::SmoothStep(0.f, 0.5f, T) : FMath::Clamp(Ahead - 11.0, 0.0, 7.0) * FMath::SmoothStep(0.f, 0.3f, T);
	const double Turn = FMath::Clamp((T - 0.06) / 0.94, 0.0, 1.0);
	const FTuck In = Tucked(Shape, Holder, InWay);
	const double Tip = FMath::Min(1.0, Turn / (1.0 - 0.5 * In.YawFrom));
	const double Across = In.YawFrom > 0.0 ? FMath::SmoothStep(In.YawFrom, 1.0, Turn) : Turn;
	const FQuat Aside(FVector::UpVector, FMath::DegreesToRadians(In.Yaw * Across));
	const FQuat Rot = (Aside * FQuat::Slerp(Free.GetRotation(), Holder.Yaw * FRotator(In.Pitch, 0.0, 0.0).Quaternion(), Tip)).GetNormalized();
	const FVector Hand = FMath::Lerp(Grip - Free.GetUnitAxis(EAxis::X) * Back, In.Grip, Turn);
	return FTransform(Rot, Hand - Rot.RotateVector(Shape.Grip * Free.GetScale3D()), Free.GetScale3D());
}

bool FContactWeaponContact::IsClear(const FQuery& Q, float InWay, float T)
{
	if (!Q.ClearAt(PlaceAlong(*Q.Shape, Q.Free, Q.Holder, InWay, T), Q.Holder)) { return false; }
	for (int32 i = 0; i < Q.Ahead; ++i)
	{
		if (!Q.ClearAt(PlaceAlong(*Q.Shape, Q.AheadFree[i], Q.AheadHolder[i], InWay, T), Q.AheadHolder[i])) { return false; }
	}
	return true;
}

float FContactWeaponContact::Need(const FQuery& Q, EContactGunWay InWay, float Hint)
{
	const float W = static_cast<float>(InWay);
	// The answer is nearly always close to the last one, so look there first.
	constexpr float Step = 0.12f;
	float Lo = FMath::Clamp(Hint - 0.03f, 0.f, 1.f), Hi = Lo;
	if (IsClear(Q, W, Lo))
	{
		while (Lo > 0.f)
		{
			Hi = Lo;
			Lo = FMath::Max(0.f, Lo - Step);
			if (!IsClear(Q, W, Lo)) { break; }
			if (Lo <= 0.f) { return 0.f; }
		}
		if (Hi <= 0.f) { return 0.f; }
	}
	else
	{
		do
		{
			if (Lo >= 1.f) { return kNowhere; }
			Hi = FMath::Min(1.f, FMath::Max(Lo, Hi) + Step);
			if (IsClear(Q, W, Hi)) { break; }
			Lo = Hi;
		} while (true);
	}
	for (int32 i = 0; i < 5; ++i)
	{
		const float Mid = 0.5f * (Lo + Hi);
		if (IsClear(Q, W, Mid)) { Hi = Mid; } else { Lo = Mid; }
	}
	return Hi;
}

float FContactWeaponContact::WayBack(const FQuery& Q, float InWay, float From)
{
	while (From > 0.f)
	{
		const float Next = FMath::Max(0.f, From - 0.08f);
		if (!IsClear(Q, InWay, Next)) { break; }
		From = Next;
	}
	return From;
}

bool FContactWeaponContact::CanSwing(const FQuery& Q, float From, float To, float T)
{
	if (T < 0.05f) { return true; }
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(FMath::Abs(To - From) / 0.34f));
	for (int32 i = 1; i <= Steps; ++i) { if (!Q.ClearAt(PlaceAlong(*Q.Shape, Q.Free, Q.Holder, FMath::Lerp(From, To, static_cast<float>(i) / Steps), T), Q.Holder)) { return false; } }
	// Nor may the gap have closed by the time it gets there.
	if (Q.Ahead > 0 && !IsClear(Q, FMath::Lerp(From, To, 0.5f), T)) { return false; }
	return true;
}

float FContactWeaponContact::Cost(const FQuery& Q, EContactGunWay InWay, float T)
{
	// The least turning wins, and lowering it is what a person does unless something else is plainly easier. Lowered it always all but fits.
	static const float Taste[Ways] = { 1.f, 2.1f, 2.1f };
	if (T > 1.f) { return InWay == EContactGunWay::Down ? 1.3f * Cost(Q, InWay, 1.f) : 1.e6f; }
	const FQuat To = PlaceAlong(*Q.Shape, Q.Free, Q.Holder, static_cast<float>(InWay), T).GetRotation();
	return (3.f + FMath::RadiansToDegrees(static_cast<float>(Q.Free.GetRotation().AngularDistance(To)))) * Taste[static_cast<int32>(InWay)];
}

void FContactWeaponContact::Smooth(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f) { return; }
	if (Wanted > Amount)
	{
		// Pushed, it gives at once, as fast as hands move.
		Speed = 0.f;
		Amount += FMath::Min((Wanted - Amount) * (1.f - FMath::Exp(-32.f * DeltaSeconds)), kFastestIn * DeltaSeconds);
	}
	else
	{
		// Let go, it is brought back up by hand: starting and stopping gently.
		constexpr float Omega = 11.f;
		const float X = Amount - Wanted, E = FMath::Exp(-Omega * DeltaSeconds), K = (Speed + Omega * X) * DeltaSeconds;
		Speed = (Speed - Omega * K) * E;
		Amount = Wanted + FMath::Max(0.f, (X + K) * E);
	}
	if (Wanted <= 0.f && Amount < 0.004f) { Amount = 0.f; Speed = 0.f; }
	const float To = static_cast<float>(Way);
	Lean = Amount < 0.02f ? To : Lean + FMath::Clamp((To - Lean) * (1.f - FMath::Exp(-12.f * DeltaSeconds)), -7.f * DeltaSeconds, 7.f * DeltaSeconds);
	if (FMath::Abs(Lean - To) < 0.002f) { Lean = To; }
}

void FContactWeaponContact::Release(float DeltaSeconds)
{
	Wanted = 0.f;
	RethinkIn = 0.f;
	if (Amount > 0.f) { Smooth(DeltaSeconds); }
}

void FContactWeaponContact::Update(UWorld* World, const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, const FVector& Velocity, float YawRateDegS,
	const FCollisionQueryParams& Ignore, float DeltaSeconds, bool bSnap)
{
	if (!World || !Shape.bValid) { Release(DeltaSeconds); return; }
	FQuery Q;
	Q.World = World; Q.Shape = &Shape; Q.Free = Free; Q.Holder = Holder; Q.Params = Ignore;
	Q.Holder.Radius = FMath::Min(Holder.Radius, Room);
	FVector Move = FVector(Velocity.X, Velocity.Y, 0.0) * kLeadSeconds;
	{
		// Stepping sideways towards the edge of something it needs longer: on its way in the muzzle comes across, towards that edge.
		const FVector Right = Holder.Yaw.GetRightVector();
		const double Side = FMath::Abs(FVector::DotProduct(Velocity, Right));
		const double Lead = FMath::Max(Side * kLeadSeconds, FMath::Min(Side * kSideLeadSeconds, 38.0));
		Move += Right * (FMath::Sign(FVector::DotProduct(Velocity, Right)) * (Lead - Side * kLeadSeconds));
	}
	const double Turn = FMath::Clamp(YawRateDegS, -500.f, 500.f) * kTurnLeadSeconds;
	const bool bFar = Move.SizeSquared() > FMath::Square(12.0) || FMath::Abs(Turn) > 12.0;
	Q.Ahead = bFar ? 2 : (Move.SizeSquared() > 1.0 || FMath::Abs(Turn) > 1.0) ? 1 : 0;
	Q.LookAhead(Move, Turn);
	if (!Q.Gather()) { Room = Holder.Radius; Release(DeltaSeconds); return; }
	{
		// Most things stop the body at its own width. A few are drawn fatter than what stops it (a van bulges over the box it drives with), and leave less.
		FHitResult Hit;
		const FVector From(Holder.Axis.X, Holder.Axis.Y, Free.TransformPosition(Shape.Grip).Z);
		const bool bHit = World->SweepSingleByObjectType(Hit, From, From + Holder.Yaw.GetForwardVector() * Holder.Radius, FQuat::Identity, Q.Objects, FCollisionShape::MakeSphere(3.f), Q.Params);
		const float Found = bHit && !Hit.bStartPenetrating ? FMath::Clamp(Hit.Distance + 3.f, 16.f, Holder.Radius) : Holder.Radius;
		Room = bSnap ? Found : FMath::FInterpTo(FMath::Min(Room, Holder.Radius), Found, DeltaSeconds, Found < Room ? 30.f : 10.f);
		Q.Holder.Radius = Room;
		Q.LookAhead(Move, Turn);
	}
	// The body stops at the wall itself, so do not imagine it farther than it can go. Along a wall it slides. From the knee up: a low wall stops it too.
	auto AsFarAsItGoes = [&](const FVector& Step)
	{
		const float R = FMath::Max(8.f, Q.Holder.Radius);
		const float Top = Holder.ChestZ + R, Knee = FMath::Min(Holder.FloorZ + 42.f, Top - 2.f * R);
		const FVector From(Holder.Axis.X, Holder.Axis.Y, 0.5f * (Top + Knee));
		FHitResult Hit;
		if (!World->SweepSingleByObjectType(Hit, From, From + Step, FQuat::Identity, Q.Objects, FCollisionShape::MakeCapsule(R, 0.5f * (Top - Knee)), Q.Params)) { return Step; }
		const double Reached = Hit.bStartPenetrating ? 0.0 : static_cast<double>(Hit.Time);
		const FVector Rest = Step * (1.0 - Reached);
		const FVector N = FVector(Hit.Normal.X, Hit.Normal.Y, 0.0).GetSafeNormal();
		return Step * Reached + (Rest - N * FMath::Min(0.0, FVector::DotProduct(Rest, N)));
	};
	const FVector Going = Move;
	if (Q.Ahead > 0 && Move.SizeSquared() > 1.0)
	{
		Move = AsFarAsItGoes(Going);
		Q.LookAhead(Move, Turn);
	}

	RethinkIn -= DeltaSeconds;
	if (IsClear(Q, static_cast<float>(Way), 0.f)) { Wanted = 0.f; }
	else
	{
		const bool bFresh = Wanted <= 0.f && Amount < 0.05f;
		if (bFresh) { Way = EContactGunWay::Down; }
		if (bFresh && Q.Ahead > 0 && !bSnap)
		{
			// Which way is chosen by where the person is going, not by the first touch: over a low wall it goes up, at a high one down.
			FQuery Far = Q;
			Far.Ahead = 2;
			Far.LookAhead(AsFarAsItGoes(Going * 2.2), Turn);
			float Best = 1.e9f;
			for (int32 i = 0; i < Ways; ++i)
			{
				const float C = Cost(Far, static_cast<EContactGunWay>(i), Need(Far, static_cast<EContactGunWay>(i), 0.3f));
				if (C < Best) { Best = C; Way = static_cast<EContactGunWay>(i); }
			}
			RethinkIn = 0.15f;
		}
		float Now = Need(Q, Way, FMath::Max(Wanted, 0.05f));
		// A little was enough and suddenly it takes a lot: this way leads into something (the top of a low wall it was dipping towards).
		const bool bWorse = Now > Wanted + 0.2f && Amount < 0.5f;
		if ((bFresh && RethinkIn <= 0.f) || (bWorse && !bFresh) || Now > 1.f || RethinkIn <= 0.f)
		{
			RethinkIn = 0.15f;
			const float Current = Cost(Q, Way, Now);
			float Best = bFresh || bWorse || Now > 1.f ? Current : Current * 0.7f;   // it takes something plainly better to change its mind half way
			const EContactGunWay Was = Way;
			for (int32 i = 0; i < Ways; ++i)
			{
				const EContactGunWay Other = static_cast<EContactGunWay>(i);
				if (Other == Was || (Other != EContactGunWay::Down && Amount > 0.5f && Now <= 1.f)) { continue; }   // half way in is too late to think of something else
				if (!CanSwing(Q, Lean, static_cast<float>(i), Amount)) { continue; }
				const float N = Need(Q, Other, FMath::Clamp(Now, 0.05f, 0.6f));
				const float C = Cost(Q, Other, N);
				if (C < Best) { Best = C; Way = Other; Now = N; }
			}
		}
		if (Now > 1.f) { Way = EContactGunWay::Down; Now = 1.f; }   // no room at all: as tight as it goes
		Wanted = Now;
	}
	const bool bSwinging = FMath::Abs(Lean - static_cast<float>(Way)) > 0.1f && Amount > 0.05f;
	if (bSwinging && !bSnap) { Wanted = FMath::Max(Wanted, Amount); }   // it is swung over held in, and only then let out
	if (bSnap)
	{
		// Just taken in hand (after a climb, say): it is not moved there from anywhere.
		Amount = Wanted;
		Speed = 0.f;
		Lean = static_cast<float>(Way);
		return;
	}
	const float WasAmount = Amount, WasLean = Lean;
	Smooth(DeltaSeconds);
	Q.Ahead = 0;
	if (IsClear(Q, Lean, Amount)) { CaughtFor = 0.f; return; }
	if (Amount < WasAmount)
	{
		// There is room for it where it is going, but something stands between here and there (the edge of a wall it was lowered behind). It waits on this
		// side of that, and is brought round another way.
		CaughtFor += DeltaSeconds;
		if (CaughtFor > 0.8f) { return; }   // nothing for it: better a moment through a corner than a weapon that never comes up again
		Speed = 0.f;
		if (CaughtFor > 0.05f && RethinkIn <= 0.f)
		{
			RethinkIn = 0.15f;
			float Best = WasAmount - 0.1f;
			for (int32 i = 0; i < Ways; ++i)
			{
				const float N = i != static_cast<int32>(Way) && CanSwing(Q, WasLean, static_cast<float>(i), WasAmount) ? WayBack(Q, static_cast<float>(i), WasAmount) : 1.f;
				if (N < Best) { Best = N; Way = static_cast<EContactGunWay>(i); }
			}
		}
		if (IsClear(Q, Lean, WasAmount))
		{
			float In = Amount, Clear = WasAmount;
			for (int32 i = 0; i < 4; ++i)
			{
				const float Mid = 0.5f * (In + Clear);
				if (IsClear(Q, Lean, Mid)) { Clear = Mid; } else { In = Mid; }
			}
			Amount = Clear;
			return;
		}
		if (IsClear(Q, WasLean, WasAmount)) { Lean = WasLean; Amount = WasAmount; return; }
		Amount = WasAmount;
	}

	// Swinging it over from one way to another would take it through something: it waits where it was for that to pass.
	if (Lean != WasLean && IsClear(Q, WasLean, Amount)) { Lean = WasLean; return; }

	// Whatever the smoothing left inside something is pushed out now, exactly as far as it takes, but never faster than hands could.
	const float Most = FMath::Min(1.f, FMath::Max(Amount, WasAmount + kFastestPushed * DeltaSeconds));
	if (Lean != WasLean && IsClear(Q, WasLean, Most)) { Lean = WasLean; }
	if (Amount >= Most) { return; }
	float Lo = Amount, Hi = Amount;
	bool bFound = false;
	for (int32 i = 0; i < 5 && Hi < Most && !bFound; ++i)
	{
		Lo = Hi;
		Hi = FMath::Min(Most, Hi + 0.05f);
		bFound = IsClear(Q, Lean, Hi);
	}
	if (!bFound)
	{
		Amount = Most;
		Speed = 0.f;
		if (Way != EContactGunWay::Down && Lean == static_cast<float>(Way) && Most >= 1.f) { Way = EContactGunWay::Down; RethinkIn = 0.3f; }   // caught swinging it over: lowered is where there is always room
		return;
	}
	for (int32 i = 0; i < 4; ++i)
	{
		const float Mid = 0.5f * (Lo + Hi);
		if (IsClear(Q, Lean, Mid)) { Hi = Mid; } else { Lo = Mid; }
	}
	Amount = Hi;
	Speed = 0.f;
}

FTransform FContactWeaponContact::Place(const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder) const
{
	if (!IsActive() || !Shape.bValid) { return Free; }
	FContactGunHolder H = Holder;
	H.Radius = FMath::Min(H.Radius, Room);
	return PlaceAlong(Shape, Free, H, Lean, Amount);
}

float FContactWeaponContact::Required(UWorld* World, const FContactGunShape& Shape, const FTransform& Free, const FContactGunHolder& Holder, const FCollisionQueryParams& Ignore)
{
	if (!World || !Shape.bValid) { return 0.f; }
	FQuery Q;
	Q.World = World; Q.Shape = &Shape; Q.Free = Free; Q.Holder = Holder; Q.Params = Ignore;
	if (!Q.Gather()) { return 0.f; }
	float Least = kNowhere;
	for (int32 i = 0; i < Ways && Least > 0.f; ++i) { Least = FMath::Min(Least, Need(Q, static_cast<EContactGunWay>(i), 0.1f)); }
	return Least;
}
