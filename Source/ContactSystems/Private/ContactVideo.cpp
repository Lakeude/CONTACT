// CONTACT - ContactSystems: Motion-JPEG AVI recording.

#include "ContactVideo.h"
#include "Async/Async.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogContactVideo, Log, All);

// ---------------------------------------------------------------------------------------------------------------------
// AVI writer
// ---------------------------------------------------------------------------------------------------------------------

namespace
{
	void W32(FArchive& A, uint32 V) { A.Serialize(&V, 4); }
	void W16(FArchive& A, uint16 V) { A.Serialize(&V, 2); }
	void WTag(FArchive& A, const char* Tag) { A.Serialize(const_cast<char*>(Tag), 4); }
}

FContactAviWriter::~FContactAviWriter() { if (File) { Close(); } }

bool FContactAviWriter::Open(const FString& Path, int32 InWidth, int32 InHeight, int32 InFps)
{
	if (File) { return false; }
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	File = IFileManager::Get().CreateFileWriter(*Path, FILEWRITE_EvenIfReadOnly);
	if (!File) { return false; }
	Width = InWidth; Height = InHeight; Fps = FMath::Max(1, InFps);
	Entries.Reset(); MaxChunk = 0; BytesWritten = 0;
	FArchive& A = *File;

	WTag(A, "RIFF"); RiffSizePos = A.Tell(); W32(A, 0); WTag(A, "AVI ");
	// ---- hdrl ----
	WTag(A, "LIST"); W32(A, 192); WTag(A, "hdrl");
	WTag(A, "avih"); W32(A, 56);
	W32(A, 1000000u / Fps);                 // microseconds per frame
	W32(A, 0);                              // max bytes per second (unknown)
	W32(A, 0);                              // padding granularity
	W32(A, 0x10);                           // AVIF_HASINDEX
	AvihFramesPos = A.Tell(); W32(A, 0);    // total frames (patched)
	W32(A, 0);                              // initial frames
	W32(A, 1);                              // streams
	W32(A, 0);                              // suggested buffer size
	W32(A, Width); W32(A, Height);
	for (int32 i = 0; i < 4; ++i) { W32(A, 0); }
	WTag(A, "LIST"); W32(A, 116); WTag(A, "strl");
	WTag(A, "strh"); W32(A, 56);
	WTag(A, "vids"); WTag(A, "MJPG");
	W32(A, 0); W16(A, 0); W16(A, 0); W32(A, 0);
	W32(A, 1); W32(A, Fps);                 // scale, rate -> fps
	W32(A, 0);                              // start
	StrhLengthPos = A.Tell(); W32(A, 0);    // length in frames (patched)
	W32(A, 0);                              // suggested buffer size
	W32(A, 0xFFFFFFFFu);                    // quality
	W32(A, 0);                              // sample size
	W16(A, 0); W16(A, 0); W16(A, static_cast<uint16>(Width)); W16(A, static_cast<uint16>(Height));
	WTag(A, "strf"); W32(A, 40);
	W32(A, 40); W32(A, Width); W32(A, Height); W16(A, 1); W16(A, 24);
	WTag(A, "MJPG"); W32(A, static_cast<uint32>(Width * Height * 3));
	W32(A, 0); W32(A, 0); W32(A, 0); W32(A, 0);
	// ---- movi ----
	WTag(A, "LIST"); MoviSizePos = A.Tell(); W32(A, 0); WTag(A, "movi");
	MoviDataStart = A.Tell() - 4;           // offsets in idx1 are relative to the "movi" tag
	return !A.IsError();
}

