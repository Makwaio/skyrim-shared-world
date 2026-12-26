#pragma once

#include <Forms/TESForm.h>

#include <Components/TESFullName.h>

struct TESWorldSpace : TESForm
{
    // aX and aY are coordinates, not positions
    TESObjectCELL* LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept;
    // The cell to move someone to: the one there if this game has it, and otherwise the world's own cell, where the game keeps
    // everyone who is far away. LoadCell reads the cell from the game files in the middle of whatever the game itself is
    // loading, and the two lose each other's place (crash 25/12, 0x2BB140 below 0x1C1050).
    TESObjectCELL* GetCellForMove(int32_t aXCoordinate, int32_t aYCoordinate) noexcept;

    TESFullName fullName;
};
