// CONTACT - ContactBody

#include "ContactActionPose.h"

namespace
{
	float Ramp(float X, float A, float B)
	{
		return FMath::Clamp((X - A) / FMath::Max(B - A, 1e-4f), 0.f, 1.f);
	}
	float Smooth(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}
}

float FContactHitReaction::Envelope(float Age)
{
	if (Age < 0.f || Age > 0.9f) { return 0.f; }
	if (Age < 0.05f) { return Age / 0.05f; }
	const float T = Age - 0.05f;
	return FMath::Exp(-T / 0.2f) * FMath::Cos(T * 7.f);
}

float FContactHitReaction::StrengthFromEnergy(float EnergyJoules)
{
	return FMath::Clamp(FMath::Sqrt(FMath::Max(EnergyJoules, 0.f) / 400.f) * 9.f, 4.f, 20.f);
}

void ContactActionPoses::BuildMantle(const FContactMantle& M, float P, const FVector& BodyFeet, FContactActionPose& Out)
{
	Out.Reset();
	if (!M.IsActive())
	{
		return;
	}
	P = FMath::Clamp(P, 0.f, 1.f);
	FVector Dir = FVector(M.FarEdge.X - M.Edge.X, M.FarEdge.Y - M.Edge.Y, 0.0).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = FVector(M.End.X - M.Start.X, M.End.Y - M.Start.Y, 0.0).GetSafeNormal();
	}
	const FVector Right(-Dir.Y, Dir.X, 0.0);
	const FVector Edge(M.Edge.X, M.Edge.Y, M.TopZ);

	Out.Alpha = FMath::Min(Ramp(P, 0.f, 0.08f), 1.f - Ramp(P, 0.92f, 1.f));
	Out.bFreezeLocomotion = true;

	if (M.Kind == EContactMantleKind::Climb)
	{
		// Hands take the ledge, a foot walks up the wall, the knee comes onto the top, then the hands push the body over it.
		const float Grab = Ramp(P, 0.02f, 0.14f) * (1.f - Ramp(P, 0.62f, 0.86f));
		const float Push = Ramp(P, 0.5f, 0.8f);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Lat = (Side == 0 ? -1.f : 1.f) * 20.f;
			Out.HandAlpha[Side] = Grab;
			Out.HandWorld[Side] = Edge + Right * Lat + Dir * (6.f + 38.f * Push) + FVector(0.f, 0.f, 2.f);
			Out.GripCurl[Side] = 0.55f * (1.f - Push);
		}
		// The right foot first scrabbles up the face, then steps onto the top.
		const float OnWall = Ramp(P, 0.12f, 0.28f) * (1.f - Ramp(P, 0.44f, 0.56f));
		const float OnTop = Ramp(P, 0.46f, 0.62f) * (1.f - Ramp(P, 0.86f, 0.97f));
		const float WallZ = FMath::Clamp(static_cast<float>(BodyFeet.Z) + 38.f, static_cast<float>(BodyFeet.Z) + 10.f, M.TopZ - 28.f);
		Out.FootAlpha[1] = FMath::Max(OnWall * 0.85f, OnTop);
		const FVector WallPoint(Edge.X - Dir.X * 6.0 + Right.X * 12.0, Edge.Y - Dir.Y * 6.0 + Right.Y * 12.0, WallZ);
		const FVector TopPoint = Edge + Dir * 30.0 + Right * 14.0 + FVector(0.0, 0.0, 2.0);
		Out.FootWorld[1] = FMath::Lerp(WallPoint, TopPoint, Smooth(Ramp(P, 0.40f, 0.58f)));
		// The left foot hangs against the wall, a little behind the right.
		Out.FootAlpha[0] = OnWall * 0.5f;
		Out.FootWorld[0] = FVector(Edge.X - Dir.X * 6.0 - Right.X * 12.0, Edge.Y - Dir.Y * 6.0 - Right.Y * 12.0, WallZ - 24.f);
		Out.LeanDeg = 14.f + 22.f * Smooth(Ramp(P, 0.3f, 0.6f)) - 30.f * Smooth(Ramp(P, 0.8f, 1.f));
		Out.PelvisDz = 0.f;
	}
	else
	{
		// Vault: both hands plant on the top, the legs swing over to one side, the body follows the arc.
		// The hands go onto the top while the body is still low (that is when the top is within reach), and let go as the body comes up over it.
		const float Plant = Ramp(P, 0.02f, 0.14f) * (1.f - Ramp(P, 0.32f, 0.46f));
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Lat = (Side == 0 ? -1.f : 1.f) * 22.f;
			Out.HandAlpha[Side] = Plant;
			Out.HandWorld[Side] = Edge + Right * Lat + Dir * 12.f + FVector(0.f, 0.f, 2.f);
			Out.GripCurl[Side] = 0.4f;
		}
		const float Swing = Ramp(P, 0.22f, 0.4f) * (1.f - Ramp(P, 0.72f, 0.9f));
		const FVector Cap(M.PointAt(P));
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Out.FootAlpha[Side] = Swing * 0.85f;
			Out.FootWorld[Side] = FVector(Cap.X, Cap.Y, 0.0) + Right * (34.f + 12.f * Side) - Dir * (6.f * Side) + FVector(0.0, 0.0, M.TopZ + 2.0 + 14.0 * Side);
		}
		Out.LeanDeg = 8.f + 28.f * Smooth(Ramp(P, 0.1f, 0.4f)) - 32.f * Smooth(Ramp(P, 0.65f, 1.f));
	}
}
