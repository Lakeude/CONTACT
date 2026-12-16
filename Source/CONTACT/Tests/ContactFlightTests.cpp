// CONTACT - tests: helicopter flight. The tuning file, the pilot's stick (keyboard / mouse / joystick curves), the rotor start and spool, a persistent
// collective, a level hover at about 45 %, tilt that moves the aircraft and costs lift, no automatic braking or levelling, hard-landing damage and
// rotor strikes. The flight tests use the built-in values (ResetToDefaults) so that tuning Config/ContactFlight.ini cannot make them fail.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactWorldTestHarness.h"
#include "ContactFlight.h"
#include "ContactSoldier.h"
#include "ContactUserSettings.h"
#include "ContactVehicle.h"
#include "ContactVehicleSpec.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#define ContactFlightFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace
{
	/** Built-in tuning for the length of a test, and the user's file again afterwards. */
	struct FScopedBuiltInTuning
	{
		FScopedBuiltInTuning() { ContactFlight::ResetToDefaults(); }
		~FScopedBuiltInTuning() { ContactFlight::Reload(); }
	};

	/** A helicopter on a big road with a pilot in the seat. */
	struct FRig
	{
		FContactTestWorld T;
		AContactVehicle* V = nullptr;
		AContactSoldier* Pilot = nullptr;
		FString Slug;

		bool Init(const TCHAR* InSlug, float StartHeightCm = 0.f)
		{
			Slug = InSlug;
			T.AddBox(FVector(0, 0, -50), FVector(4'000'000, 400'000, 100), FRotator::ZeroRotator, EContactSurface::Asphalt);
			V = AContactVehicle::SpawnVehicle(T.World, InSlug, FVector::ZeroVector, FRotator::ZeroRotator);
			if (!V) { return false; }
			T.Tick(60 * 2);
			if (StartHeightCm > 0.f) { V->SetActorLocation(V->GetActorLocation() + FVector(0, 0, StartHeightCm), false, nullptr, ETeleportType::TeleportPhysics); }   // StartHeightCm: how far above its resting place
			Pilot = T.SpawnAs<AContactSoldier>(V->GetActorLocation() + FVector(0, 0, 300));
			APlayerController* PC = T.World->SpawnActor<APlayerController>();
			PC->Possess(Pilot);
			V->TryEnter(Pilot);
			T.Tick(10);
			return true;
		}

		const ContactFlight::FHeliTuning& Tuning() const { return ContactFlight::Heli(Slug); }
		float Agl() const { return V->GetAltitudeAglCm() * 0.01f; }

		/** Hands on the controls for some frames: cyclic pitch (+ nose down), roll, pedal, collective rate, collective set (negative = leave). */
		void Fly(int32 Frames, float Pitch, float Roll, float Pedal, float CollRate, float CollSet)
		{
			T.Tick(Frames, [&](int32) { V->SetHeliInput(Pitch, Roll, Pedal, CollRate, CollSet); });
		}

		/** Engine on, wait for the rotor to come up. */
		void StartEngine()
		{
			V->SetEngineRequested(true);
			Fly(static_cast<int32>(60.f * (Tuning().StartSeconds + Tuning().SpoolUpSeconds + 1.5f)), 0, 0, 0, 0, 0.f);
		}

		/** Up to the given height above the ground and settle into a hover there. */
		void HoverAt(float HeightM)
		{
			StartEngine();
			const float Hover = Tuning().HoverCollective;
			for (int32 i = 0; i < 60 * 30 && Agl() < HeightM; ++i) { Fly(1, 0, 0, 0, 0, Hover + 0.09f); }
			Fly(60 * 14, 0, 0, 0, 0, Hover);
		}
	};
}

// -------------------------------------------------------------------------------------------------------------------- the tuning file
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightConfigParsesTest, "Contact.Flight.TheConfigFileParsesAndPerModelValuesOverrideTheDefaults", ContactFlightFlags)
bool FContactFlightConfigParsesTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	ContactFlight::LoadFromText(TEXT("; a comment\n[Heli]\nHoverCollective=0.52\nPitchRateMaxDegS=21\n\n[Heli.light-helicopter]\nPitchRateMaxDegS=77\n[Controls]\nMouseCyclic=True\nCyclicExpo=0.8\nCyclicPitchAxis=Joystick_Y\nCollectiveAxis=Joystick_Z\nCollectiveAxisBipolar=False\n"));
	TestEqual(TEXT("[Heli] sets the default hover collective"), ContactFlight::Heli(TEXT("utility-helicopter")).HoverCollective, 0.52f);
	TestEqual(TEXT("[Heli] sets a key for a model with no section of its own"), ContactFlight::Heli(TEXT("some-other-helicopter")).PitchRateMaxDegS, 21.f);
	TestEqual(TEXT("[Heli.slug] overrides [Heli] for that model"), ContactFlight::Heli(TEXT("light-helicopter")).PitchRateMaxDegS, 77.f);
	TestEqual(TEXT("...and the other model keeps [Heli]'s value"), ContactFlight::Heli(TEXT("utility-helicopter")).PitchRateMaxDegS, 21.f);
	TestTrue(TEXT("a key the file does not name keeps the built-in value"), FMath::IsNearlyEqual(ContactFlight::Heli(TEXT("light-helicopter")).YawRateMaxDegS, 70.f));
	const ContactFlight::FControlTuning& C = ContactFlight::Controls();
	TestTrue(TEXT("[Controls] MouseCyclic"), C.bMouseCyclic);
	TestEqual(TEXT("[Controls] CyclicExpo"), C.Cyclic.Expo, 0.8f);
	TestEqual(TEXT("[Controls] an axis name"), C.CyclicPitchAxis, FString(TEXT("Joystick_Y")));
	TestEqual(TEXT("[Controls] a collective lever"), C.CollectiveAxis, FString(TEXT("Joystick_Z")));
	TestFalse(TEXT("[Controls] a 0..1 lever"), C.bCollectiveAxisBipolar);

	// Nonsense is clamped to something that still flies, never trusted.
	ContactFlight::LoadFromText(TEXT("[Heli]\nHoverCollective=7\nThrustLagS=-4\nSpoolUpSeconds=0\nHardLandingMS=0\nCrashLandingMS=0\n[Controls]\nCyclicSensitivity=500\nCyclicDeadzone=0.99\nCyclicExpo=9\n"));
	const ContactFlight::FHeliTuning& H = ContactFlight::Heli(TEXT("light-helicopter"));
	TestTrue(TEXT("a silly hover collective is clamped"), H.HoverCollective <= 0.9f && H.HoverCollective >= 0.15f);
	TestTrue(TEXT("a silly lag is clamped"), H.ThrustLagS > 0.f);
	TestTrue(TEXT("a zero spool time is clamped"), H.SpoolUpSeconds >= 0.5f);
	TestTrue(TEXT("the crash speed is above the hard-landing speed"), H.CrashLandingMS > H.HardLandingMS && H.HardLandingMS > 0.f);
	TestTrue(TEXT("a control curve is clamped"), ContactFlight::Controls().Cyclic.Deadzone <= 0.6f && ContactFlight::Controls().Cyclic.Expo <= 1.f);

	// The default file is complete: loading it back changes nothing.
	ContactFlight::ResetToDefaults();
	const ContactFlight::FHeliTuning Before = ContactFlight::Heli(TEXT("utility-helicopter"));
	const ContactFlight::FControlTuning CBefore = ContactFlight::Controls();
	ContactFlight::LoadFromText(ContactFlight::DefaultFileText());
	const ContactFlight::FHeliTuning& After = ContactFlight::Heli(TEXT("utility-helicopter"));
	TestEqual(TEXT("round trip: hover collective"), After.HoverCollective, Before.HoverCollective);
	TestEqual(TEXT("round trip: spool-up"), After.SpoolUpSeconds, Before.SpoolUpSeconds);
	TestEqual(TEXT("round trip: rotor radius"), After.RotorRadiusCm, Before.RotorRadiusCm);
	TestEqual(TEXT("round trip: crash speed"), After.CrashLandingMS, Before.CrashLandingMS);
	TestEqual(TEXT("round trip: cyclic expo"), ContactFlight::Controls().Cyclic.Expo, CBefore.Cyclic.Expo);
	TestEqual(TEXT("round trip: axis"), ContactFlight::Controls().CyclicRollAxis, CBefore.CyclicRollAxis);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightShippedConfigTest, "Contact.Flight.TheShippedConfigFileExistsAndNamesEveryValue", ContactFlightFlags)
