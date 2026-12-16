// CONTACT - ContactSystems: the vehicle table and the geometry derived from each model's recorded pivots.

#include "ContactVehicleSpec.h"
#include "ContactModels.h"

namespace ContactVehicles
{
	namespace
	{
		FSpec Make(const TCHAR* Slug, const TCHAR* Label, EKind Kind, float Mass)
		{
			FSpec S; S.Slug = Slug; S.Label = Label; S.Kind = Kind; S.MassKg = Mass;
			return S;
		}

		TArray<FSpec> Build()
		{
			TArray<FSpec> V;

			{   // The original truck. Its numbers are the ones the first vehicle tests were written against.
				FSpec S = Make(TEXT("military-utility-vehicle"), TEXT("Armoured scrap truck"), EKind::Wheeled, 3500.f);
				S.SpringRateNPerM = 52000.f; S.DamperNsPerM = 6200.f; S.BrakePerWheelN = 9000.f;
				S.BoxHalfCm = FVector(280.f, 98.f, 38.f); S.BoxCenterXCm = 0.f; S.bBoxCenterGiven = true;
				S.bComGiven = true; S.ComNudgeCm = FVector(20.f, 0.f, -26.f);
				S.Seats = { FVector(70, -38, 143.5f), FVector(70, 38, 143.5f), FVector(-60, -60, 143.5f), FVector(-60, 60, 143.5f) };
				S.EyeCm = FVector(70.f, -38.f, 176.5f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("pickup-truck"), TEXT("Muscle car"), EKind::Wheeled, 2400.f);
				S.EngineTorqueNm = 400.f; S.RedlineRpm = 5800.f; S.GovernorMS = 38.f; S.DragCdA = 1.0f; S.MaxSteerDeg = 32.f; S.ExitSideCm = 150.f;
				S.Seats = { FVector(15, -37, 112), FVector(15, 37, 112), FVector(-45, -37, 112), FVector(-45, 37, 112) };
				S.EyeCm = FVector(28.f, -37.f, 146.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("offroad-4x4"), TEXT("Tow truck"), EKind::Wheeled, 2000.f);
				S.EngineTorqueNm = 330.f; S.RedlineRpm = 5800.f; S.GovernorMS = 33.f; S.DragCdA = 1.2f; S.MaxSteerDeg = 34.f; S.TyreFriction = 1.15f; S.ExitSideCm = 150.f;
				S.Seats = { FVector(-25, -44, 108), FVector(-25, 44, 108), FVector(-110, -40, 108), FVector(-110, 40, 108) };
				S.EyeCm = FVector(-12.f, -44.f, 146.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("ambulance"), TEXT("Fire engine"), EKind::Wheeled, 3800.f);
				S.EngineTorqueNm = 500.f; S.GovernorMS = 31.f; S.DragCdA = 2.8f; S.MaxSteerDeg = 30.f;
				S.Seats = { FVector(215, -45, 128), FVector(215, 45, 128), FVector(-60, -70, 140), FVector(-60, 70, 140) };
				S.EyeCm = FVector(235.f, -45.f, 172.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("semi-truck"), TEXT("Cement mixer"), EKind::Wheeled, 22000.f);
				S.EngineTorqueNm = 2400.f; S.IdleRpm = 700.f; S.RedlineRpm = 2600.f; S.GovernorMS = 25.f; S.DragCdA = 5.5f; S.MaxSteerDeg = 24.f;
				S.Gears = { 6.0f, 3.6f, 2.3f, 1.55f, 1.0f }; S.FinalDrive = 4.0f; S.TyreFriction = 1.0f; S.ExitSideCm = 230.f;
				S.Seats = { FVector(640, -45, 195), FVector(640, 45, 195) };
				S.EyeCm = FVector(665.f, -45.f, 238.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("main-battle-tank"), TEXT("Main battle tank"), EKind::Tracked, 46000.f);
				S.IdleRpm = 700.f; S.RedlineRpm = 2800.f; S.TrackSpeedMS = 18.f; S.YawRateDegS = 32.f; S.TyreFriction = 1.0f; S.DragCdA = 7.f; S.TrackTractionN = 0.f; S.ClearanceCm = 50.f; S.ExitSideCm = 280.f;
				S.Seats = { FVector(229, 66, 150), FVector(-172, 70, 255), FVector(-185, -72, 245) };
				S.EyeCm = FVector(245.f, 66.f, 205.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("tracked-infantry-fighting-vehicle"), TEXT("Tracked infantry fighting vehicle"), EKind::Tracked, 28000.f);
				S.IdleRpm = 700.f; S.RedlineRpm = 2800.f; S.TrackSpeedMS = 20.f; S.YawRateDegS = 38.f; S.TyreFriction = 1.0f; S.DragCdA = 5.5f; S.ClearanceCm = 45.f; S.ExitSideCm = 260.f;
				S.Seats = { FVector(177, -55, 172), FVector(-35, 40, 250), FVector(-35, -40, 250),
					FVector(-150, -70, 160), FVector(-150, 70, 160), FVector(-250, -70, 160), FVector(-250, 70, 160) };
				S.EyeCm = FVector(190.f, -55.f, 215.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("light-helicopter"), TEXT("Light helicopter"), EKind::Helicopter, 1500.f);
				S.BoxHalfCm = FVector(250.f, 85.f, 85.f); S.BoxCenterXCm = -20.f; S.bBoxCenterGiven = true;
				S.ClimbMS = 6.f; S.MaxTiltDeg = 24.f; S.YawRateDegS = 80.f; S.RotorSpinUpS = 5.f; S.ExitSideCm = 190.f;
				S.Seats = { FVector(95, -38, 112), FVector(95, 38, 112), FVector(-5, -38, 112), FVector(-5, 38, 112) };
				S.EyeCm = FVector(125.f, -38.f, 158.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("utility-helicopter"), TEXT("Utility helicopter"), EKind::Helicopter, 5200.f);
				S.BoxHalfCm = FVector(420.f, 120.f, 110.f); S.BoxCenterXCm = 30.f; S.bBoxCenterGiven = true;
				S.ClimbMS = 5.f; S.MaxTiltDeg = 20.f; S.YawRateDegS = 60.f; S.RotorSpinUpS = 8.f; S.ExitSideCm = 230.f;
				S.Seats = { FVector(270, -45, 150), FVector(270, 45, 150), FVector(150, -70, 125), FVector(150, 70, 125),
					FVector(40, -70, 125), FVector(40, 70, 125), FVector(-60, -70, 125), FVector(-60, 70, 125) };
				S.EyeCm = FVector(300.f, -45.f, 192.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("vintage-prop-fighter"), TEXT("Stealth fighter"), EKind::Aircraft, 3600.f);
				S.BoxHalfCm = FVector(420.f, 60.f, 50.f); S.BoxCenterXCm = -100.f; S.bBoxCenterGiven = true;
				S.ClearanceCm = 70.f; S.ThrustN = 15000.f; S.WingAreaM2 = 21.f; S.Cl0 = 0.70f; S.MaxSteerDeg = 28.f; S.TyreFriction = 0.9f; S.ExitSideCm = 200.f;
				S.BrakePerWheelN = 5000.f; S.SpringRateNPerM = 0.f;
				S.Seats = { FVector(-175, 0, 138) };
				S.EyeCm = FVector(-165.f, 0.f, 188.f);
				S.IdleRpm = 900.f; S.RedlineRpm = 2700.f;
				FWheelDef L; L.Pivot = NAME_None; L.ModelCm = FVector(-10, -172, 48); L.RadiusCm = 48.f; L.LoadShare = 0.45f;
				FWheelDef R = L; R.ModelCm.Y = 172.f;
				FWheelDef T; T.ModelCm = FVector(-481, 0, 22); T.RadiusCm = 22.f; T.bSteer = true; T.LoadShare = 0.10f;
				S.ExplicitWheels = { L, R, T };
				V.Add(S);
			}
			return V;
		}

