// CONTACT - ContactSystems: recording the game picture to a real video file.
//
// The viewport (which already has the chest camera's lens, sensor, exposure, compression and face-blur pipeline applied) is
// read back every frame, compressed to JPEG on worker threads and written into an AVI (RIFF) file as Motion-JPEG. AVI+MJPEG
// plays in VLC, mpv, ffmpeg and Windows players that have an MJPEG codec. It is video only (no audio track), and Motion-JPEG
// files are much larger than H.264 ones: this is a real file format, not a real-time H.264/H.265 encoder.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tickable.h"
#include "ContactVideo.generated.h"

class FArchive;

/** Writes Motion-JPEG AVI files. Pure file code; no engine world needed. */
class CONTACTSYSTEMS_API FContactAviWriter
{
public:
	~FContactAviWriter();
	bool Open(const FString& Path, int32 InWidth, int32 InHeight, int32 InFps);
	/** Appends one JPEG-compressed frame. */
	bool AddFrame(const TArray<uint8>& Jpeg);
	/** Writes the index and patches the sizes in the header. */
	bool Close();
	bool IsOpen() const { return File != nullptr; }
	int32 GetFrameCount() const { return Entries.Num(); }
	int64 GetBytesWritten() const { return BytesWritten; }

private:
	void Patch32(int64 Position, uint32 Value);
	struct FEntry { uint32 Offset; uint32 Size; };
	FArchive* File = nullptr;
	int32 Width = 0, Height = 0, Fps = 30;
	TArray<FEntry> Entries;
	int64 RiffSizePos = 0, AvihFramesPos = 0, StrhLengthPos = 0, MoviSizePos = 0, MoviDataStart = 0;
	uint32 MaxChunk = 0;
	int64 BytesWritten = 0;
};

namespace ContactAvi
{
	struct FInfo
	{
		bool bValid = false;
		int32 Width = 0, Height = 0, Fps = 0, Frames = 0, IndexEntries = 0;
		FString Codec;
		TArray<TArray<uint8>> FirstFrames;   // the first few JPEG payloads, for decoding in tests
		FString Problem;
	};
	/** Parses an AVI file written by FContactAviWriter (or any simple MJPEG AVI) and checks the structure. */
	CONTACTSYSTEMS_API FInfo Inspect(const FString& Path, int32 KeepFrames = 2);
}

/** Per-world recorder. Start/Stop from the game; it ticks itself. */
UCLASS()
class CONTACTSYSTEMS_API UContactVideoRecorder : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UContactVideoRecorder* Get(const UWorld* World);
	virtual TStatId GetStatId() const override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override { return bRecording; }
	virtual bool DoesSupportWorldType(const EWorldType::Type Type) const override { return Type == EWorldType::Game || Type == EWorldType::PIE; }

	/** Starts recording the main viewport. Path empty = Saved/Videos/CONTACT_<time>.avi. */
	bool Start(const FString& Path = FString(), int32 Fps = 30, int32 JpegQuality = 85);
	void Stop();
	bool IsRecording() const { return bRecording; }
	const FString& GetPath() const { return OutPath; }

	// Honest accounting.
	int32 GetFramesWritten() const { return FramesWritten; }
	int32 GetFramesRepeated() const { return FramesRepeated; }
	int32 GetFramesDropped() const { return FramesDropped; }
	float GetAverageCaptureMs() const { return CaptureSamples > 0 ? static_cast<float>(CaptureMsTotal / CaptureSamples) : 0.f; }
	int64 GetBytesWritten() const { return Writer.GetBytesWritten(); }

private:
	struct FPending { TFuture<TArray<uint8>> Jpeg; bool bRepeat = false; };
	void Pump(bool bFlush);
	void OnFrameCaptured(int32 W, int32 H, const TArray<FColor>& Bitmap);
	FDelegateHandle CaptureHandle;
	bool bCaptureInFlight = false;
	double CaptureRequestedAt = 0.0;

	bool bRecording = false;
	FString OutPath;
	FContactAviWriter Writer;
	int32 Fps = 30, Quality = 85, Width = 0, Height = 0;
	double StartTime = 0.0;
	int32 FramesDue = 0, FramesWritten = 0, FramesRepeated = 0, FramesDropped = 0;
	TArray<FPending> Queue;
	TArray<uint8> LastJpeg;
	double CaptureMsTotal = 0.0; int32 CaptureSamples = 0;
};
