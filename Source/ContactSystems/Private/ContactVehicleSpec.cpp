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

			{   // Seats/eye measured behind the model's steering_wheel (X=56,Y=-48,Z=144); old seats sat in front of the wheel.
				FSpec S = Make(TEXT("military-utility-vehicle"), TEXT("Armoured utility vehicle"), EKind::Wheeled, 3500.f);
				S.SpringRateNPerM = 52000.f; S.DamperNsPerM = 6200.f; S.BrakePerWheelN = 9000.f;
				S.BoxHalfCm = FVector(250.f, 110.f, 55.f); S.BoxCenterXCm = 0.f; S.bBoxCenterGiven = true;
				S.bComGiven = true; S.ComNudgeCm = FVector(10.f, 0.f, -20.f);
				S.Seats = { FVector(12.f, -44.f, 144.f), FVector(12.f, 44.f, 144.f), FVector(-58.f, -48.f, 144.f), FVector(-58.f, 48.f, 144.f) };
				S.EyeCm = FVector(38.f, -44.f, 178.f);
				S.ArmourJ = 4000.f; S.HullJ = 400000.f; S.BlastLossPerMJ = 0.12f;
				V.Add(S);
			}
			{
				// Seats & eye tuned for the imported lifted crew-cab pickup (5.35 m long, 2.63 m tall).
				FSpec S = Make(TEXT("pickup-truck"), TEXT("Crew-cab pickup"), EKind::Wheeled, 2400.f);
				S.EngineTorqueNm = 400.f; S.RedlineRpm = 5800.f; S.GovernorMS = 38.f; S.DragCdA = 1.0f; S.MaxSteerDeg = 32.f; S.ExitSideCm = 150.f;
				S.Seats = { FVector(10.f, -42.f, 148.f), FVector(10.f, 42.f, 148.f), FVector(-52.f, -42.f, 148.f), FVector(-52.f, 42.f, 148.f) };
				S.EyeCm = FVector(42.f, -42.f, 188.f);
				V.Add(S);
			}
			{
				// Seats behind steering_wheel (X=17,Y=-37,Z=106); eye aimed through glass_windshield (X=42).
				FSpec S = Make(TEXT("offroad-4x4"), TEXT("Mid-size SUV"), EKind::Wheeled, 2000.f);
				S.EngineTorqueNm = 330.f; S.RedlineRpm = 5800.f; S.GovernorMS = 33.f; S.DragCdA = 1.2f; S.MaxSteerDeg = 34.f; S.TyreFriction = 1.15f; S.ExitSideCm = 150.f;
				S.Seats = { FVector(-28.f, -40.f, 100.f), FVector(-28.f, 40.f, 100.f), FVector(-115.f, -40.f, 100.f), FVector(-115.f, 40.f, 100.f) };
				S.EyeCm = FVector(8.f, -40.f, 140.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("ambulance"), TEXT("Ambulance"), EKind::Wheeled, 3800.f);
				S.EngineTorqueNm = 500.f; S.GovernorMS = 31.f; S.DragCdA = 2.8f; S.MaxSteerDeg = 30.f;
				S.Seats = { FVector(215, -45, 128), FVector(215, 45, 128), FVector(-60, -70, 140), FVector(-60, 70, 140) };
				S.EyeCm = FVector(235.f, -45.f, 172.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("semi-truck"), TEXT("Semi truck and trailer"), EKind::Wheeled, 22000.f);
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
				S.ArmourJ = 1.0e6f; S.HullJ = 1.2e7f; S.BlastLossPerMJ = 0.045f; S.bEngineFront = false;
				S.GunName = TEXT("120 mm"); S.GunReloadS = 6.f; S.GunRounds = 40; S.GunVelocityMS = 1500.f; S.GunRoundJ = 8.0e6f; S.GunBlastJ = 8.4e6f; S.GunLengthCm = 480.f;
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("tracked-infantry-fighting-vehicle"), TEXT("Tracked infantry fighting vehicle"), EKind::Tracked, 28000.f);
				S.IdleRpm = 700.f; S.RedlineRpm = 2800.f; S.TrackSpeedMS = 20.f; S.YawRateDegS = 38.f; S.TyreFriction = 1.0f; S.DragCdA = 5.5f; S.ClearanceCm = 45.f; S.ExitSideCm = 260.f;
				S.Seats = { FVector(177, -55, 172), FVector(-35, 40, 250), FVector(-35, -40, 250),
					FVector(-150, -70, 160), FVector(-150, 70, 160), FVector(-250, -70, 160), FVector(-250, 70, 160) };
				S.EyeCm = FVector(190.f, -55.f, 215.f);
				S.ArmourJ = 30000.f; S.HullJ = 1.5e6f; S.BlastLossPerMJ = 0.07f;
				S.GunName = TEXT("25 mm"); S.GunReloadS = 0.3f; S.GunRounds = 300; S.GunVelocityMS = 1100.f; S.GunRoundJ = 110000.f; S.GunBlastJ = 0.12e6f; S.GunLengthCm = 220.f;
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("light-helicopter"), TEXT("Light helicopter"), EKind::Helicopter, 1500.f);
				S.BoxHalfCm = FVector(340.f, 110.f, 100.f); S.BoxCenterXCm = 0.f; S.bBoxCenterGiven = true;
				S.ClimbMS = 6.f; S.MaxTiltDeg = 24.f; S.YawRateDegS = 80.f; S.RotorSpinUpS = 5.f; S.ExitSideCm = 220.f;
				// Tandem cockpit for imported Mil Mi-24 Hind (nose +X, scaled ~15.7 m overall).
				S.Seats = { FVector(280, 0, 178), FVector(415, 0, 138), FVector(90, -52, 128), FVector(90, 52, 128) };
				S.EyeCm = FVector(305.f, 0.f, 224.f);
				V.Add(S);
			}
			{
				FSpec S = Make(TEXT("utility-helicopter"), TEXT("Utility helicopter"), EKind::Helicopter, 5200.f);
				S.BoxHalfCm = FVector(460.f, 130.f, 120.f); S.BoxCenterXCm = 0.f; S.bBoxCenterGiven = true;
				S.ClimbMS = 5.f; S.MaxTiltDeg = 20.f; S.YawRateDegS = 60.f; S.RotorSpinUpS = 8.f; S.ExitSideCm = 250.f;
				// Seats & eye matched to helijah's 4K PBR UH-60 Black Hawk (seat at +572 cm, panel top at 175 cm, right-seat PIC).
				S.Seats = { FVector(572, 52, 168), FVector(572, -52, 168), FVector(340, -64, 146), FVector(340, 64, 146),
					FVector(230, -64, 146), FVector(230, 64, 146), FVector(120, -64, 146), FVector(120, 64, 146) };
				S.EyeCm = FVector(585.f, 52.f, 208.f);
				V.Add(S);
			}
			{
				// The slug is historical: the model it loads is the delta-wing jet fighter (16.2 m long, 10.1 m span), not a propeller aeroplane.
				FSpec S = Make(TEXT("vintage-prop-fighter"), TEXT("Delta-wing fighter"), EKind::Aircraft, 3600.f);
				S.BoxHalfCm = FVector(700.f, 110.f, 95.f); S.BoxCenterXCm = 160.f; S.bBoxCenterGiven = true;   // the fuselage, not the wings
				S.ClearanceCm = 70.f; S.ThrustN = 15000.f; S.WingAreaM2 = 21.f; S.Cl0 = 0.70f; S.MaxSteerDeg = 28.f; S.TyreFriction = 0.9f; S.ExitSideCm = 200.f;
				S.BrakePerWheelN = 5000.f; S.SpringRateNPerM = 0.f;
				S.Seats = { FVector(440, 0, 175) };
				S.EyeCm = FVector(470.f, 0.f, 225.f);   // under the canopy glass (205-283 cm in the model frame)
				S.IdleRpm = 900.f; S.RedlineRpm = 2700.f;
				// Tricycle gear read off the model's gear_main_L/R and gear_nose nodes; the nose leg steers and carries a tenth of the weight.
				FWheelDef L; L.Pivot = NAME_None; L.ModelCm = FVector(-100, -86, 35); L.RadiusCm = 35.f; L.LoadShare = 0.45f;
				FWheelDef R = L; R.ModelCm.Y = 86.f;
				FWheelDef Nose; Nose.ModelCm = FVector(526, 0, 28); Nose.RadiusCm = 28.f; Nose.bSteer = true; Nose.LoadShare = 0.10f;
				S.ExplicitWheels = { L, R, Nose };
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
					FWheelDef W; W.Pivot = N.Name; W.ModelCm = N.PivotCm; W.Side = Side;
					// Prefer the tyre mesh bounds for radius; pivot Z is only a fallback (axle height).
					W.RadiusCm = FMath::Max(20.f, static_cast<float>(N.PivotCm.Z));
					const FName MeshName(*(N.Name.ToString() + TEXT("_mesh")));
					if (const FContactModelNode* MeshN = Def.Find(MeshName))
					{
						const float Dx = MeshN->BoundsMaxCm.X - MeshN->BoundsMinCm.X;
						const float Dz = MeshN->BoundsMaxCm.Z - MeshN->BoundsMinCm.Z;
						const float Rad = 0.5f * FMath::Max(Dx, Dz);
						if (Rad > 15.f) { W.RadiusCm = FMath::Clamp(Rad, 20.f, 90.f); }
					}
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
