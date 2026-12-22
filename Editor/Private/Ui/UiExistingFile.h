#pragma once

#include "CoreMinimal.h"

/** What a command of the user interface that writes a file of the project does where the file is there already. */
enum class EUiExistingFile : uint8
{
	/** The file is left as it is, and the command is refused. */
	Keep,

	/** The file is written over, as the user said it should be. */
	Replace,
};