bool FContactFlightShippedConfigTest::RunTest(const FString& Parameters)
{
	FString File;
	if (!TestTrue(*FString::Printf(TEXT("Config/ContactFlight.ini exists (%s)"), *ContactFlight::ConfigPath()), FFileHelper::LoadFileToString(File, *ContactFlight::ConfigPath()))) { return false; }
	// Every "Key=" the complete default file has must be in the shipped one, so that every value really is in the one file (the player may have changed the numbers).
	TArray<FString> Lines;
	ContactFlight::DefaultFileText().ParseIntoArrayLines(Lines);
	int32 Keys = 0;
	for (const FString& Line : Lines)
	{
		FString Key, Value;
		if (Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("[")) || !Line.Split(TEXT("="), &Key, &Value)) { continue; }
		++Keys;
		TestTrue(*FString::Printf(TEXT("the file names %s"), *Key), File.Contains(Key + TEXT("=")));
	}
	TestTrue(*FString::Printf(TEXT("the default file has plenty of values (%d)"), Keys), Keys > 60);
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- the stick
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightStickCurvesTest, "Contact.Flight.ControlCurvesApplyDeadzoneExpoSensitivityAndInvert", ContactFlightFlags)
bool FContactFlightStickCurvesTest::RunTest(const FString& Parameters)
{
	using namespace ContactFlight;
	FAxisShape S;
	TestEqual(TEXT("linear: half is half"), Shape(0.5f, S), 0.5f);
	TestEqual(TEXT("linear: full is full"), Shape(1.f, S), 1.f);
	TestEqual(TEXT("left is the same, negative"), Shape(-0.5f, S), -0.5f);
	S.Deadzone = 0.1f;
	TestEqual(TEXT("inside the dead zone is nothing"), Shape(0.08f, S), 0.f);
	TestTrue(TEXT("the rest starts from zero (no jump)"), Shape(0.1001f, S) < 0.01f);
	TestEqual(TEXT("and still reaches full"), Shape(1.f, S), 1.f);
	S = FAxisShape(); S.Expo = 1.f;
	TestTrue(TEXT("full expo: fine control near the centre (half stick gives an eighth)"), FMath::IsNearlyEqual(Shape(0.5f, S), 0.125f, 1e-4f));
	TestEqual(TEXT("...and full range at the end"), Shape(1.f, S), 1.f);
	S = FAxisShape(); S.Sensitivity = 2.f;
	TestEqual(TEXT("sensitivity 2: half stick is full"), Shape(0.5f, S), 1.f);
	TestEqual(TEXT("the result never exceeds full"), Shape(0.9f, S), 1.f);
	S = FAxisShape(); S.bInvert = true;
	TestEqual(TEXT("invert"), Shape(0.5f, S), -0.5f);
	TestEqual(TEXT("garbage in is zero out"), Shape(std::numeric_limits<float>::quiet_NaN(), FAxisShape()), 0.f);

	// The keyboard stick takes time to travel and time to come back: no jump from centre to full.
	FControlTuning C;
	FPilotStick Stick; FPilotRaw Raw; FPilotPrefs Prefs;
	Raw.KeyPitch = 1.f;
	FPilotCommand Out;
	for (int32 i = 0; i < 6; ++i) { Out = Stick.Step(0.05f, Raw, C, Prefs); }   // 0.3 s
	TestTrue(*FString::Printf(TEXT("a key held 0.3 s is part way (%.2f)"), Out.Pitch), Out.Pitch > 0.1f && Out.Pitch < 0.95f);
	for (int32 i = 0; i < 30; ++i) { Out = Stick.Step(0.05f, Raw, C, Prefs); }
	TestEqual(TEXT("a key held for a second reaches full"), Out.Pitch, 1.f);
	Raw.KeyPitch = 0.f;
	Out = Stick.Step(0.05f, Raw, C, Prefs);
	TestTrue(*FString::Printf(TEXT("released, the stick does not snap back (%.2f)"), Out.Pitch), Out.Pitch > 0.7f);
	for (int32 i = 0; i < 40; ++i) { Out = Stick.Step(0.05f, Raw, C, Prefs); }
	TestEqual(TEXT("it comes back to the centre in the end"), Out.Pitch, 0.f);

	// A joystick axis is used directly (through the curve); a key and a stick do not add up.
	FPilotStick Stick2; FPilotRaw R2; R2.bAxisRoll = true; R2.AxisRoll = 0.6f; R2.KeyRoll = 1.f;
	for (int32 i = 0; i < 40; ++i) { Out = Stick2.Step(0.05f, R2, C, Prefs); }
	TestTrue(*FString::Printf(TEXT("the strongest source wins, they do not add (%.2f)"), Out.Roll), Out.Roll <= 1.f && Out.Roll > 0.9f);
	FPilotStick Stick3; FPilotRaw R3; R3.bAxisPitch = true; R3.AxisPitch = 0.5f;
	Out = Stick3.Step(0.016f, R3, C, FPilotPrefs());
	const float Plain = Out.Pitch;
	FPilotPrefs Invert; Invert.bInvertPitch = true;
	TestEqual(TEXT("invert-pitch preference flips the stick"), FPilotStick().Step(0.016f, R3, C, Invert).Pitch, -Plain);
	FPilotPrefs Sens; Sens.CyclicSensitivity = 0.5f;
	TestTrue(TEXT("cyclic-sensitivity preference scales the stick"), FPilotStick().Step(0.016f, R3, C, Sens).Pitch < Plain * 0.6f);
	FPilotPrefs Zone; Zone.JoystickDeadzone = 0.6f;
	TestEqual(TEXT("dead-zone preference"), FPilotStick().Step(0.016f, R3, C, Zone).Pitch, 0.f);

	// The mouse as the cyclic stick: it integrates, and stays where it is left unless the file says it drifts back.
	FControlTuning M; M.bMouseCyclic = true; M.MouseCyclicPerCount = 0.01f;
	FPilotStick MS; FPilotRaw RM; RM.MouseDX = 20.f; RM.MouseDY = -10.f;
	Out = MS.Step(0.016f, RM, M, FPilotPrefs());
	TestTrue(*FString::Printf(TEXT("mouse right = stick right (%.2f)"), Out.Roll), Out.Roll > 0.1f);
	TestTrue(*FString::Printf(TEXT("mouse back = stick back (%.2f)"), Out.Pitch), Out.Pitch < 0.f);
	RM = FPilotRaw();
	const float Kept = MS.Step(0.5f, RM, M, FPilotPrefs()).Roll;
	TestTrue(TEXT("the mouse stick stays where it was left"), Kept > 0.1f);
	FPilotPrefs MouseOff; MouseOff.MouseCyclic = 0;
	TestEqual(TEXT("the preference turns mouse-cyclic off"), MS.Step(0.016f, RM, M, MouseOff).Roll, 0.f);

	// Collective: keys give a rate, the wheel steps, a throttle lever sets it.
	FPilotRaw RC; RC.CollectiveKeys = 1.f;
	TestTrue(TEXT("collective key = a rate, no set"), FPilotStick().Step(0.016f, RC, C, FPilotPrefs()).CollectiveRate > 0.f && FPilotStick().Step(0.016f, RC, C, FPilotPrefs()).CollectiveSet < 0.f);
	RC = FPilotRaw(); RC.CollectiveWheel = 2.f;
	TestTrue(TEXT("two wheel notches move the lever two steps"), FMath::IsNearlyEqual(FPilotStick().Step(0.1f, RC, C, FPilotPrefs()).CollectiveRate * 0.1f, 2.f * C.CollectiveWheelStep, 1e-4f));
	RC = FPilotRaw(); RC.bCollectiveAxis = true; RC.CollectiveAxis = 0.f;
	TestEqual(TEXT("a bipolar throttle lever at its middle is half collective"), FPilotStick().Step(0.016f, RC, C, FPilotPrefs()).CollectiveSet, 0.5f);
	RC.CollectiveAxis = 1.f;
	TestEqual(TEXT("...and at the top is full"), FPilotStick().Step(0.016f, RC, C, FPilotPrefs()).CollectiveSet, 1.f);
	FControlTuning Uni = C; Uni.bCollectiveAxisBipolar = false; RC.CollectiveAxis = 0.3f;
	TestEqual(TEXT("a 0..1 lever is used as it is"), FPilotStick().Step(0.016f, RC, Uni, FPilotPrefs()).CollectiveSet, 0.3f);

	// The user's own settings clamp.
	UContactUserSettings* U = NewObject<UContactUserSettings>();
	U->HeliCyclicSensitivity = 99.f; U->HeliCyclicExpo = 5.f; U->HeliMouseCyclic = 9; U->HeliJoystickDeadzone = 3.f; U->HeliPedalSensitivity = -2.f;
	U->ClampValues();
	TestTrue(TEXT("helicopter preferences are clamped to sensible ranges"), U->HeliCyclicSensitivity <= 3.f && U->HeliCyclicExpo <= 1.f && U->HeliMouseCyclic <= 1 && U->HeliJoystickDeadzone <= 0.5f && U->HeliPedalSensitivity >= 0.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightRotorSpoolTest, "Contact.Flight.TheRotorStartsSpoolsUpAndRunsDownWithTheEngine", ContactFlightFlags)
bool FContactFlightRotorSpoolTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	const ContactFlight::FHeliTuning& T = ContactFlight::Heli(TEXT("utility-helicopter"));
	float Nr = 0.f;
	for (float t = 0.f; t < T.StartSeconds; t += 0.01f) { Nr = ContactFlight::StepRotorSpeed(T, Nr, true, 0.01f); }
	TestTrue(*FString::Printf(TEXT("after the start time the rotor is at idle (%.2f)"), Nr), FMath::IsNearlyEqual(Nr, T.IdleRotorFraction, 0.03f));
	for (float t = 0.f; t < T.SpoolUpSeconds * 0.5f; t += 0.01f) { Nr = ContactFlight::StepRotorSpeed(T, Nr, true, 0.01f); }
	TestTrue(*FString::Printf(TEXT("half way through the spool-up it is between idle and full (%.2f)"), Nr), Nr > T.IdleRotorFraction + 0.1f && Nr < 0.95f);
	for (float t = 0.f; t < T.SpoolUpSeconds; t += 0.01f) { Nr = ContactFlight::StepRotorSpeed(T, Nr, true, 0.01f); }
	TestEqual(TEXT("then it is at full speed"), Nr, 1.f);
	for (float t = 0.f; t < 10.f; t += 0.01f) { Nr = ContactFlight::StepRotorSpeed(T, Nr, false, 0.01f); }
	TestTrue(*FString::Printf(TEXT("engine off: it runs down slowly, not at once (%.2f after 10 s)"), Nr), Nr > 0.7f && Nr < 1.f);
	for (float t = 0.f; t < T.SpoolDownSeconds; t += 0.01f) { Nr = ContactFlight::StepRotorSpeed(T, Nr, false, 0.01f); }
	TestEqual(TEXT("and stops in the end"), Nr, 0.f);
	TestEqual(TEXT("at hover collective and full rotor speed the thrust is exactly the weight"), ContactFlight::ThrustOverWeight(T, T.HoverCollective, 1.f), 1.f);
	TestTrue(TEXT("a slow rotor cannot lift the aircraft whatever the collective"), ContactFlight::ThrustOverWeight(T, 1.f, 0.4f) < 1.f);
	TestTrue(TEXT("hover is about 45 % collective"), FMath::IsNearlyEqual(T.HoverCollective, 0.45f, 0.02f));
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- flying
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightCollectiveIsPersistentTest, "Contact.Flight.TheCollectiveStaysWhereItIsSetAndTheEngineNeedsAPilot", ContactFlightFlags)
bool FContactFlightCollectiveIsPersistentTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	FRig R;
	if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter")))) { return false; }
	TestFalse(TEXT("the engine is off at the start"), R.V->IsEngineRequested());
	TestEqual(TEXT("the collective is down"), R.V->GetCollective(), 0.f);
	TestEqual(TEXT("the rotor is still"), R.V->GetRotorSpeed(), 0.f);

	R.Fly(60, 0, 0, 0, 0, 0.f);
	TestEqual(TEXT("no engine, no spool"), R.V->GetRotorSpeed(), 0.f);
	R.V->SetEngineRequested(true);
	R.Fly(static_cast<int32>(60 * R.Tuning().StartSeconds * 0.5f), 0, 0, 0, 0, 0.f);
	TestTrue(*FString::Printf(TEXT("the starter is turning the rotor (%.2f)"), R.V->GetRotorSpeed()), R.V->GetRotorSpeed() > 0.05f && R.V->GetRotorSpeed() < R.Tuning().IdleRotorFraction);
	R.Fly(60 * 12, 0, 0, 0, 0, 0.f);
	TestTrue(*FString::Printf(TEXT("the rotor reaches full speed (%.2f)"), R.V->GetRotorSpeed()), R.V->GetRotorSpeed() > 0.97f);
	TestTrue(*FString::Printf(TEXT("on the ground at flat collective it stays down (%.1f m)"), R.Agl()), R.Agl() < 0.6f);

	// A key held moves the lever at a rate; letting go leaves it where it is.
	R.Fly(60, 0, 0, 0, 0.30f, -1.f);
	const float Raised = R.V->GetCollective();
	TestTrue(*FString::Printf(TEXT("a second of the collective-up key raises the lever (%.2f)"), Raised), Raised > 0.2f && Raised < 0.4f);
	R.Fly(60 * 3, 0, 0, 0, 0.f, -1.f);
	TestTrue(*FString::Printf(TEXT("letting go: the lever stays (%.3f to %.3f)"), Raised, R.V->GetCollective()), FMath::IsNearlyEqual(R.V->GetCollective(), Raised, 0.005f));
	R.Fly(60 * 10, 0, 0, 0, 1.f, -1.f);
	TestEqual(TEXT("the lever stops at its upper stop"), R.V->GetCollective(), 1.f);
	R.Fly(60 * 10, 0, 0, 0, -1.f, -1.f);
	TestEqual(TEXT("and at its lower stop"), R.V->GetCollective(), 0.f);

	// A pilotless aircraft cannot be started and a pilot who gets out leaves it with the engine off.
	FRig Empty;
	if (Empty.Init(TEXT("light-helicopter")))
	{
		Empty.V->Exit(Empty.Pilot);
		Empty.V->SetEngineRequested(true);
		Empty.T.Tick(60 * 3);
		TestFalse(TEXT("nobody in the seat: the engine does not start"), Empty.V->IsEngineRequested());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightHoverTest, "Contact.Flight.AboutFortyFivePercentCollectiveHoldsALevelHover", ContactFlightFlags)
