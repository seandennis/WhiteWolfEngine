#pragma once

#include "Core/CoreTypes.h"

/**
 * Returns a number. The library TestLibrary calls it, so that TestLibrary cannot be loaded where TestLibraryDependency
 * is not found: what the tests of FNativeLibrary need to see where the system looks for the libraries that a library
 * needs.
 */
extern "C" TESTLIBRARYDEPENDENCY_API int32 GetTestLibraryDependencyNumber();
