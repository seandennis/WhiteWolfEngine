#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <optional>
#include <string>

/**
 * Libraries of machine code that the process loads while it runs: a DLL on Windows, a shared object elsewhere. A
 * library that is loaded stays loaded until the process ends, so that nothing it registered, such as its classes,
 * outlives its code.
 *
 * Every path is a whole path, and a library is loaded from where it is named. On Windows, the libraries it needs are
 * looked for beside it and then beside the program and where the system keeps its own, never in the working
 * directory or the directories of the PATH, which others may be able to write to. On Linux, the system finds them as
 * it finds those of a program, through the paths that the build writes into each library.
 */
class FNativeLibrary
{
public:
	/**
	 * Loads a library, and the libraries it needs, if they are not loaded yet. Loading a library that is loaded
	 * already does nothing and succeeds. No window of the system asks anything when a library cannot be loaded.
	 *
	 * @param Path The whole path of the library's file. A path that is not whole is refused.
	 * @param OutError Set to a sentence that names the file and gives the system's reason if the library cannot be
	 *		  loaded, as when the file or a library it needs is missing or is no library for this machine, or says
	 *		  that the path is not whole.
	 * @return True if the library is loaded.
	 */
	ENGINE_API static bool Load(const std::filesystem::path& Path, std::string& OutError);

	/**
	 * Returns true if the library at a whole path is loaded into the process, by Load or because another library
	 * needed it. Asking loads nothing.
	 */
	ENGINE_API static bool IsLoaded(const std::filesystem::path& Path);

	/**
	 * Returns the file of the library or the program whose code or data holds an address, or nothing if the address
	 * is in no file that the process loaded, as an address of memory that was allocated is not.
	 */
	ENGINE_API static std::optional<std::filesystem::path> FindModuleOfAddress(const void* Address);

	/** Returns the file of the engine's own library, WhiteWolfEngine.dll (libWhiteWolfEngine.so on Linux). */
	ENGINE_API static std::filesystem::path GetEngineLibraryPath();
};
