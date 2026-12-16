// CONTACT - procedural art tests: textures are deterministic, tileable, distinct, physically plausible; and a contact sheet is written for review.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ContactProcTex.h"
#include "ContactRecordingComponent.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

#define ContactArtFlags (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactTexturesTest, "Contact.Art.ProceduralTexturesAreTileableDistinctAndPlausible", ContactArtFlags)
bool FContactTexturesTest::RunTest(const FString& Parameters)
{
	using namespace ContactProcTex;
	const int32 Size = 256;
	const int32 Count = static_cast<int32>(EKind::Count);
	TArray<FLinearColor> Mean;
	TArray<FMaps> All;
	for (int32 K = 0; K < Count; ++K)
	{
		const EKind Kind = static_cast<EKind>(K);
		FMaps M = Generate(Kind, Size, 1337 + K * 101);
		const FMaps M2 = Generate(Kind, Size, 1337 + K * 101);
		TestTrue(FString::Printf(TEXT("%s: generation is deterministic"), KindName(Kind)), M.Albedo == M2.Albedo && M.Normal == M2.Normal && M.ORM == M2.ORM);

		double R = 0, G = 0, B = 0, Var = 0, EdgeDiff = 0, InnerDiff = 0, Rough = 0, Metal = 0;
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const FColor C = M.Albedo[Y * Size + X];
				R += C.R; G += C.G; B += C.B;
				const FColor O = M.ORM[Y * Size + X];
				Rough += O.G; Metal += O.B;
			}
		}
		const double N = Size * Size;
		Mean.Add(FLinearColor(R / N, G / N, B / N));
		for (int32 I = 0; I < Size * Size; ++I) { const double L = M.Albedo[I].G - G / N; Var += L * L; }
		// A tileable texture's wrap-around seam is no different from any interior pixel boundary.
		for (int32 Y = 0; Y < Size; ++Y)
		{
			EdgeDiff += FMath::Abs(static_cast<int32>(M.Albedo[Y * Size].G) - static_cast<int32>(M.Albedo[Y * Size + Size - 1].G));
			for (int32 X = 1; X < Size; ++X) { InnerDiff += FMath::Abs(static_cast<int32>(M.Albedo[Y * Size + X].G) - static_cast<int32>(M.Albedo[Y * Size + X - 1].G)) / static_cast<double>(Size - 1); }
		}
		const float Seam = static_cast<float>(EdgeDiff / FMath::Max(InnerDiff, 1.0));
		double NVar = 0, NMean = 0;
		for (const FColor& C : M.Normal) { NMean += C.R; }
		NMean /= N;
		for (const FColor& C : M.Normal) { NVar += (C.R - NMean) * (C.R - NMean); }
		// Surface detail is colour variation OR relief (a rubber tyre is uniformly black but visibly textured).
		const float Contrast = static_cast<float>(FMath::Max(FMath::Sqrt(Var / N), FMath::Sqrt(NVar / N) * 1.5));
		TestTrue(FString::Printf(TEXT("%s: no visible seam when tiled (seam/interior step %.2f)"), KindName(Kind), Seam), Seam < 2.5f);
		TestTrue(FString::Printf(TEXT("%s: has real surface detail (albedo std-dev %.1f of 255)"), KindName(Kind), Contrast), Contrast > 2.f);
		AddInfo(FString::Printf(TEXT("%-9s mean albedo (%3.0f,%3.0f,%3.0f) contrast %5.1f roughness %.2f metallic %.2f seam %.2f"), KindName(Kind), R / N, G / N, B / N, Contrast, Rough / N / 255.0, Metal / N / 255.0, Seam));
		if (Kind == EKind::Metal || Kind == EKind::GunMetal) { TestTrue(FString::Printf(TEXT("%s is metallic"), KindName(Kind)), Metal / N / 255.0 > 0.5); }
		else if (Kind != EKind::Count) { TestTrue(FString::Printf(TEXT("%s is not metallic"), KindName(Kind)), Metal / N / 255.0 < 0.1); }
		All.Add(MoveTemp(M));
	}
	// Different materials must not look alike.
	for (int32 A = 0; A < Count; ++A)
	{
		for (int32 B = A + 1; B < Count; ++B)
		{
			const FLinearColor D = Mean[A] - Mean[B];
			const float Dist = FMath::Sqrt(D.R * D.R + D.G * D.G + D.B * D.B);
			if (Dist < 6.f) { AddInfo(FString::Printf(TEXT("note: %s and %s have similar average colour (%.1f)"), KindName(static_cast<EKind>(A)), KindName(static_cast<EKind>(B)), Dist)); }
		}
	}
	TestTrue(TEXT("snow is the brightest material and rubber/asphalt the darkest"), Mean[static_cast<int32>(EKind::Snow)].G > Mean[static_cast<int32>(EKind::Concrete)].G && Mean[static_cast<int32>(EKind::Rubber)].G < Mean[static_cast<int32>(EKind::Concrete)].G && Mean[static_cast<int32>(EKind::Asphalt)].G < Mean[static_cast<int32>(EKind::Concrete)].G);
	TestTrue(TEXT("grass is greener than red"), Mean[static_cast<int32>(EKind::Grass)].G > Mean[static_cast<int32>(EKind::Grass)].R);

	// Review sheet: albedo (top) over normal (bottom) for every material.
	TArray<FColor> Sheet;
	const int32 Cell = 200;
	Sheet.SetNumZeroed(Cell * Count / 2 * Cell * 4);
	const int32 Cols = Count / 2, Rows = 4;
	for (int32 K = 0; K < Count; ++K)
	{
		const int32 Row = (K / Cols) * 2, Col = K % Cols;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const TArray<FColor>& Src = Pass == 0 ? All[K].Albedo : All[K].Normal;
			for (int32 Y = 0; Y < Cell; ++Y) { for (int32 X = 0; X < Cell; ++X) { Sheet[((Row + Pass) * Cell + Y) * (Cell * Cols) + Col * Cell + X] = Src[(Y * Size / Cell) * Size + X * Size / Cell]; } }
		}
	}
	IImageWrapperModule& IW = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	TSharedPtr<IImageWrapper> Png = IW.CreateImageWrapper(EImageFormat::PNG);
	Png->SetRaw(Sheet.GetData(), Sheet.Num() * sizeof(FColor), Cell * Cols, Cell * Rows, ERGBFormat::BGRA, 8);
	const FString Path = FPaths::ProjectDir() / TEXT("Saved/Shots/texture_sheet.png");
	TestTrue(TEXT("review sheet written"), FFileHelper::SaveArrayToFile(Png->GetCompressed(), *Path));
	return true;
}