bool FContactFlightHoverTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	for (const TCHAR* Slug : { TEXT("light-helicopter"), TEXT("utility-helicopter") })
	{
		FRig R;
		if (!TestTrue(Slug, R.Init(Slug))) { continue; }
		R.StartEngine();
		const float Hover = R.Tuning().HoverCollective;
		// Below the hover collective it stays on the ground.
		R.Fly(60 * 3, 0, 0, 0, 0, Hover - 0.08f);
		TestTrue(*FString::Printf(TEXT("%s: 8 points under hover collective it does not lift (%.1f m)"), Slug, R.Agl()), R.Agl() < 0.8f);
		// Over it, it climbs.
		float Max = 0.f;
		for (int32 i = 0; i < 60 * 25 && R.Agl() < 12.f; ++i) { R.Fly(1, 0, 0, 0, 0, Hover + 0.09f); Max = FMath::Max(Max, R.Agl()); }
		TestTrue(*FString::Printf(TEXT("%s: with more collective it climbs (%.1f m)"), Slug, Max), Max > 10.f);
		TestTrue(*FString::Printf(TEXT("%s: it is climbing at %.1f m/s"), Slug, R.V->GetClimbRateMS()), R.V->GetClimbRateMS() > 1.f);

		// At the hover collective the climb dies away and it holds height with no stick.
		R.Fly(60 * 14, 0, 0, 0, 0, Hover);
		const float H0 = R.Agl();
		float VzMax = 0.f, Drift = 0.f;
		for (int32 i = 0; i < 60 * 8; ++i) { R.Fly(1, 0, 0, 0, 0, Hover); VzMax = FMath::Max(VzMax, FMath::Abs(R.V->GetClimbRateMS())); Drift = FMath::Max(Drift, FMath::Abs(R.Agl() - H0)); }
		AddInfo(FString::Printf(TEXT("%s: hover at %.1f m, vertical speed up to %.2f m/s, drift %.2f m, tilt %.1f deg"), Slug, H0, VzMax, Drift,
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(R.V->GetActorUpVector().Z), -1.f, 1.f)))));
		TestTrue(*FString::Printf(TEXT("%s: at hover collective it holds a level hover (vertical speed %.2f m/s, drift %.2f m)"), Slug, VzMax, Drift), VzMax < 0.6f && Drift < 1.0f);
		TestTrue(*FString::Printf(TEXT("%s: ...and thrust is the weight (%.3f)"), Slug, R.V->GetThrustOverWeight()), FMath::IsNearlyEqual(R.V->GetThrustOverWeight(), 1.f, 0.05f));
		TestTrue(*FString::Printf(TEXT("%s: it stays where it is (drifted %.1f m sideways)"), Slug, FVector::Dist2D(R.V->GetActorLocation(), FVector::ZeroVector) * 0.01), FVector::Dist2D(R.V->GetActorLocation(), FVector::ZeroVector) * 0.01 < 12.0);
		// Lower the lever: it sinks, and the lever stays low.
		R.Fly(60 * 3, 0, 0, 0, 0, Hover - 0.10f);
		TestTrue(*FString::Printf(TEXT("%s: less collective, it descends (%.2f m/s)"), Slug, R.V->GetClimbRateMS()), R.V->GetClimbRateMS() < -0.5f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightTiltTest, "Contact.Flight.TiltingMovesTheAircraftAndCostsLiftSoMoreCollectiveIsNeeded", ContactFlightFlags)
