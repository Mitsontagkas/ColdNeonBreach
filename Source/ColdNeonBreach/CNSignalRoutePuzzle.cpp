// Fill out your copyright notice in the Description page of Project Settings.

#include "CNSignalRoutePuzzle.h"

namespace
{
	/** Rotates a connector mask clockwise by Turns * 90 degrees (N -> E -> S -> W). */
	uint8 RotateMask(uint8 Mask, uint8 Turns)
	{
		Turns &= 3;
		return static_cast<uint8>(((Mask << Turns) | (Mask >> (4 - Turns))) & 0xF);
	}

	uint8 Opposite(uint8 Dir)
	{
		return RotateMask(Dir, 2);
	}

	/** Grid step for a single connector bit. Row 0 is the top row. */
	FIntPoint DirOffset(uint8 Dir)
	{
		switch (Dir)
		{
		case CNRouteDir::N: return FIntPoint(0, -1);
		case CNRouteDir::E: return FIntPoint(1, 0);
		case CNRouteDir::S: return FIntPoint(0, 1);
		default:            return FIntPoint(-1, 0);
		}
	}

	/** Connector bit pointing from A to the orthogonal neighbour B. */
	uint8 DirBetween(const FIntPoint& A, const FIntPoint& B)
	{
		if (B.Y < A.Y) return CNRouteDir::N;
		if (B.X > A.X) return CNRouteDir::E;
		if (B.Y > A.Y) return CNRouteDir::S;
		return CNRouteDir::W;
	}

	constexpr uint8 AllDirs[4] = { CNRouteDir::N, CNRouteDir::E, CNRouteDir::S, CNRouteDir::W };
}

uint8 FCNSignalRoutePuzzle::GetMask(ECNRouteTileType Type, uint8 Rotation)
{
	uint8 Base = 0;
	switch (Type)
	{
	case ECNRouteTileType::Straight: Base = CNRouteDir::N | CNRouteDir::S; break;
	case ECNRouteTileType::Corner:   Base = CNRouteDir::N | CNRouteDir::E; break;
	case ECNRouteTileType::Tee:      Base = CNRouteDir::N | CNRouteDir::E | CNRouteDir::S; break;
	case ECNRouteTileType::Ice:      return 0;
	}
	return RotateMask(Base, Rotation);
}

uint8 FCNSignalRoutePuzzle::GetTileMask(int32 Index) const
{
	return Tiles.IsValidIndex(Index) ? GetMask(Tiles[Index].Type, Tiles[Index].Rotation) : 0;
}

void FCNSignalRoutePuzzle::Reset()
{
	Size = 0;
	SourceRow = 0;
	TargetRow = 0;
	bSolved = false;
	bTouchingIce = false;
	Tiles.Reset();
	Powered.Reset();
}

bool FCNSignalRoutePuzzle::BuildPath(FRandomStream& Stream, TArray<FIntPoint>& OutPath) const
{
	// Randomised depth-first search from the source cell to the target cell. The DFS stack at the
	// moment the target is reached is a simple (non self-crossing) path.
	const FIntPoint Start(0, SourceRow);
	const FIntPoint Goal(Size - 1, TargetRow);

	TArray<bool> Visited;
	Visited.Init(false, Size * Size);

	// Per stack entry: the cell and the shuffled directions still to try.
	struct FFrame
	{
		FIntPoint Cell;
		uint8 Order[4];
		int32 Next = 0;
	};

	TArray<FFrame> Stack;
	auto PushCell = [&](const FIntPoint& Cell)
	{
		FFrame Frame;
		Frame.Cell = Cell;
		for (int32 i = 0; i < 4; ++i) { Frame.Order[i] = AllDirs[i]; }
		for (int32 i = 3; i > 0; --i)
		{
			const int32 j = Stream.RandRange(0, i);
			const uint8 Tmp = Frame.Order[i];
			Frame.Order[i] = Frame.Order[j];
			Frame.Order[j] = Tmp;
		}
		Stack.Add(Frame);
		Visited[ToIndex(Cell.X, Cell.Y)] = true;
	};

	PushCell(Start);
	while (Stack.Num() > 0)
	{
		FFrame& Top = Stack.Last();
		if (Top.Cell == Goal)
		{
			OutPath.Reset();
			for (const FFrame& Frame : Stack) { OutPath.Add(Frame.Cell); }
			return true;
		}

		if (Top.Next >= 4)
		{
			Stack.Pop();
			continue;
		}

		const uint8 Dir = Top.Order[Top.Next++];
		const FIntPoint NextCell = Top.Cell + DirOffset(Dir);
		if (NextCell.X < 0 || NextCell.Y < 0 || NextCell.X >= Size || NextCell.Y >= Size) continue;
		if (Visited[ToIndex(NextCell.X, NextCell.Y)]) continue;

		PushCell(NextCell); // May reallocate: Top is not used after this.
	}
	return false;
}