bool FContactAviWriter::AddFrame(const TArray<uint8>& Jpeg)
{
	if (!File || Jpeg.Num() == 0) { return false; }
	FArchive& A = *File;
	const int64 ChunkPos = A.Tell();
	WTag(A, "00dc"); W32(A, static_cast<uint32>(Jpeg.Num()));
	A.Serialize(const_cast<uint8*>(Jpeg.GetData()), Jpeg.Num());
	if (Jpeg.Num() & 1) { uint8 Pad = 0; A.Serialize(&Pad, 1); }
	Entries.Add({ static_cast<uint32>(ChunkPos - MoviDataStart), static_cast<uint32>(Jpeg.Num()) });
	MaxChunk = FMath::Max<uint32>(MaxChunk, Jpeg.Num());
	BytesWritten = A.Tell();
	return !A.IsError();
}

void FContactAviWriter::Patch32(int64 Position, uint32 Value)
{
	const int64 Here = File->Tell();
	File->Seek(Position); File->Serialize(&Value, 4); File->Seek(Here);
}

bool FContactAviWriter::Close()
{
	if (!File) { return false; }
	FArchive& A = *File;
	const int64 MoviEnd = A.Tell();
	Patch32(MoviSizePos, static_cast<uint32>(MoviEnd - (MoviSizePos + 4)));
	WTag(A, "idx1"); W32(A, static_cast<uint32>(Entries.Num() * 16));
	for (const FEntry& E : Entries) { WTag(A, "00dc"); W32(A, 0x10); W32(A, E.Offset); W32(A, E.Size); }
	const int64 End = A.Tell();
	Patch32(RiffSizePos, static_cast<uint32>(End - 8));
	Patch32(AvihFramesPos, static_cast<uint32>(Entries.Num()));
	Patch32(StrhLengthPos, static_cast<uint32>(Entries.Num()));
	Patch32(AvihFramesPos + 12, MaxChunk);        // avih suggested buffer size
	Patch32(StrhLengthPos + 4, MaxChunk);         // strh suggested buffer size
	BytesWritten = End;
	const bool bOk = !A.IsError();
	A.Close();
	delete File; File = nullptr;
	return bOk;
}

// ---------------------------------------------------------------------------------------------------------------------
// AVI reader / validator
// ---------------------------------------------------------------------------------------------------------------------