bool FContactFlightTiltTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	float DropWithout = 0.f, DropWith = 0.f, SpeedWithout = 0.f;
	for (int32 Run = 0; Run < 2; ++Run)
	{
		FRig R;
		if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter")))) { return false; }
		R.HoverAt(20.f);
		const float Hover = R.Tuning().HoverCollective;
		const float H0 = R.Agl();
		// Nose down to about 25 degrees, then the stick back to centre: the attitude must stay.
		const float TargetTilt = 25.f;
		for (int32 i = 0; i < 60 * 6; ++i)
		{
			const float Tilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(R.V->GetActorUpVector().Z), -1.f, 1.f)));
			if (Tilt >= TargetTilt) { break; }
			R.Fly(1, 0.4f, 0, 0, 0, Hover);
		}
		const float Tilt0 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(R.V->GetActorUpVector().Z), -1.f, 1.f)));
		TestTrue(*FString::Printf(TEXT("nose went down (%.1f deg tilt, nose Z %.2f)"), Tilt0, R.V->GetActorForwardVector().Z), Tilt0 > 20.f && R.V->GetActorForwardVector().Z < -0.2f);
		// Collective for the rest of the run: unchanged (Run 0) or raised by 1/cos(tilt) (Run 1).
		const float Collective = Run == 0 ? Hover : Hover / FMath::Cos(FMath::DegreesToRadians(Tilt0)) * 1.03f;
		float MinVz = 1e9f;
		for (int32 i = 0; i < 60 * 3; ++i) { R.Fly(1, 0, 0, 0, 0, Collective); MinVz = FMath::Min(MinVz, R.V->GetClimbRateMS()); }
		const float Tilt1 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(R.V->GetActorUpVector().Z), -1.f, 1.f)));
		TestTrue(*FString::Printf(TEXT("run %d: with the stick at the centre the aircraft stays tilted: nothing levels it (%.1f -> %.1f deg)"), Run, Tilt0, Tilt1), Tilt1 > Tilt0 - 4.f);
		TestTrue(*FString::Printf(TEXT("run %d: it is moving forward (%.1f m/s)"), Run, R.V->GetForwardSpeedMS()), R.V->GetForwardSpeedMS() > 4.f);
		(Run == 0 ? DropWithout : DropWith) = H0 - R.Agl();
		if (Run == 0) { SpeedWithout = R.V->GetForwardSpeedMS(); }
		AddInfo(FString::Printf(TEXT("run %d (%s): tilt %.1f deg, %.1f m/s forward, %.1f m height change over 3 s, lowest vertical speed %.2f m/s"), Run, Run == 0 ? TEXT("hover collective") : TEXT("collective raised for the tilt"), Tilt1, R.V->GetForwardSpeedMS(), H0 - R.Agl(), MinVz));
	}
	TestTrue(*FString::Printf(TEXT("tilted at the hover collective it sinks (%.1f m lost)"), DropWithout), DropWithout > 0.5f);
	TestTrue(*FString::Printf(TEXT("with the collective raised for the tilt it keeps its height much better (%.1f m lost against %.1f m)"), DropWith, DropWithout), DropWith < DropWithout - 0.7f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightNoAutoBrakeTest, "Contact.Flight.NothingBrakesOrLevelsItAndStoppingNeedsAFlare", ContactFlightFlags)
bool FContactFlightNoAutoBrakeTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	FRig R;
	if (!TestTrue(TEXT("rig"), R.Init(TEXT("utility-helicopter")))) { return false; }
	R.HoverAt(25.f);
	const float Hover = R.Tuning().HoverCollective;
	auto Pitch = [&R]() { return FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(-R.V->GetActorForwardVector().Z), -1.f, 1.f))); };   // nose down positive
	// Nose down about 12 degrees and level out again.
	for (int32 i = 0; i < 60 * 6 && Pitch() < 12.f; ++i) { R.Fly(1, 0.5f, 0, 0, 0, Hover); }
	for (int32 i = 0; i < 60 * 8; ++i) { R.Fly(1, 0, 0, 0, 0, Hover * 1.02f); }
	const float Pitch1 = Pitch();
	TestTrue(*FString::Printf(TEXT("the stick is centred and the nose is still down: no self-levelling (%.1f deg)"), Pitch1), Pitch1 > 6.f);
	for (int32 i = 0; i < 60 * 8 && Pitch() > 0.5f; ++i) { R.Fly(1, -0.5f, 0, 0, 0, Hover * 1.02f); }
	R.Fly(60 * 2, 0, 0, 0, 0, Hover);
	const float Cruise = R.V->GetForwardSpeedMS();
	TestTrue(*FString::Printf(TEXT("it is flying forward (%.1f m/s) with the nose near level (%.1f deg)"), Cruise, Pitch()), Cruise > 4.f && FMath::Abs(Pitch()) < 5.f);
	// Level, stick centred, no brake: it keeps its speed for ten seconds.
	// (The pilot holds the nose level by hand, as one has to: any attitude that is left alone stays, and a few degrees of nose-up is a brake.)
	for (int32 i = 0; i < 60 * 10; ++i) { R.Fly(1, FMath::Clamp(-0.1f * Pitch(), -0.5f, 0.5f), 0, 0, 0, Hover); }
	const float Later = R.V->GetForwardSpeedMS();
	AddInfo(FString::Printf(TEXT("cruise %.1f m/s, ten seconds later %.1f m/s with no input (nose %.1f deg down, climb %.2f m/s, %.1f m up)"), Cruise, Later, Pitch(), R.V->GetClimbRateMS(), R.Agl()));
	TestTrue(*FString::Printf(TEXT("level with nothing touched it does not stop (%.1f m/s -> %.1f m/s)"), Cruise, Later), Later > Cruise * 0.6f);
	// A flare (nose up) is what slows it.
	for (int32 i = 0; i < 60 * 8 && Pitch() > -18.f; ++i) { R.Fly(1, -0.6f, 0, 0, 0, Hover * 1.04f); }
	R.Fly(60 * 3, 0, 0, 0, 0, Hover * 1.04f);
	TestTrue(*FString::Printf(TEXT("a flare slows it (%.1f m/s -> %.1f m/s)"), Later, R.V->GetForwardSpeedMS()), R.V->GetForwardSpeedMS() < Later * 0.55f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightPedalsTest, "Contact.Flight.PedalsYawTheAircraftAndItHoldsItsHeading", ContactFlightFlags)