void FCNSignalRoutePuzzle::Generate(int32 InSize, int32 InIceCount, int32 Seed)
{
	Reset();

	Size = FMath::Clamp(InSize, 3, 8);
	FRandomStream Stream(Seed);
	SourceRow = Stream.RandRange(0, Size - 1);
	TargetRow = Stream.RandRange(0, Size - 1);

	// Pick a path that winds a little but does not flood the grid.
	const int32 MinLength = Size + 2;
	const int32 MaxLength = FMath::Max(MinLength, (Size * Size * 3) / 5);
	TArray<FIntPoint> Path;
	TArray<FIntPoint> Candidate;
	for (int32 Attempt = 0; Attempt < 200; ++Attempt)
	{
		if (!BuildPath(Stream, Candidate)) continue;
		if (Path.Num() == 0) { Path = Candidate; }
		if (Candidate.Num() >= MinLength && Candidate.Num() <= MaxLength)
		{
			Path = Candidate;
			break;
		}
	}

	Tiles.SetNum(Size * Size);
	Powered.Init(false, Size * Size);

	// Path tiles: exact Straight/Corner shapes so the solved network only touches path cells.
	for (int32 i = 0; i < Path.Num(); ++i)
	{
		const FIntPoint Cell = Path[i];
		const uint8 InDir = (i == 0) ? CNRouteDir::W : DirBetween(Cell, Path[i - 1]);
		const uint8 OutDir = (i == Path.Num() - 1) ? CNRouteDir::E : DirBetween(Cell, Path[i + 1]);
		const uint8 Wanted = InDir | OutDir;

		FCNRouteTile& Tile = Tiles[ToIndex(Cell.X, Cell.Y)];
		Tile.bOnSolutionPath = true;
		Tile.Type = (Wanted == (CNRouteDir::N | CNRouteDir::S) || Wanted == (CNRouteDir::E | CNRouteDir::W))
			? ECNRouteTileType::Straight
			: ECNRouteTileType::Corner;

		for (uint8 Rot = 0; Rot < 4; ++Rot)
		{
			if (GetMask(Tile.Type, Rot) == Wanted)
			{
				Tile.SolutionRotation = Rot;
				break;
			}
		}
	}

	// Decoys and ICE on every other cell.
	TArray<int32> FreeCells;
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		if (Tiles[Index].bOnSolutionPath) continue;
		FreeCells.Add(Index);

		const float Roll = Stream.FRand();
		Tiles[Index].Type = (Roll < 0.35f) ? ECNRouteTileType::Straight
			: (Roll < 0.75f) ? ECNRouteTileType::Corner
			: ECNRouteTileType::Tee;
	}

	const int32 IceCount = FMath::Clamp(InIceCount, 0, FreeCells.Num() / 2);
	for (int32 i = 0; i < IceCount; ++i)
	{
		const int32 Pick = Stream.RandRange(i, FreeCells.Num() - 1);
		FreeCells.Swap(i, Pick);
		Tiles[FreeCells[i]].Type = ECNRouteTileType::Ice;
		Tiles[FreeCells[i]].Rotation = 0;
	}

	// Scramble. Never start solved, and avoid starting on an ICE contact (instant penalty).
	for (int32 Attempt = 0; Attempt < 64; ++Attempt)
	{
		for (FCNRouteTile& Tile : Tiles)
		{
			if (!Tile.IsIce()) { Tile.Rotation = static_cast<uint8>(Stream.RandRange(0, 3)); }
		}
		Evaluate();
		if (!bSolved && !bTouchingIce) return;
	}

	// Extremely unlikely fallback: break the first path tile until unsolved.
	for (int32 Turn = 0; Turn < 4 && bSolved && Path.Num() > 0; ++Turn)
	{
		Rotate(Path[0].X, Path[0].Y);
	}
}

bool FCNSignalRoutePuzzle::Rotate(int32 X, int32 Y)
{
	if (!IsValid() || X < 0 || Y < 0 || X >= Size || Y >= Size) return false;

	FCNRouteTile& Tile = Tiles[ToIndex(X, Y)];
	if (Tile.IsIce()) return false;

	Tile.Rotation = static_cast<uint8>((Tile.Rotation + 1) & 3);
	Evaluate();
	return true;
}

int32 FCNSignalRoutePuzzle::GlitchRandomTile(FRandomStream& Stream)
{
	if (!IsValid()) return INDEX_NONE;

	TArray<int32> Candidates;
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		if (!Tiles[Index].IsIce()) { Candidates.Add(Index); }
	}
	if (Candidates.Num() == 0) return INDEX_NONE;

	const int32 Index = Candidates[Stream.RandRange(0, Candidates.Num() - 1)];
	Rotate(Index % Size, Index / Size);
	return Index;
}

void FCNSignalRoutePuzzle::ForceSolve()
{
	for (FCNRouteTile& Tile : Tiles)
	{
		if (Tile.bOnSolutionPath) { Tile.Rotation = Tile.SolutionRotation; }
	}
	Evaluate();
}

void FCNSignalRoutePuzzle::Evaluate()
{
	bSolved = false;
	bTouchingIce = false;
	if (!IsValid()) return;

	Powered.Init(false, Size * Size);

	// Flood the signal from the left edge through mutually connected tiles.
	TArray<int32> Open;
	const int32 StartIndex = ToIndex(0, SourceRow);
	if (GetTileMask(StartIndex) & CNRouteDir::W)
	{
		Powered[StartIndex] = true;
		Open.Add(StartIndex);
	}

	while (Open.Num() > 0)
	{
		const int32 Index = Open.Pop();
		const FIntPoint Cell(Index % Size, Index / Size);
		const uint8 Mask = GetTileMask(Index);

		for (const uint8 Dir : AllDirs)
		{
			if (!(Mask & Dir)) continue;

			const FIntPoint Next = Cell + DirOffset(Dir);
			if (Next.X < 0 || Next.Y < 0 || Next.X >= Size || Next.Y >= Size) continue; // open end

			const int32 NextIndex = ToIndex(Next.X, Next.Y);
			if (Tiles[NextIndex].IsIce())
			{
				bTouchingIce = true;
				continue;
			}

			if (!Powered[NextIndex] && (GetTileMask(NextIndex) & Opposite(Dir)))
			{
				Powered[NextIndex] = true;
				Open.Add(NextIndex);
			}
		}
	}

	const int32 TargetIndex = ToIndex(Size - 1, TargetRow);
	bSolved = Powered[TargetIndex] && (GetTileMask(TargetIndex) & CNRouteDir::E);
}