		bool IsWheelNode(const FContactModelNode& N, EKind Kind, bool& bFront, bool& bTrailer, int32& Side)
		{
			if (!N.Mesh.IsNone()) { return false; }
			const FString Name = N.Name.ToString();
			bFront = false; bTrailer = false; Side = 0;
			if (Kind == EKind::Tracked)
			{
				if (!Name.StartsWith(TEXT("road_wheel_")) || Name.Len() < 13) { return false; }
				const TCHAR C = Name[11];
				if (C != 'L' && C != 'R') { return false; }
				Side = C == 'L' ? -1 : 1;
				return true;
			}
			FString Rest = Name;
			if (Rest.StartsWith(TEXT("trailer_wheel_"))) { return false; }   // trailer wheels are named wheel_1L etc.; handled below
			if (!Rest.StartsWith(TEXT("wheel_")) || Rest.Len() != 8) { return false; }
			const TCHAR A = Rest[6], B = Rest[7];
			if ((A != 'F' && A != 'M' && A != 'R') || (B != 'L' && B != 'R')) { return false; }
			bFront = A == 'F'; Side = B == 'L' ? -1 : 1;
			return true;
		}
	}

	const TArray<FSpec>& All()
	{
		static const TArray<FSpec> Table = Build();
		return Table;
	}