bool FContactFlightPedalsTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	FRig R;
	if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter")))) { return false; }
	R.HoverAt(15.f);
	const float Hover = R.Tuning().HoverCollective;
	const float Yaw0 = R.V->GetActorRotation().Yaw;
	R.Fly(60 * 2, 0, 0, 1.f, 0, Hover);
	const float Right = FMath::FindDeltaAngleDegrees(Yaw0, R.V->GetActorRotation().Yaw);
	TestTrue(*FString::Printf(TEXT("right pedal turns the nose right (%.0f deg in 2 s)"), Right), Right > 50.f);
	R.Fly(60 * 3, 0, 0, 0, 0, Hover);
	const float Yaw1 = R.V->GetActorRotation().Yaw;
	R.Fly(60 * 3, 0, 0, 0, 0, Hover);
	TestTrue(*FString::Printf(TEXT("pedals centred: it holds its heading (%.1f deg in 3 s)"), FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw1, R.V->GetActorRotation().Yaw))), FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw1, R.V->GetActorRotation().Yaw)) < 6.f);
	const float Yaw2 = R.V->GetActorRotation().Yaw;
	R.Fly(60 * 2, 0, 0, -1.f, 0, Hover);
	TestTrue(*FString::Printf(TEXT("left pedal turns it back left (%.0f deg)"), FMath::FindDeltaAngleDegrees(Yaw2, R.V->GetActorRotation().Yaw)), FMath::FindDeltaAngleDegrees(Yaw2, R.V->GetActorRotation().Yaw) < -50.f);
	// Roll: right cyclic puts the right side down and the aircraft keeps the bank.
	R.Fly(60 * 1, 0, 0.5f, 0, 0, Hover);
	R.Fly(60 * 2, 0, 0, 0, 0, Hover);
	TestTrue(*FString::Printf(TEXT("right cyclic banks it right and it keeps the bank (right vector Z %.2f)"), R.V->GetActorRightVector().Z), R.V->GetActorRightVector().Z < -0.12f);
	return true;
}

