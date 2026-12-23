#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

/** The errors of the operating system in words. */
class FSystemError
{
public:
	/**
	 * Returns what the system says about one of its errors, as words to put into a sentence, without the full stop and
	 * the line break that some systems end theirs with.
	 *
	 * @param Error What GetLastError says on Windows, and errno elsewhere.
	 * @param Subject The name of what the error is about, UTF-8: Windows leaves a place for it in some of its texts,
	 * as in "%1 is not a valid Win32 application".
	 */
	static std::string Describe(uint32 Error, std::string_view Subject);
};