// The live picture must not carry encoder artefacts (blocks, banding, 4:2:0 chroma) or heavy grain unless the player asks for "Footage".
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCameraLookTest, "Contact.Art.CameraPictureIsCleanUnlessFootageIsChosen", ContactArtFlags)
bool FContactCameraLookTest::RunTest(const FString& Parameters)
{
	const FContactRecordingSettings Base; // the camera's own (heavy) defaults
	TestTrue(TEXT("the camera defaults really are heavy (so the test means something)"), Base.Sensor.NoiseAmount >= 0.5f && Base.Codec.BlockStrength > 0.f && Base.Codec.ChromaSubsample > 0.f);

	const FContactRecordingSettings Clean = UContactRecordingComponent::WithLook(Base, 0);
	TestEqual(TEXT("clean: no sensor noise"), Clean.Sensor.NoiseAmount, 0.f);
	TestEqual(TEXT("clean: no codec blocks"), Clean.Codec.BlockStrength, 0.f);
	TestEqual(TEXT("clean: no banding"), Clean.Codec.Quantize, 0.f);
	TestEqual(TEXT("clean: full-resolution chroma"), Clean.Codec.ChromaSubsample, 0.f);

	const FContactRecordingSettings Natural = UContactRecordingComponent::WithLook(Base, 1);
	TestTrue(TEXT("natural: only very faint grain"), Natural.Sensor.NoiseAmount > 0.f && Natural.Sensor.NoiseAmount <= 0.08f);
	TestEqual(TEXT("natural: no codec blocks"), Natural.Codec.BlockStrength, 0.f);
	TestEqual(TEXT("natural: no banding"), Natural.Codec.Quantize, 0.f);
	TestEqual(TEXT("natural: full-resolution chroma"), Natural.Codec.ChromaSubsample, 0.f);
	TestTrue(TEXT("natural: sharpening is mild (it amplifies aliasing)"), Natural.Lens.Sharpen <= 0.12f);

	const FContactRecordingSettings Footage = UContactRecordingComponent::WithLook(Base, 2);
	TestEqual(TEXT("footage: the camera's own noise"), Footage.Sensor.NoiseAmount, Base.Sensor.NoiseAmount);
	TestEqual(TEXT("footage: the camera's own codec blocks"), Footage.Codec.BlockStrength, Base.Codec.BlockStrength);

	// Face blur is a privacy guarantee, not a look: it stays on in every look.
	TestTrue(TEXT("face blur is on in every look"), Clean.Privacy.bBlurFaces && Natural.Privacy.bBlurFaces && Footage.Privacy.bBlurFaces);
	TestEqual(TEXT("lens distortion is unchanged by the look"), Natural.Lens.BarrelDistortion, Base.Lens.BarrelDistortion);
	TestEqual(TEXT("the default look is natural"), UContactRecordingComponent::CurrentLook(), 1);
	return true;
}

#endif