// -------------------------------------------------------------------------------------------------------------------- damage
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightHardLandingTest, "Contact.Flight.HardLandingsDamageTheAirframeAndAGentleOneDoesNot", ContactFlightFlags)
bool FContactFlightHardLandingTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	{
		FRig R;
		if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter"), 20.f))) { return false; }
		R.T.Tick(60 * 3);
		TestTrue(*FString::Printf(TEXT("a drop of 20 cm is a gentle landing: no damage (%.3f)"), R.V->GetAirframeHealth()), R.V->GetAirframeHealth() > 0.99f && R.V->GetRotorHealth() > 0.99f);
	}
	{
		FRig R;
		if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter"), 300.f))) { return false; }
		int32 HardEvents = 0;
		R.V->OnHeliEvent.AddLambda([&HardEvents](uint8 Kind, const FVector&, float) { if (Kind == 0) { ++HardEvents; } });
		R.T.Tick(60 * 4);
		const float Health = R.V->GetAirframeHealth();
		AddInfo(FString::Printf(TEXT("dropped from 3 m: airframe %.2f, rotor %.2f, hard-landing events %d"), Health, R.V->GetRotorHealth(), HardEvents));
		TestTrue(*FString::Printf(TEXT("a 3 m drop damages the airframe but does not wreck it (%.2f)"), Health), Health < 0.95f && Health > 0.05f);
		TestTrue(*FString::Printf(TEXT("a hard-landing event was raised (%d)"), HardEvents), HardEvents >= 1);
		TestTrue(TEXT("a damaged rotor follows a hard landing, or at least is not better than new"), R.V->GetRotorHealth() <= 1.f);
		TestFalse(TEXT("still flyable"), R.V->IsWrecked());
	}
	{
		FRig R;
		if (!TestTrue(TEXT("rig"), R.Init(TEXT("utility-helicopter"), 2500.f))) { return false; }
		R.T.Tick(60 * 6);
		TestTrue(*FString::Printf(TEXT("a 25 m fall wrecks it (airframe %.2f, rotor %.2f)"), R.V->GetAirframeHealth(), R.V->GetRotorHealth()), R.V->IsWrecked());
		R.V->SetEngineRequested(true);
		TestFalse(TEXT("a wreck cannot be started"), R.V->IsEngineRequested());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightRotorStrikeTest, "Contact.Flight.ASpinningRotorThatHitsSomethingIsDamagedAndSlowed", ContactFlightFlags)