namespace ContactAvi
{
	FInfo Inspect(const FString& Path, int32 KeepFrames)
	{
		FInfo Info;
		TArray<uint8> D;
		if (!FFileHelper::LoadFileToArray(D, *Path)) { Info.Problem = TEXT("cannot read file"); return Info; }
		auto R32 = [&](int64 P) -> uint32 { return (P + 4 <= D.Num()) ? *reinterpret_cast<const uint32*>(&D[P]) : 0u; };
		auto Tag = [&](int64 P) -> FString { if (P + 4 > D.Num()) { return FString(); } return FString::ConstructFromPtrSize(reinterpret_cast<const ANSICHAR*>(&D[P]), 4); };
		if (D.Num() < 64 || Tag(0) != TEXT("RIFF") || Tag(8) != TEXT("AVI ")) { Info.Problem = TEXT("not a RIFF AVI file"); return Info; }
		if (R32(4) + 8 != static_cast<uint32>(D.Num())) { Info.Problem = FString::Printf(TEXT("RIFF size %u does not match the file (%d bytes)"), R32(4) + 8, D.Num()); return Info; }

		int64 MoviTag = -1; int32 ChunkCount = 0; uint32 AvihFrames = 0;
		TArray<TPair<uint32, uint32>> Chunks;   // offset relative to movi tag, size
		// Walk the top level and the lists we know.
		TFunction<void(int64, int64)> Walk = [&](int64 Start, int64 End)
		{
			int64 P = Start;
			while (P + 8 <= End)
			{
				const FString Id = Tag(P); const uint32 Size = R32(P + 4);
				const int64 Data = P + 8;
				if (Id == TEXT("LIST"))
				{
					const FString Kind = Tag(Data);
					if (Kind == TEXT("movi")) { MoviTag = Data; Walk(Data + 4, Data + Size); }
					else { Walk(Data + 4, Data + Size); }
				}
				else if (Id == TEXT("avih") && Size >= 56)
				{
					Info.Fps = R32(Data) ? static_cast<int32>(FMath::RoundToInt(1000000.0 / R32(Data))) : 0;
					AvihFrames = R32(Data + 16); Info.Width = R32(Data + 32); Info.Height = R32(Data + 36);
				}
				else if (Id == TEXT("strh") && Size >= 56) { Info.Codec = Tag(Data + 4); }
				else if (Id == TEXT("00dc"))
				{
					if (Data + Size > D.Num()) { Info.Problem = TEXT("a frame chunk runs past the end of the file"); return; }
					Chunks.Add({ static_cast<uint32>(P - MoviTag), Size });
					if (Info.FirstFrames.Num() < KeepFrames) { Info.FirstFrames.Add(TArray<uint8>(&D[Data], Size)); }
					++ChunkCount;
				}
				else if (Id == TEXT("idx1"))
				{
					Info.IndexEntries = Size / 16;
					for (int32 i = 0; i < Info.IndexEntries && i < Chunks.Num(); ++i)
					{
						const int64 E = Data + i * 16;
						if (Tag(E) != TEXT("00dc") || R32(E + 8) != Chunks[i].Key || R32(E + 12) != Chunks[i].Value) { Info.Problem = FString::Printf(TEXT("index entry %d does not match its frame"), i); return; }
					}
				}
				P = Data + Size + (Size & 1);
			}
		};
		Walk(12, D.Num());
		Info.Frames = ChunkCount;
		if (Info.Problem.IsEmpty())
		{
			if (Info.Codec != TEXT("MJPG")) { Info.Problem = TEXT("codec is not MJPG"); }
			else if (AvihFrames != static_cast<uint32>(ChunkCount)) { Info.Problem = FString::Printf(TEXT("header says %u frames but the file holds %d"), AvihFrames, ChunkCount); }
			else if (Info.IndexEntries != ChunkCount) { Info.Problem = TEXT("index entry count differs from frame count"); }
			else if (ChunkCount == 0) { Info.Problem = TEXT("no frames"); }
		}
		Info.bValid = Info.Problem.IsEmpty();
		return Info;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Recorder
// ---------------------------------------------------------------------------------------------------------------------

UContactVideoRecorder* UContactVideoRecorder::Get(const UWorld* World) { return World ? World->GetSubsystem<UContactVideoRecorder>() : nullptr; }
TStatId UContactVideoRecorder::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UContactVideoRecorder, STATGROUP_Tickables); }

bool UContactVideoRecorder::Start(const FString& Path, int32 InFps, int32 JpegQuality)
{
	if (bRecording) { return false; }
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!VC || !VC->Viewport) { UE_LOG(LogContactVideo, Warning, TEXT("no viewport to record (dedicated server or -nullrhi)")); return false; }
	const FIntPoint Size = VC->Viewport->GetSizeXY();
	if (Size.X < 16 || Size.Y < 16) { return false; }
	OutPath = Path.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Videos"), FString::Printf(TEXT("CONTACT_%s.avi"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")))) : Path;
	OutPath = FPaths::ConvertRelativePathToFull(OutPath);
	Fps = FMath::Clamp(InFps, 5, 60); Quality = FMath::Clamp(JpegQuality, 30, 100);
	Width = Size.X; Height = Size.Y;
	if (!Writer.Open(OutPath, Width, Height, Fps)) { UE_LOG(LogContactVideo, Warning, TEXT("cannot create %s"), *OutPath); return false; }
	FramesWritten = FramesRepeated = FramesDropped = 0; CaptureMsTotal = 0.0; CaptureSamples = 0;
	LastJpeg.Reset(); Queue.Reset();
	StartTime = FPlatformTime::Seconds();
	bCaptureInFlight = false;
	CaptureHandle = VC->OnScreenshotCaptured().AddUObject(this, &UContactVideoRecorder::OnFrameCaptured);
	bRecording = true;
	UE_LOG(LogContactVideo, Display, TEXT("CONTACT: recording %dx%d @ %d fps (JPEG quality %d) to %s"), Width, Height, Fps, Quality, *OutPath);
	return true;
}

