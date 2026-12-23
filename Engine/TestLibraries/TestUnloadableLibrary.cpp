#include "Core/CoreTypes.h"

/** Returns a number, so that the library has code. Nothing calls it: the tests only load and unload the library. */
extern "C" DLLEXPORT int32 GetTestUnloadableLibraryNumber()
{
	return 43;
}
