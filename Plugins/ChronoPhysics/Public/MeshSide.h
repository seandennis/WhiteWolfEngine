#pragma once

#include "CoreMinimal.h"

/**
 * A side of a triangle of a mesh, which collides on both (D-126): the front, from which its corners run
 * counter-clockwise and which its normal points to, or the back.
 */
enum class EMeshSide : uint8
{
	Front,
	Back,
};
