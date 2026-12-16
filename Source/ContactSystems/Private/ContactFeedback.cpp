// Copyright CONTACT.
#include "ContactFeedback.h"
#include "HAL/PlatformTime.h"
#include "ContactUserSettings.h"

namespace ContactFeedback
{
	void ResetSuppression();
	namespace
	{
		double GMarkerAt = -1000.0;
		bool GMarkerHeavy = false;
		TArray<FDamageEvent> GDamage;
	}

	void PushHitMarker(bool bHeavy) { GMarkerAt = FPlatformTime::Seconds(); GMarkerHeavy = bHeavy; }

	void PushDamage(const FVector& FromWorldDirection, float Severity)
	{
		const double Now = FPlatformTime::Seconds();
		GDamage.RemoveAll([Now](const FDamageEvent& E) { return Now - E.Time > kDamageSeconds; });
		FDamageEvent E;
		E.Time = Now; E.FromWorld = FromWorldDirection.GetSafeNormal(); E.Severity = FMath::Clamp(Severity, 0.f, 1.f);
		GDamage.Add(E);
		if (GDamage.Num() > 8) { GDamage.RemoveAt(0); }
	}

	double LastHitMarkerTime() { return GMarkerAt; }
	bool LastHitMarkerHeavy() { return GMarkerHeavy; }
	const TArray<FDamageEvent>& RecentDamage() { return GDamage; }
	void Reset() { GMarkerAt = -1000.0; GMarkerHeavy = false; GDamage.Reset(); ResetSuppression(); }

	float MarkerAlpha(double Now, double HitAt)
	{
		const double Age = Now - HitAt;
		if (Age < 0.0 || Age >= kMarkerSeconds) { return 0.f; }
		return static_cast<float>(1.0 - Age / kMarkerSeconds);
	}

	float DamageAlpha(double Now, double At, float Severity)
	{
		const double Age = Now - At;
		if (Age < 0.0 || Age >= kDamageSeconds) { return 0.f; }
		const float T = static_cast<float>(1.0 - Age / kDamageSeconds);
		return T * T * FMath::Lerp(0.5f, 1.f, FMath::Clamp(Severity, 0.f, 1.f));
	}

	float ScreenAngleDeg(const FVector& FromWorld, float ViewYawDeg)
	{
		const float WorldYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FromWorld.Y), static_cast<float>(FromWorld.X)));
		return FRotator::NormalizeAxis(WorldYaw - ViewYawDeg);
	}

	float SeverityFromEnergy(float Joules) { return FMath::Clamp(Joules / 2000.f, 0.15f, 1.f); }
}

namespace ContactFeedback
{
	namespace
	{
		float GSuppression = 0.f, GDeafness = 0.f;
		double GNearMissAt = -1000.0;
		bool Enabled() { const UContactUserSettings* S = UContactUserSettings::Get(); return !S || S->bHitFeedback; }
	}

	float NearMissAmount(float DistanceCm, float EnergyJ)
	{
		if (DistanceCm >= kNearMissCm) { return 0.f; }
		const float Close = 1.f - FMath::Max(DistanceCm, 0.f) / kNearMissCm;           // 1 at the ear, 0 at 4.5 m
		const float Heavy = FMath::Clamp(EnergyJ / 1700.f, 0.35f, 1.2f);                // a pistol round matters less than a rifle round
		return FMath::Clamp(0.45f * Close * Close * Heavy + 0.05f * Close, 0.f, 0.6f);
	}

	float BlastDeafness(float DistanceCm, float MassKg)
	{
		const float Reach = kBlastReachCm * FMath::Clamp(FMath::Pow(FMath::Max(MassKg, 0.f) / 5.f, 0.33f), 0.3f, 2.f);
		if (DistanceCm >= Reach) { return 0.f; }
		const float Close = 1.f - FMath::Max(DistanceCm, 0.f) / Reach;
		return FMath::Clamp(Close * Close * 1.4f, 0.f, 1.f);
	}

	void AddNearMiss(float DistanceCm, float EnergyJ)
	{
		if (!Enabled()) { return; }
		const float A = NearMissAmount(DistanceCm, EnergyJ);
		if (A <= 0.f) { return; }
		GSuppression = FMath::Clamp(GSuppression + A, 0.f, 1.f);
		GNearMissAt = FPlatformTime::Seconds();
	}

	void AddBlast(float DistanceCm, float MassKg)
	{
		if (!Enabled()) { return; }
		const float D = BlastDeafness(DistanceCm, MassKg);
		if (D <= 0.f) { return; }
		GDeafness = FMath::Clamp(FMath::Max(GDeafness, D) + 0.2f * D, 0.f, 1.f);
		GSuppression = FMath::Clamp(GSuppression + D * 0.5f, 0.f, 1.f);
	}

	void TickSuppression(float Dt)
	{
		GSuppression = FMath::Max(0.f, GSuppression - Dt * 0.25f);
		GDeafness = FMath::Max(0.f, GDeafness - Dt * 0.12f);
	}

	float GetSuppression() { return GSuppression; }
	float GetDeafness() { return GDeafness; }
	float HearingGain(float Deafness) { return FMath::Lerp(1.f, 0.45f, FMath::Clamp(Deafness, 0.f, 1.f)); }
	double LastNearMissTime() { return GNearMissAt; }
	void ResetSuppression() { GSuppression = GDeafness = 0.f; GNearMissAt = -1000.0; }

	namespace
	{
		FString GNotice;
		double GNoticeAt = -1000.0;
	}
	void PushNotice(const FString& Text) { GNotice = Text; GNoticeAt = FPlatformTime::Seconds(); }
	bool GetNotice(FString& OutText, float& OutAlpha)
	{
		const double Age = FPlatformTime::Seconds() - GNoticeAt;
		if (GNotice.IsEmpty() || Age > kNoticeSeconds) { return false; }
		OutText = GNotice;
		OutAlpha = static_cast<float>(FMath::Clamp((kNoticeSeconds - Age) / 0.6, 0.0, 1.0));   // visible, then fades over the last 0.6 s
		return true;
	}
}