bool FContactFlightRotorStrikeTest::RunTest(const FString& Parameters)
{
	FScopedBuiltInTuning Scope;
	float RotorWith = 1.f, SpeedWith = 1.f, RotorWithout = 1.f;
	for (int32 Run = 0; Run < 2; ++Run)
	{
		FRig R;
		if (!TestTrue(TEXT("rig"), R.Init(TEXT("light-helicopter")))) { return false; }
		if (Run == 0)
		{
			const float RadiusCm = R.V->GetRotorRadiusCm();
			TestTrue(*FString::Printf(TEXT("the rotor has a radius (%.0f cm)"), RadiusCm), RadiusCm > 300.f);
			R.T.AddBox(FVector(0.f, RadiusCm * 0.93f, 450.f), FVector(30.f, 30.f, 900.f), FRotator::ZeroRotator, EContactSurface::Concrete);   // a post just inside the blade tips
		}
		int32 Strikes = 0;
		R.V->OnHeliEvent.AddLambda([&Strikes](uint8 Kind, const FVector&, float) { if (Kind == 1) { ++Strikes; } });
		R.StartEngine();
		R.Fly(60 * 2, 0, 0, 0, 0, 0.f);
		if (Run == 0) { RotorWith = R.V->GetRotorHealth(); SpeedWith = R.V->GetRotorSpeed(); AddInfo(FString::Printf(TEXT("with a post at the blade tips: rotor health %.2f, speed %.2f, %d strikes"), RotorWith, SpeedWith, Strikes)); TestTrue(TEXT("a strike was reported"), Strikes >= 1); }
		else { RotorWithout = R.V->GetRotorHealth(); }
	}
	TestTrue(*FString::Printf(TEXT("a blade hitting a post damages the rotor (%.2f)"), RotorWith), RotorWith < 0.9f);
	TestTrue(*FString::Printf(TEXT("...and slows it (rotor speed %.2f)"), SpeedWith), SpeedWith < 0.95f);
	TestTrue(*FString::Printf(TEXT("with nothing in the way the rotor is untouched (%.2f)"), RotorWithout), RotorWithout > 0.99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactFlightKeybindsTest, "Contact.Flight.TheHelicopterKeysAreBoundAndDoNotClash", ContactFlightFlags)
bool FContactFlightKeybindsTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Id : { TEXT("HeliCollectiveUp"), TEXT("HeliCollectiveDown"), TEXT("HeliEngine"), TEXT("FlyUp"), TEXT("FlyDown") })
	{
		TestTrue(*FString::Printf(TEXT("%s has a default key (%s)"), Id, *ContactKeybinds::DefaultKey(FName(Id)).ToString()), ContactKeybinds::DefaultKey(FName(Id)).IsValid());
	}
	TestTrue(TEXT("collective up and down are different keys"), ContactKeybinds::DefaultKey(FName(TEXT("HeliCollectiveUp"))) != ContactKeybinds::DefaultKey(FName(TEXT("HeliCollectiveDown"))));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
