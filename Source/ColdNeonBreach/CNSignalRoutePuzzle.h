// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

/**
 * Signal Route hacking puzzle (phone companion).
 *
 * A Size x Size grid of wire tiles. The signal enters the left edge at SourceRow and must leave the
 * right edge at TargetRow. The player taps tiles to rotate them 90 degrees clockwise. ICE tiles are
 * locked: if any powered tile points a connector into an ICE tile, the hack is traced (penalty).
 *
 * Plain C++ (no UObject) so the generator and solver can be unit tested outside the Editor.
 * Owned and driven by UCNCompanionSubsystem; the game is the authority, the phone only sends taps.
 */

/** Connector bits, clockwise from north. */
namespace CNRouteDir
{
	constexpr uint8 N = 1 << 0;
	constexpr uint8 E = 1 << 1;
	constexpr uint8 S = 1 << 2;
	constexpr uint8 W = 1 << 3;
}

enum class ECNRouteTileType : uint8
{
	Straight, // N + S at rotation 0
	Corner,   // N + E at rotation 0
	Tee,      // N + E + S at rotation 0
	Ice       // Locked, no connectors
};

struct FCNRouteTile
{
	ECNRouteTileType Type = ECNRouteTileType::Straight;

	/** 0-3, number of 90 degree clockwise turns. */
	uint8 Rotation = 0;

	/** Rotation that solves the puzzle. Only meaningful for tiles on the generated path. */
	uint8 SolutionRotation = 0;
	bool bOnSolutionPath = false;

	bool IsIce() const { return Type == ECNRouteTileType::Ice; }
};

class FCNSignalRoutePuzzle
{
public:
	/** Builds a new puzzle. Size is clamped to 3-8, IceCount to what fits off the path. Always solvable. */
	void Generate(int32 InSize, int32 InIceCount, int32 Seed);

	/** Rotates a tile 90 degrees clockwise. Returns false for ICE, out of range or no puzzle. */
	bool Rotate(int32 X, int32 Y);

	/** Rotates one random non-ICE tile (high-BPM glitch). Returns the tile index, or INDEX_NONE. */
	int32 GlitchRandomTile(FRandomStream& Stream);

	/** Recomputes Powered, bSolved and bTouchingIce from the current rotations. */
	void Evaluate();

	/** Debug: puts every path tile in its solved rotation. */
	void ForceSolve();

	void Reset();

	bool IsValid() const { return Size > 0 && Tiles.Num() == Size * Size; }
	bool IsSolved() const { return bSolved; }
	bool IsTouchingIce() const { return bTouchingIce; }

	int32 GetSize() const { return Size; }
	int32 GetSourceRow() const { return SourceRow; }
	int32 GetTargetRow() const { return TargetRow; }
	const TArray<FCNRouteTile>& GetTiles() const { return Tiles; }
	const TArray<bool>& GetPowered() const { return Powered; }

	/** Connector mask of a tile type at a given rotation. */
	static uint8 GetMask(ECNRouteTileType Type, uint8 Rotation);
	uint8 GetTileMask(int32 Index) const;

	int32 ToIndex(int32 X, int32 Y) const { return Y * Size + X; }

private:
	int32 Size = 0;
	int32 SourceRow = 0;
	int32 TargetRow = 0;
	bool bSolved = false;
	bool bTouchingIce = false;

	TArray<FCNRouteTile> Tiles;
	TArray<bool> Powered;

	bool BuildPath(FRandomStream& Stream, TArray<FIntPoint>& OutPath) const;
};