	const FSpec* Find(const FString& Slug)
	{
		for (const FSpec& S : All()) { if (S.Slug == Slug) { return &S; } }
		return nullptr;
	}

	FGeometry BuildGeometry(const FSpec& Spec)
	{
		FGeometry G;
		const FContactModelDef& Def = ContactAssets::GetDef(Spec.Slug);
		if (!Def.IsValid()) { return G; }
		const FBox Bounds = Def.Bounds();

		// ---- contact points ----
		if (Spec.ExplicitWheels.Num() > 0)
		{
			G.Wheels = Spec.ExplicitWheels;
		}
		else if (Spec.Kind == EKind::Wheeled || Spec.Kind == EKind::Tracked)
		{
			for (const FContactModelNode& N : Def.Nodes)
			{
				bool bFront, bTrailer; int32 Side;
				if (IsWheelNode(N, Spec.Kind, bFront, bTrailer, Side))
				{
					FWheelDef W; W.Pivot = N.Name; W.ModelCm = N.PivotCm; W.RadiusCm = FMath::Max(20.f, static_cast<float>(N.PivotCm.Z)); W.Side = Side;
					W.bSteer = Spec.Kind == EKind::Wheeled && bFront;
					W.bDriven = Spec.Kind == EKind::Tracked || (!bFront);
					G.Wheels.Add(W);
				}
				else if (Spec.Kind == EKind::Wheeled && N.Mesh.IsNone() && N.Name.ToString().StartsWith(TEXT("trailer_wheel_")))
				{
					FWheelDef W; W.Pivot = N.Name; W.ModelCm = N.PivotCm; W.RadiusCm = FMath::Max(20.f, static_cast<float>(N.PivotCm.Z)); W.Side = N.PivotCm.Y < 0 ? -1 : 1;
					W.bDriven = false;
					G.Wheels.Add(W);
				}
			}
			// front to rear, left to right: the order the first vehicle tests index the wheels by
			G.Wheels.StableSort([](const FWheelDef& A, const FWheelDef& B)
			{
				if (!FMath::IsNearlyEqual(A.ModelCm.X, B.ModelCm.X, 1.0)) { return A.ModelCm.X > B.ModelCm.X; }
				return A.ModelCm.Y < B.ModelCm.Y;
			});
		}
		const bool bGroundContact = G.Wheels.Num() > 0;
		float Share = 0.f; int32 Unset = 0;
		for (const FWheelDef& W : G.Wheels) { if (W.LoadShare > 0.f) { Share += W.LoadShare; } else { ++Unset; } }
		for (FWheelDef& W : G.Wheels) { if (W.LoadShare <= 0.f) { W.LoadShare = Unset > 0 ? FMath::Max(0.f, 1.f - Share) / Unset : 0.f; } }

		// ---- where the chassis sits ----
		float MaxMount = 0.f;
		for (const FWheelDef& W : G.Wheels) { MaxMount = FMath::Max(MaxMount, W.RadiusCm + MountAboveWheelCm); }
		G.RestMountHeightCm = MaxMount;

		FVector Half = Spec.BoxHalfCm;
		float CenterX = Spec.bBoxCenterGiven ? Spec.BoxCenterXCm : (Bounds.IsValid ? static_cast<float>(Bounds.GetCenter().X) : 0.f);
		float Hc;
		if (bGroundContact)
		{
			Hc = MaxMount + 30.f;
			if (Half.X <= 0.f)
			{
				const FVector Ext = Bounds.IsValid ? Bounds.GetExtent() : FVector(250, 100, 100);
				Half = FVector(Ext.X * 0.93, Ext.Y * 0.88, FMath::Max(30.f, Hc - Spec.ClearanceCm));
			}
		}
		else
		{
			Half = Half.X > 0.f ? Half : FVector(250, 90, 90);
			Hc = static_cast<float>(Half.Z);   // the box rests on the ground
		}
		G.BoxHalf = Half;
		G.OriginModelCm = FVector(CenterX, 0.0, Hc);
		G.ModelRootZ = -Hc;

		// ---- centre of mass ----
		if (Spec.bComGiven) { G.ComLocal = Spec.ComNudgeCm; }
		else if (bGroundContact)
		{
			float X = 0.f;
			for (const FWheelDef& W : G.Wheels) { X += static_cast<float>(W.ModelCm.X) * W.LoadShare; }
			G.ComLocal = FVector(X - CenterX, 0.f, -30.f);
		}
		else { G.ComLocal = FVector(0.f, 0.f, -10.f); }

		G.bValid = true;
		return G;
	}
}
