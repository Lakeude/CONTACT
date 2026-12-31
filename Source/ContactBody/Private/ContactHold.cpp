// CONTACT - ContactBody: signed distance to a held weapon's surface (see ContactHold.h).

#include "ContactHold.h"

bool FContactGripField::Build(const TArray<FVector3f>& SurfacePoints, const FBox& Box, float CellCm)
{
	Cell = CellCm;
	Origin = Box.Min;
	const FVector Extent = Box.Max - Box.Min;
	Size = FIntVector(FMath::CeilToInt(Extent.X / Cell) + 1, FMath::CeilToInt(Extent.Y / Cell) + 1, FMath::CeilToInt(Extent.Z / Cell) + 1);
	const int32 Num = Size.X * Size.Y * Size.Z;
	Values.Reset();
	if (Num <= 0 || SurfacePoints.Num() == 0) { return false; }

	const FVector3f Base(Origin);
	auto Index = [this](int32 X, int32 Y, int32 Z) { return X + Size.X * (Y + Size.Y * Z); };
	auto At = [&](int32 X, int32 Y, int32 Z) { return Base + FVector3f(X * Cell, Y * Cell, Z * Cell); };

	// The nearest surface point of every node: exact beside the surface, then carried outward from node to node.
	TArray<int32> Nearest; Nearest.Init(INDEX_NONE, Num);
	TArray<float> Dist2; Dist2.Init(MAX_flt, Num);
	bool bAny = false;
	for (int32 P = 0; P < SurfacePoints.Num(); ++P)
	{
		const FVector3f Rel = (SurfacePoints[P] - Base) / Cell;
		const FIntVector C(FMath::RoundToInt(Rel.X), FMath::RoundToInt(Rel.Y), FMath::RoundToInt(Rel.Z));
		for (int32 Z = FMath::Max(0, C.Z - 1); Z <= FMath::Min(Size.Z - 1, C.Z + 1); ++Z)
		{
			for (int32 Y = FMath::Max(0, C.Y - 1); Y <= FMath::Min(Size.Y - 1, C.Y + 1); ++Y)
			{
				for (int32 X = FMath::Max(0, C.X - 1); X <= FMath::Min(Size.X - 1, C.X + 1); ++X)
				{
					const int32 I = Index(X, Y, Z);
					const float D = (SurfacePoints[P] - At(X, Y, Z)).SizeSquared();
					if (D < Dist2[I]) { Dist2[I] = D; Nearest[I] = P; bAny = true; }
				}
			}
		}
	}
	if (!bAny) { return false; }
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		const int32 S = (Pass & 1) ? -1 : 1;
		for (int32 Kz = 0; Kz < Size.Z; ++Kz)
		{
			const int32 Z = S > 0 ? Kz : Size.Z - 1 - Kz;
			for (int32 Ky = 0; Ky < Size.Y; ++Ky)
			{
				const int32 Y = S > 0 ? Ky : Size.Y - 1 - Ky;
				for (int32 Kx = 0; Kx < Size.X; ++Kx)
				{
					const int32 X = S > 0 ? Kx : Size.X - 1 - Kx;
					const int32 I = Index(X, Y, Z);
					for (int32 Dz = -1; Dz <= 0; ++Dz)
					{
						for (int32 Dy = -1; Dy <= 1; ++Dy)
						{
							for (int32 Dx = -1; Dx <= 1; ++Dx)
							{
								if (Dz == 0 && (Dy > 0 || (Dy == 0 && Dx >= 0))) { continue; }
								const int32 Nx = X + Dx * S, Ny = Y + Dy * S, Nz = Z + Dz * S;
								if (Nx < 0 || Ny < 0 || Nz < 0 || Nx >= Size.X || Ny >= Size.Y || Nz >= Size.Z) { continue; }
								const int32 From = Nearest[Index(Nx, Ny, Nz)];
								if (From == INDEX_NONE) { continue; }
								const float D = (SurfacePoints[From] - At(X, Y, Z)).SizeSquared();
								if (D < Dist2[I]) { Dist2[I] = D; Nearest[I] = From; }
							}
						}
					}
				}
			}
		}
	}

	// Outside is what can be reached from the sides, above or below without crossing the surface. The front and back faces are left out:
	// the weapon runs through them, and its hollow inside would count as outside.
	TBitArray<> Outside(false, Num);
	TArray<FIntVector> Open;
	const float Wall2 = FMath::Square(Cell * 0.72f);
	auto Visit = [&](int32 X, int32 Y, int32 Z)
	{
		if (X < 0 || Y < 0 || Z < 0 || X >= Size.X || Y >= Size.Y || Z >= Size.Z) { return; }
		const int32 I = Index(X, Y, Z);
		if (Outside[I] || Dist2[I] < Wall2) { return; }
		Outside[I] = true;
		Open.Add(FIntVector(X, Y, Z));
	};
	for (int32 X = 0; X < Size.X; ++X)
	{
		for (int32 Z = 0; Z < Size.Z; ++Z) { Visit(X, 0, Z); Visit(X, Size.Y - 1, Z); }
	}
	while (Open.Num() > 0)
	{
		const FIntVector C = Open.Pop(EAllowShrinking::No);
		Visit(C.X - 1, C.Y, C.Z); Visit(C.X + 1, C.Y, C.Z);
		Visit(C.X, C.Y - 1, C.Z); Visit(C.X, C.Y + 1, C.Z);
		Visit(C.X, C.Y, C.Z - 1); Visit(C.X, C.Y, C.Z + 1);
	}
	Values.SetNumUninitialized(Num);
	for (int32 I = 0; I < Num; ++I)
	{
		const float D = FMath::Sqrt(Dist2[I]);
		// A node in the wall itself may lie on either side of it, by less than a cell: call it the surface.
		Values[I] = Outside[I] ? D : (Dist2[I] < Wall2 ? 0.f : -D);
	}
	return true;
}

