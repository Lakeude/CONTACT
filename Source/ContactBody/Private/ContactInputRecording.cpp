// CONTACT - ContactBody: input recording

#include "ContactInputRecording.h"
#include "ContactCharacter.h"
#include "Misc/FileHelper.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace { constexpr uint32 kMagic = 0x43524543; /* 'CREC' */ constexpr uint32 kVersion = 1; }

void FContactInputRecording::Add(float Time, FContactInputEvent::EType Type, float A, float B)
{
	FContactInputEvent E;
	E.Time = Time; E.Type = Type; E.A = A; E.B = B;
	Events.Add(E);
}

bool FContactInputRecording::SaveToFile(const FString& Path) const
{
	TArray<uint8> Bytes;
	FMemoryWriter W(Bytes);
	uint32 Magic = kMagic, Version = kVersion;
	int32 Count = Events.Num();
	W << Magic << Version << const_cast<double&>(Duration) << Count;
	for (const FContactInputEvent& E : Events)
	{
		uint8 T = static_cast<uint8>(E.Type);
		W << const_cast<float&>(E.Time) << T << const_cast<float&>(E.A) << const_cast<float&>(E.B);
	}
	return FFileHelper::SaveArrayToFile(Bytes, *Path);
}

bool FContactInputRecording::LoadFromFile(const FString& Path)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		return false;
	}
	FMemoryReader R(Bytes);
	uint32 Magic = 0, Version = 0;
	int32 Count = 0;
	R << Magic << Version;
	if (Magic != kMagic || Version != kVersion)
	{
		return false;
	}
	R << Duration << Count;
	if (Count < 0 || Count > 50'000'000)
	{
		return false;
	}
	Events.Reset(Count);
	for (int32 i = 0; i < Count; ++i)
	{
		FContactInputEvent E;
		uint8 T = 0;
		R << E.Time << T << E.A << E.B;
		E.Type = static_cast<FContactInputEvent::EType>(T);
		Events.Add(E);
	}
	return !R.IsError();
}

bool FContactInputRecording::operator==(const FContactInputRecording& O) const
{
	if (Events.Num() != O.Events.Num() || !FMath::IsNearlyEqual(Duration, O.Duration, 1e-6)) { return false; }
	for (int32 i = 0; i < Events.Num(); ++i)
	{
		const FContactInputEvent& A = Events[i]; const FContactInputEvent& B = O.Events[i];
		if (A.Type != B.Type || A.Time != B.Time || A.A != B.A || A.B != B.B) { return false; }
	}
	return true;
}

bool FContactInputPlayer::Advance(AContactCharacter* Character, double ElapsedSeconds)
{
	if (!Recording || !Character)
	{
		return false;
	}
	while (Next < Recording->Events.Num() && Recording->Events[Next].Time <= ElapsedSeconds + 0.004)
	{
		const FContactInputEvent& E = Recording->Events[Next++];
		switch (E.Type)
		{
		case FContactInputEvent::Move: Character->MoveInput(FVector2D(E.A, E.B)); break;
		case FContactInputEvent::Look: Character->LookInput(E.A, E.B); break;
		case FContactInputEvent::Sprint: Character->SetSprintHeld(E.A > 0.5f); break;
		case FContactInputEvent::WalkRun: Character->ToggleWalkRun(); break;
		case FContactInputEvent::Stance: Character->ToggleStance(static_cast<EContactStance>(FMath::Clamp(static_cast<int32>(E.A), 0, 3))); break;
		}
	}
	return Next < Recording->Events.Num();
}
