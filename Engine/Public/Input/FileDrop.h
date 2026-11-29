#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <optional>
#include <string>
#include <vector>

/** Files that were dropped on a window together, from another program, and where. */
struct FFileDrop
{
	/** The files and folders, each its whole path in UTF-8, in the order the system gave them; never none. */
	std::vector<std::string> Paths;

	/**
	 * Where they were dropped: where the mouse was when they were, which the window reports first. Nothing if it was
	 * not known where the mouse was.
	 */
	std::optional<FVector2D> Position;

	bool operator==(const FFileDrop& Other) const = default;
};