bool FContactGripField::Contains(const FVector& P) const
{
	const FVector R = (P - Origin) / Cell;
	return Values.Num() > 0 && R.X >= 0.0 && R.Y >= 0.0 && R.Z >= 0.0 && R.X <= Size.X - 1 && R.Y <= Size.Y - 1 && R.Z <= Size.Z - 1;
}

float FContactGripField::Distance(const FVector& P) const
{
	if (Values.Num() == 0) { return 1000.f; }
	const FVector R = (P - Origin) / Cell;
	const FVector C(FMath::Clamp(R.X, 0.0, Size.X - 1.0), FMath::Clamp(R.Y, 0.0, Size.Y - 1.0), FMath::Clamp(R.Z, 0.0, Size.Z - 1.0));
	const int32 X = FMath::Min(static_cast<int32>(C.X), Size.X - 2), Y = FMath::Min(static_cast<int32>(C.Y), Size.Y - 2), Z = FMath::Min(static_cast<int32>(C.Z), Size.Z - 2);
	const float Fx = static_cast<float>(C.X - X), Fy = static_cast<float>(C.Y - Y), Fz = static_cast<float>(C.Z - Z);
	auto V = [&](int32 Dx, int32 Dy, int32 Dz) { return Values[(X + Dx) + Size.X * ((Y + Dy) + Size.Y * (Z + Dz))]; };
	const float A = FMath::Lerp(FMath::Lerp(V(0, 0, 0), V(1, 0, 0), Fx), FMath::Lerp(V(0, 1, 0), V(1, 1, 0), Fx), Fy);
	const float B = FMath::Lerp(FMath::Lerp(V(0, 0, 1), V(1, 0, 1), Fx), FMath::Lerp(V(0, 1, 1), V(1, 1, 1), Fx), Fy);
	return FMath::Lerp(A, B, Fz) + static_cast<float>((R - C).Size()) * Cell;   // past the box: at least that much farther
}

bool FContactGripField::March(const FVector& Start, const FVector& Dir, float MaxCm, float Gap, FVector& OutHit) const
{
	for (float T = 0.f; T <= MaxCm; T += 0.2f)
	{
		const FVector P = Start + Dir * T;
		if (Contains(P) && Distance(P) <= Gap) { OutHit = P; return true; }
	}
	return false;
}
