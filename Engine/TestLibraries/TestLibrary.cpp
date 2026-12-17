#include "Core/CoreTypes.h"
#include "TestLibraryDependency.h"

/** Returns one more than TestLibraryDependency's number: the call that makes this library need that one. */
extern "C" DLLEXPORT int32 GetTestLibraryNumber()
{
	return GetTestLibraryDependencyNumber() + 1;
}