void UContactVideoRecorder::Pump(bool bFlush)
{
	while (Queue.Num() > 0)
	{
		FPending& Front = Queue[0];
		if (!Front.bRepeat)
		{
			if (!bFlush && !Front.Jpeg.IsReady()) { break; }
			LastJpeg = Front.Jpeg.Get();
		}
		if (LastJpeg.Num() > 0 && Writer.AddFrame(LastJpeg)) { ++FramesWritten; if (Front.bRepeat) { ++FramesRepeated; } }
		Queue.RemoveAt(0);
	}
}

void UContactVideoRecorder::OnFrameCaptured(int32 W, int32 H, const TArray<FColor>& Bitmap)
{
	bCaptureInFlight = false;
	if (!bRecording) { return; }
	if (W != Width || H != Height || Bitmap.Num() != W * H) { ++FramesDropped; return; }
	CaptureMsTotal += (FPlatformTime::Seconds() - CaptureRequestedAt) * 1000.0; ++CaptureSamples;
	TSharedPtr<TArray<FColor>, ESPMode::ThreadSafe> Pixels = MakeShared<TArray<FColor>, ESPMode::ThreadSafe>(Bitmap);
	const int32 Wd = Width, Ht = Height, Q = Quality;
	FPending P;
	P.Jpeg = Async(EAsyncExecution::ThreadPool, [Pixels, Wd, Ht, Q]() -> TArray<uint8>
	{
		for (FColor& C : *Pixels) { C.A = 255; }
		IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::JPEG);
		if (!Wrap || !Wrap->SetRaw(Pixels->GetData(), Pixels->Num() * sizeof(FColor), Wd, Ht, ERGBFormat::BGRA, 8)) { return TArray<uint8>(); }
		return TArray<uint8>(Wrap->GetCompressed(Q));
	});
	Queue.Add(MoveTemp(P));
}

void UContactVideoRecorder::Tick(float DeltaTime)
{
	if (!bRecording) { return; }
	Pump(false);
	const int32 Due = static_cast<int32>((FPlatformTime::Seconds() - StartTime) * Fps) + 1;
	const int32 Submitted = FramesWritten + Queue.Num() + (bCaptureInFlight ? 1 : 0);
	if (Due <= Submitted) { return; }

	// Ask for the finished picture of this frame (the engine hands it to OnFrameCaptured once the frame has been drawn).
	if (!bCaptureInFlight && Queue.Num() < 10)
	{
		bCaptureInFlight = true;
		CaptureRequestedAt = FPlatformTime::Seconds();
		FScreenshotRequest::RequestScreenshot(FString(), false, false);
	}
	// The game ran slower than the video's frame rate: repeat the last picture so the file keeps real time.
	const int32 Missing = FMath::Min(Due - (FramesWritten + Queue.Num() + (bCaptureInFlight ? 1 : 0)), 60);
	for (int32 i = 0; i < Missing && (LastJpeg.Num() > 0 || Queue.Num() > 0); ++i) { FPending R; R.bRepeat = true; Queue.Add(MoveTemp(R)); }
}
void UContactVideoRecorder::Stop()
{
	if (!bRecording) { return; }
	if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr) { VC->OnScreenshotCaptured().Remove(CaptureHandle); }
	Pump(true);
	bRecording = false;
	const int32 Frames = Writer.GetFrameCount();
	Writer.Close();
	UE_LOG(LogContactVideo, Display, TEXT("CONTACT: video saved %s - %d frames (%d repeated, %d capture drops), avg viewport read-back %.1f ms"), *OutPath, Frames, FramesRepeated, FramesDropped, GetAverageCaptureMs());
}
