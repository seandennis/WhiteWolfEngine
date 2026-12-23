#pragma once

#include "CoreMinimal.h"

#include "Platform/NativeLibraryHandle.h"

#include <filesystem>
#include <optional>
#include <string>

/**
 * Libraries of machine code that the process loads while it runs: a DLL on Windows, a shared object elsewhere. A
 * library that Load loads stays loaded until the process ends, so that nothing it registered, such as its classes,
 * outlives its code. One that LoadUnloadable loads can be unloaded, by whoever sees to it that nothing of it is left
 * (D-138).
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
	 * Loads a library as Load does, so that it can be unloaded again. A library that is loaded already is loaded once
	 * more: it stays loaded until it was unloaded as many times as it was loaded, and one that Load loaded, or that
	 * another library needs, stays loaded all the same.
	 *
	 * @param Path The whole path of the library's file, as for Load.
	 * @param OutError Set to the sentence that Load gives if the library cannot be loaded.
	 * @return What Unload takes, or nothing if the library cannot be loaded.
	 */
	ENGINE_API static std::optional<FNativeLibraryHandle> LoadUnloadable(
		const std::filesystem::path& Path, std::string& OutError);

	/**
	 * Unloads a library that LoadUnloadable loaded. Nothing of it may be used after: no code, no object of a type of
	 * it, and nothing that points to either, such as the classes that it registered (WClass::UnregisterClasses). The
	 * engine cannot check that.
	 *
	 * A library that something else still holds stays loaded, which is a warning to LogPlatform and no failure: whoever
	 * unloads it is done with it, and what stays is its memory and, on Windows, the use of its file.
	 *
	 * @param Handle What LoadUnloadable gave, which is empty after. Giving an empty one, as after it was moved from or
	 *		  given before, is a fatal error.
	 * @param OutError Set to a sentence that names the file and gives the system's reason if the system refuses.
	 * @return False if the system refuses, which leaves the handle as it was.
	 */
	ENGINE_API static bool Unload(FNativeLibraryHandle&& Handle, std::string& OutError);

	/**
	 * Returns true if the library at a whole path is loaded into the process, by Load or LoadUnloadable or because
	 * another library needed it. Asking loads nothing.
	 */
	ENGINE_API static bool IsLoaded(const std::filesystem::path& Path);

	/**
	 * Returns the file of the library or the program whose code or data holds an address, or nothing if the address
	 * is in no file that the process loaded, as an address of memory that was allocated is not.
	 */
	ENGINE_API static std::optional<std::filesystem::path> FindModuleOfAddress(const void* Address);

	/**
	 * Returns the file of a library that LoadUnloadable loaded, in the same text as FindModuleOfAddress gives for an
	 * address in it, whatever text of the path it was loaded by; or nothing if the system does not say. Asking with an
	 * empty handle is a fatal error.
	 */
	ENGINE_API static std::optional<std::filesystem::path> FindFile(const FNativeLibraryHandle& Handle);

	/** Returns the file of the engine's own library, WhiteWolfEngine.dll (libWhiteWolfEngine.so on Linux). */
	ENGINE_API static std::filesystem::path GetEngineLibraryPath();
};
