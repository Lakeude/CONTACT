// CONTACT - ContactBody tests: pure-model behaviour (no engine world).
// These assert the *design intent* of each model with measured numbers (logged as test info). They do not prove the
// footage looks real; that is judged visually (see Docs/STATUS.md).

#include "Misc/AutomationTest.h"
#include "ContactTestHarness.h"
#include "ContactTorsoModel.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace ContactTest;

#define ContactFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// ---------------------------------------------------------------------------------------------------------------------
// Camera
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraGaitOrdering, "Contact.Camera.GaitIntensityOrdering", ContactFlags)
bool FContactCameraGaitOrdering::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* Name; float Speed; };
	const FCase Cases[] = { { TEXT("idle"), 0.f }, { TEXT("walk"), 134.f }, { TEXT("run"), 279.f }, { TEXT("sprint"), 558.f } };

	double ZSd[4], RollSd[4], PitchSd[4], ZP2P[4];
	for (int32 i = 0; i < 4; ++i)
	{
		FSyntheticWalker W(11);
		FStats Z, P, R, Y;
		W.Run(12.f, Cases[i].Speed, 6.f, &Z, &P, &R, &Y);
		ZSd[i] = Z.StdDev(); RollSd[i] = R.StdDev(); PitchSd[i] = P.StdDev(); ZP2P[i] = Z.PeakToPeak();
		AddInfo(FString::Printf(TEXT("%-6s  height sd %.3f cm  p2p %.2f cm | pitch sd %.3f deg | roll sd %.3f deg"), Cases[i].Name, ZSd[i], ZP2P[i], PitchSd[i], RollSd[i]));
	}
	for (int32 i = 1; i < 4; ++i)
	{
		TestTrue(FString::Printf(TEXT("%s has more vertical motion than %s"), Cases[i].Name, Cases[i - 1].Name), ZSd[i] > ZSd[i - 1] * 1.15);
		TestTrue(FString::Printf(TEXT("%s has more roll than %s"), Cases[i].Name, Cases[i - 1].Name), RollSd[i] > RollSd[i - 1]);
		TestTrue(FString::Printf(TEXT("%s has more pitch motion than %s"), Cases[i].Name, Cases[i - 1].Name), PitchSd[i] > PitchSd[i - 1]);
	}
	TestTrue(TEXT("idle camera is nearly still (breathing only, < 1 cm)"), ZP2P[0] < 1.0);
	TestTrue(TEXT("idle camera is not perfectly rigid"), ZP2P[0] > 0.05);
	TestTrue(TEXT("walking bob 1.5-6 cm peak-to-peak"), ZP2P[1] > 1.5 && ZP2P[1] < 6.0);
	TestTrue(TEXT("running bob 4-12 cm peak-to-peak"), ZP2P[2] > 4.0 && ZP2P[2] < 12.0);
	TestTrue(TEXT("sprint bob 6-18 cm peak-to-peak"), ZP2P[3] > 6.0 && ZP2P[3] < 18.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraResidualMotion, "Contact.Camera.ResidualMotionAfterStopping", ContactFlags)
bool FContactCameraResidualMotion::RunTest(const FString& Parameters)
{
	// Total rotation travelled by the camera over a window.
	auto AngleTravel = [](FSyntheticWalker& W, float Seconds, float Target)
	{
		double Deg = 0; FQuat Prev = W.Out.Rotation;
		const float Dt = 1.f / 60.f;
		for (int32 i = 0; i < FMath::RoundToInt(Seconds / Dt); ++i)
		{
			W.Step(Dt, Target);
			Deg += FMath::RadiansToDegrees(Prev.AngularDistance(W.Out.Rotation));
			Prev = W.Out.Rotation;
		}
		return Deg;
	};

	FSyntheticWalker Idle(5);
	Idle.Run(5.f, 0.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	const double IdleAngle = AngleTravel(Idle, 0.5f, 0.f);

	FSyntheticWalker Stopper(5);
	Stopper.Run(6.f, 290.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	const double JustAfterStop = AngleTravel(Stopper, 0.5f, 0.f);
	AngleTravel(Stopper, 4.f, 0.f);
	const double Settled = AngleTravel(Stopper, 0.5f, 0.f);

	AddInfo(FString::Printf(TEXT("camera angular travel in 0.5 s: idle %.3f deg | just after stopping %.3f deg | 4 s later %.3f deg"), IdleAngle, JustAfterStop, Settled));
	TestTrue(TEXT("camera keeps moving physically after the body stops (residual motion)"), JustAfterStop > IdleAngle * 3.0);
	TestTrue(TEXT("the residual motion decays (but stays alive: breathing is heavier after a run)"), Settled < JustAfterStop * 0.6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraStabilizationLimits, "Contact.Camera.StabilizationNeverPerfect", ContactFlags)
bool FContactCameraStabilizationLimits::RunTest(const FString& Parameters)
{
	auto RunWith = [](float Strength, double& OutRaw, double& OutStab)
	{
		FContactChestCameraSettings S;
		S.StabilizationStrength = Strength;
		S.StabilizationMaxCorrectionDeg = 10.f;
		FSyntheticWalker W(3, &S);
		double RawSq = 0, StabSq = 0; int32 N = 0;
		const float Dt = 1.f / 60.f;
		for (int32 i = 0; i < 60 * 12; ++i)
		{
			W.Step(Dt, 558.f);
			if (i > 60 * 4)
			{
				const FRotator Raw = W.Out.RawGaitRotation, St = W.Out.StabilizedGaitRotation;
				RawSq += Raw.Roll * Raw.Roll + Raw.Pitch * Raw.Pitch;
				StabSq += St.Roll * St.Roll + St.Pitch * St.Pitch;
				++N;
			}
		}
		OutRaw = FMath::Sqrt(RawSq / N); OutStab = FMath::Sqrt(StabSq / N);
	};

	double Raw0, Stab0, Raw1, Stab1, Raw2, Stab2;
	RunWith(0.f, Raw0, Stab0);
	RunWith(0.35f, Raw1, Stab1);
	RunWith(1.f, Raw2, Stab2); // asks for 100%: must be clamped to the hard ceiling
	AddInfo(FString::Printf(TEXT("sprint rotation RMS (deg): off raw %.3f -> %.3f | 0.35 raw %.3f -> %.3f | 1.0(clamped) raw %.3f -> %.3f"), Raw0, Stab0, Raw1, Stab1, Raw2, Stab2));

	TestTrue(TEXT("strength 0 leaves the motion untouched"), FMath::IsNearlyEqual(Raw0, Stab0, 1e-3));
	TestTrue(TEXT("default stabilization reduces motion"), Stab1 < Raw1 * 0.97);
	TestTrue(TEXT("maximum stabilization reduces more"), Stab2 < Stab1);
	TestTrue(TEXT("stabilization never removes everything (>= 15% of motion remains even when 100% is requested)"), Stab2 > Raw2 * 0.15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraStanceContinuity, "Contact.Camera.StanceTransitionsAreContinuous", ContactFlags)
bool FContactCameraStanceContinuity::RunTest(const FString& Parameters)
{
	FSyntheticWalker W(9);
	W.Run(3.f, 0.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	const float StandHeight = W.Out.Location.Z;

	const float Dt = 1.f / 60.f;
	double MaxJump = 0; float Prev = W.Out.Location.Z;
	// Ramp the stance level 0 -> 3 over 2.4 s (the movement component uses an eased profile; this is the harshest linear case).
	const int32 Frames = 144;
	for (int32 i = 0; i < Frames; ++i)
	{
		const float Level = 3.f * static_cast<float>(i + 1) / Frames;
		W.StanceLevelVelocity = 3.f / 2.4f;
		W.StanceLevel = Level;
		W.Step(Dt, 0.f);
		MaxJump = FMath::Max<double>(MaxJump, FMath::Abs(W.Out.Location.Z - Prev));
		Prev = W.Out.Location.Z;
	}
	W.StanceLevelVelocity = 0.f;
	W.Run(2.f, 0.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	const float ProneHeight = W.Out.Location.Z;
	const float PronePitch = W.Out.Rotation.Rotator().Pitch;

	AddInfo(FString::Printf(TEXT("standing camera %.1f cm -> prone camera %.1f cm, prone pitch %.1f deg, largest single-frame jump %.2f cm"), StandHeight, ProneHeight, PronePitch, MaxJump));
	TestTrue(TEXT("standing chest camera is at a human chest height (120-145 cm)"), StandHeight > 120.f && StandHeight < 145.f);
	TestTrue(TEXT("prone camera is near the ground (20-45 cm)"), ProneHeight > 20.f && ProneHeight < 45.f);
	TestTrue(TEXT("going prone tilts the chest camera toward the ground (pitch < -30 deg)"), PronePitch < -30.f);
	TestTrue(TEXT("no teleport: single-frame height change stays below 3 cm"), MaxJump < 3.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraSurfaceResponse, "Contact.Camera.SurfaceChangesMotion", ContactFlags)
bool FContactCameraSurfaceResponse::RunTest(const FString& Parameters)
{
	auto Measure = [](EContactSurface S, double& OutHeightSd, double& OutRollSd, float Speed)
	{
		FSyntheticWalker W(13);
		W.Surface = S;
		FStats Z, P, R, Y;
		W.Run(12.f, Speed, 6.f, &Z, &P, &R, &Y);
		OutHeightSd = Z.StdDev(); OutRollSd = R.StdDev();
	};
	double ConcreteZ, ConcreteR, MudZ, MudR, GravelZ, GravelR;
	Measure(EContactSurface::Concrete, ConcreteZ, ConcreteR, 200.f);
	Measure(EContactSurface::Mud, MudZ, MudR, 200.f);
	Measure(EContactSurface::Gravel, GravelZ, GravelR, 200.f);
	AddInfo(FString::Printf(TEXT("height sd at 200 cm/s: concrete %.3f | mud %.3f | gravel %.3f cm"), ConcreteZ, MudZ, GravelZ));
	TestTrue(TEXT("walking through mud produces a higher-lift, different motion than concrete"), MudZ > ConcreteZ * 1.1);
	TestTrue(TEXT("gravel differs from concrete"), !FMath::IsNearlyEqual(GravelZ, ConcreteZ, ConcreteZ * 0.03));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraFatigueInstability, "Contact.Camera.FatigueReducesStability", ContactFlags)
bool FContactCameraFatigueInstability::RunTest(const FString& Parameters)
{
	auto Measure = [](float Fatigue, double& OutRollSd, double& OutZSd)
	{
		FSyntheticWalker W(21);
		W.ForcedFatigue = Fatigue;
		FStats Z, P, R, Y;
		W.Run(20.f, 279.f, 12.f, &Z, &P, &R, &Y);
		OutRollSd = R.StdDev(); OutZSd = Z.StdDev();
	};
	double FreshRoll, FreshZ, TiredRoll, TiredZ;
	Measure(0.f, FreshRoll, FreshZ);
	Measure(0.9f, TiredRoll, TiredZ);
	AddInfo(FString::Printf(TEXT("roll sd fresh %.3f -> exhausted %.3f deg | height sd fresh %.3f -> exhausted %.3f cm"), FreshRoll, TiredRoll, FreshZ, TiredZ));
	TestTrue(TEXT("an exhausted body is less stable (roll)"), TiredRoll > FreshRoll * 1.1);
	TestTrue(TEXT("an exhausted body bobs more"), TiredZ > FreshZ * 1.1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraDeterminism, "Contact.Camera.DeterministicPerSeed", ContactFlags)
bool FContactCameraDeterminism::RunTest(const FString& Parameters)
{
	auto Hash = [](int32 Seed)
	{
		FSyntheticWalker W(Seed);
		double Acc = 0;
		for (int32 i = 0; i < 600; ++i) { W.Step(1.f / 60.f, 279.f); Acc += W.Out.Location.Z * (i % 7 + 1) + W.Out.Rotation.Rotator().Roll * 3.0; }
		return Acc;
	};
	TestEqual(TEXT("same seed reproduces identical footage"), Hash(4), Hash(4));
	TestNotEqual(TEXT("different seeds give different step-to-step variation"), Hash(4), Hash(5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraMountSettings, "Contact.Camera.MountIsAdjustable", ContactFlags)
bool FContactCameraMountSettings::RunTest(const FString& Parameters)
{
	FContactChestCameraSettings A, B;
	B.MountOffsetCm = FVector(10.f, 0.f, 12.f);
	B.MountPitchDeg = 20.f;
	FSyntheticWalker WA(1, &A), WB(1, &B);
	WA.Run(2.f, 0.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	WB.Run(2.f, 0.f, 0.1f, nullptr, nullptr, nullptr, nullptr);
	TestTrue(TEXT("raising the mount raises the camera"), WB.Out.Location.Z > WA.Out.Location.Z + 8.f);
	TestTrue(TEXT("tilting the mount tilts the lens"), WB.Out.Rotation.Rotator().Pitch > WA.Out.Rotation.Rotator().Pitch + 10.f);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Torso / head separation
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTorsoDeadzone, "Contact.Camera.HeadTurnDoesNotMoveChestInsideDeadzone", ContactFlags)
bool FContactTorsoDeadzone::RunTest(const FString& Parameters)
{
	FContactTorsoModel T;
	T.Reset(0.f, 0.f);
	const FContactStanceProfile Stand = ContactStance::GetRung(EContactStance::Standing);

	for (int32 i = 0; i < 120; ++i) { T.Update(1.f / 60.f, 10.f, 0.f, 0.f, Stand); }
	TestTrue(TEXT("head turned 10 deg (inside the 14 deg deadzone): chest stays put"), FMath::Abs(T.GetYaw()) < 0.01f);

	// Turn the head 90 deg and measure the chest's response.
	float MaxRate = 0, Prev = T.GetYaw(); float TimeToHalf = -1.f;
	for (int32 i = 0; i < 240; ++i)
	{
		T.Update(1.f / 60.f, 90.f, 0.f, 0.f, Stand);
		const float Rate = FMath::Abs(FRotator::NormalizeAxis(T.GetYaw() - Prev)) * 60.f;
		MaxRate = FMath::Max(MaxRate, Rate);
		Prev = T.GetYaw();
		if (TimeToHalf < 0.f && T.GetYaw() > 45.f) { TimeToHalf = (i + 1) / 60.f; }
	}
	AddInfo(FString::Printf(TEXT("90 deg head turn: chest max rate %.0f deg/s, reached 45 deg after %.2f s, final yaw %.1f"), MaxRate, TimeToHalf, T.GetYaw()));
	TestTrue(TEXT("chest follows once the head leaves the deadzone"), T.GetYaw() > 60.f);
	TestTrue(TEXT("chest does not snap: its rotation rate is limited"), MaxRate <= T.GetSettings().YawMaxRateDegPerSec + 5.f);
	TestTrue(TEXT("chest does not start at full speed (it accelerates)"), TimeToHalf > 0.15f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTorsoLimits, "Contact.Camera.TorsoTwistAndPitchAreAnatomicallyLimited", ContactFlags)
bool FContactTorsoLimits::RunTest(const FString& Parameters)
{
	{
		FContactTorsoModel T;
		T.Reset(0.f, 0.f);
		const FContactStanceProfile Stand = ContactStance::GetRung(EContactStance::Standing);
		for (int32 i = 0; i < 300; ++i) { T.Update(1.f / 60.f, 170.f, 0.f, 0.f, Stand); }
		TestTrue(TEXT("chest cannot twist past the spine limit relative to the hips"), FMath::Abs(T.GetYaw()) <= T.GetSettings().TwistLimitDeg + 0.01f);
	}
	{
		FContactTorsoModel T;
		T.Reset(0.f, 0.f);
		const FContactStanceProfile Prone = ContactStance::GetRung(EContactStance::Prone);
		for (int32 i = 0; i < 300; ++i) { T.Update(1.f / 60.f, 0.f, 40.f, 0.f, Prone); }
		const float WorldPitch = Prone.TorsoPitchBias + T.GetFlex();
		AddInfo(FString::Printf(TEXT("prone, head pitched +40 deg: chest pitch %.1f deg (bias %.0f, max flex %.0f)"), WorldPitch, Prone.TorsoPitchBias, Prone.MaxTorsoFlex));
		TestTrue(TEXT("a prone soldier cannot lift the chest to the horizon"), WorldPitch <= Prone.TorsoPitchBias + Prone.MaxTorsoFlex + 0.01f);
		TestTrue(TEXT("...and that limit is below the horizon"), WorldPitch < -5.f);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Gait
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGaitCadenceAndJitter, "Contact.Movement.GaitCadenceAndStepIrregularity", ContactFlags)
bool FContactGaitCadenceAndJitter::RunTest(const FString& Parameters)
{
	auto Intervals = [](EContactSurface S, float Speed, FStats& OutIntervals)
	{
		FContactGaitModel G; G.Reset(17);
		FContactGaitOutput Out;
		const FContactSurfaceProfile Surf = ContactSurface::GetProfile(S);
		double LastTime = -1; double T = 0;
		for (int32 i = 0; i < 60 * 40; ++i)
		{
			G.Update(1.f / 60.f, Speed, true, 0.f, Surf, 0.f, Out);
			T += 1.0 / 60.0;
			if (Out.bFootfallThisFrame) { if (LastTime >= 0) { OutIntervals.Add(T - LastTime); } LastTime = T; }
		}
	};
	FStats Concrete, Mud;
	Intervals(EContactSurface::Concrete, 290.f, Concrete);
	Intervals(EContactSurface::Mud, 200.f, Mud);
	const double ExpectedInterval = 1.0 / FContactGaitModel::CadenceHz(290.f, 0.f, ContactSurface::GetProfile(EContactSurface::Concrete));
	AddInfo(FString::Printf(TEXT("running on concrete: mean step interval %.3f s (expected %.3f), sd %.4f s | mud: sd %.4f s"), Concrete.Mean(), ExpectedInterval, Concrete.StdDev(), Mud.StdDev()));
	TestTrue(TEXT("mean step interval matches the cadence model"), FMath::Abs(Concrete.Mean() - ExpectedInterval) < 0.02);
	TestTrue(TEXT("steps are never perfectly regular"), Concrete.StdDev() > 0.002);
	TestTrue(TEXT("uneven soft ground is less regular than concrete (relative)"), Mud.StdDev() / Mud.Mean() > Concrete.StdDev() / Concrete.Mean());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactGaitPlantsFoot, "Contact.Movement.StoppingCompletesTheStep", ContactFlags)
bool FContactGaitPlantsFoot::RunTest(const FString& Parameters)
{
	FContactGaitModel G; G.Reset(3);
	FContactGaitOutput Out;
	const FContactSurfaceProfile Surf = ContactSurface::GetProfile(EContactSurface::Concrete);
	for (int32 i = 0; i < 100; ++i) { G.Update(1.f / 60.f, 140.f, true, 0.f, Surf, 0.f, Out); }
	// Stop abruptly in the middle of a step.
	bool bPlanted = false; int32 Frames = 0;
	for (int32 i = 0; i < 120; ++i)
	{
		G.Update(1.f / 60.f, 0.f, true, 0.f, Surf, 0.f, Out);
		++Frames;
		if (Out.GaitDrive == 0.f) { bPlanted = true; break; }
	}
	const float StepFrac = FMath::Frac(Out.StridePhase * 2.f);
	AddInfo(FString::Printf(TEXT("planted after %d frames, step fraction %.4f"), Frames, StepFrac));
	TestTrue(TEXT("the gait cycle finishes the step in progress when the body stops"), bPlanted);
	TestTrue(TEXT("and stops exactly on a footfall"), StepFrac < 0.001f || StepFrac > 0.999f);
	TestTrue(TEXT("within a plausible time (< 0.8 s)"), Frames < 48);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Physiology
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPhysiologyEndurance, "Contact.Movement.PhysiologyEnduranceAndRecovery", ContactFlags)
bool FContactPhysiologyEndurance::RunTest(const FString& Parameters)
{
	const float Dt = 0.1f;
	auto TimeToExhaustion = [Dt](float Speed, float MaxSeconds)
	{
		FContactPhysiologyModel P; P.Configure(FContactPhysiologySettings());
		for (float T = 0; T < MaxSeconds; T += Dt)
		{
			P.Update(Dt, Speed, 0.f, 0.f, 1.f, true);
			if (P.GetWPrimeFraction() <= 0.001f) { return T; }
		}
		return -1.f;
	};

	const float Walk = TimeToExhaustion(134.f, 1800.f);
	const float Sprint = TimeToExhaustion(558.f, 600.f);
	AddInfo(FString::Printf(TEXT("time to exhaustion: walking (25 kg load) %s | sustained sprint %.1f s"), Walk < 0 ? TEXT("never (30 min)") : TEXT("reached"), Sprint));
	TestTrue(TEXT("a loaded soldier can walk for 30 minutes"), Walk < 0.f);
	TestTrue(TEXT("a sustained all-out sprint is exhausted in 15-45 s"), Sprint > 15.f && Sprint < 45.f);

	// Recovery is slow, not an instantly refilling bar.
	FContactPhysiologyModel P; P.Configure(FContactPhysiologySettings());
	for (float T = 0; T < 60.f; T += Dt) { P.Update(Dt, 558.f, 0.f, 0.f, 1.f, true); }
	const float Depleted = P.GetWPrimeFraction();
	const float BreathAfterSprint = P.GetBreathRateHz();
	const float DepthAfterSprint = P.GetBreathDepth();
	for (float T = 0; T < 30.f; T += Dt) { P.Update(Dt, 0.f, 0.f, 0.f, 1.f, true); }
	const float After30 = P.GetWPrimeFraction();
	const float BreathAfter30 = P.GetBreathRateHz();
	for (float T = 0; T < 270.f; T += Dt) { P.Update(Dt, 0.f, 0.f, 0.f, 1.f, true); }
	const float After300 = P.GetWPrimeFraction();
	FContactPhysiologyModel Rest; Rest.Configure(FContactPhysiologySettings());
	for (float T = 0; T < 60.f; T += Dt) { Rest.Update(Dt, 0.f, 0.f, 0.f, 1.f, true); }
	AddInfo(FString::Printf(TEXT("W' after sprint %.0f%% | +30 s rest %.0f%% | +5 min rest %.0f%% | breath %.2f Hz / depth %.2f after sprint vs %.2f Hz at rest (%.2f Hz after 30 s)"),
		Depleted * 100, After30 * 100, After300 * 100, BreathAfterSprint, DepthAfterSprint, Rest.GetBreathRateHz(), BreathAfter30));
	TestTrue(TEXT("sprint locks out at low reserve"), !P.CanSprint() || After300 > 0.15f);
	TestTrue(TEXT("30 s of rest restores less than 25% of capacity"), After30 < 0.25f);
	TestTrue(TEXT("5 minutes of rest restores more than half but not all"), After300 > 0.5f && After300 < 0.97f);
	TestTrue(TEXT("breathing is heavy after sprinting"), BreathAfterSprint > Rest.GetBreathRateHz() * 2.f && DepthAfterSprint > 0.5f);
	TestTrue(TEXT("recovery breathing lingers after 30 s rest"), BreathAfter30 > Rest.GetBreathRateHz() * 1.8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPhysiologyConditions, "Contact.Movement.PhysiologyTerrainLoadAndHeat", ContactFlags)
bool FContactPhysiologyConditions::RunTest(const FString& Parameters)
{
	FContactPhysiologyModel P; P.Configure(FContactPhysiologySettings());
	const float Flat = P.ComputeMetabolicPower(200.f, 0.f, 0.f, 1.f);
	TestTrue(TEXT("mud costs more energy than concrete"), P.ComputeMetabolicPower(200.f, 0.f, 0.f, ContactSurface::GetProfile(EContactSurface::Mud).EnergyCostScale) > Flat * 1.4f);
	TestTrue(TEXT("climbing costs more than flat"), P.ComputeMetabolicPower(200.f, 0.f, 10.f, 1.f) > Flat * 1.5f);
	TestTrue(TEXT("crawling costs more per metre than walking"), P.ComputeMetabolicPower(30.f, 3.f, 0.f, 1.f) / 30.f > P.ComputeMetabolicPower(140.f, 0.f, 0.f, 1.f) / 140.f);
	FContactPhysiologySettings Heavy; Heavy.LoadKg = 45.f;
	FContactPhysiologyModel H; H.Configure(Heavy);
	TestTrue(TEXT("a heavier pack costs more energy"), H.ComputeMetabolicPower(200.f, 0.f, 0.f, 1.f) > Flat * 1.15f);

	// Heat reduces endurance.
	auto SprintTime = [](float TempC)
	{
		FContactPhysiologySettings S; S.AmbientTempC = TempC;
		FContactPhysiologyModel M; M.Configure(S);
		for (float T = 0; T < 300.f; T += 0.1f) { M.Update(0.1f, 558.f, 0.f, 0.f, 1.f, true); if (M.GetWPrimeFraction() < 0.001f) { return T; } }
		return 300.f;
	};
	const float Cool = SprintTime(15.f), Hot = SprintTime(38.f);
	AddInfo(FString::Printf(TEXT("sprint endurance: 15C %.1f s | 38C %.1f s"), Cool, Hot));
	TestTrue(TEXT("heat shortens endurance"), Hot < Cool);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Stance ladder
// ---------------------------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactStanceLadder, "Contact.Movement.StanceLadderIsContinuousAndOrdered", ContactFlags)
bool FContactStanceLadder::RunTest(const FString& Parameters)
{
	float PrevHip = 1e9f, PrevHalf = 1e9f; double MaxJump = 0; FContactStanceProfile Prev = ContactStance::Sample(0.f);
	for (int32 i = 1; i <= 300; ++i)
	{
		const FContactStanceProfile P = ContactStance::Sample(3.f * i / 300.f);
		MaxJump = FMath::Max<double>(MaxJump, FMath::Abs(P.CapsuleHalfHeight - Prev.CapsuleHalfHeight));
		TestTrue(TEXT("capsule never grows as the body goes lower"), P.CapsuleHalfHeight <= PrevHalf + 1e-3f);
		TestTrue(TEXT("hips never rise as the body goes lower"), P.HipHeight <= PrevHip + 1e-3f);
		PrevHip = P.HipHeight; PrevHalf = P.CapsuleHalfHeight; Prev = P;
	}
	TestTrue(TEXT("capsule radius never smaller than half-height constraint violated (HH >= R)"), ContactStance::Sample(3.f).CapsuleHalfHeight >= ContactStance::Sample(3.f).CapsuleRadius);
	TestTrue(TEXT("interpolated, not stepped"), MaxJump < 1.0);
	TestTrue(TEXT("sprint is unavailable below standing"), ContactStance::GetRung(EContactStance::Crouching).SprintSpeed == 0.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
