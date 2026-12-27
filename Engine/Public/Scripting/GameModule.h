#pragma once

#include "CoreMinimal.h"

#include "Platform/NativeLibraryHandle.h"
#include "Scripting/GameModuleRemains.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class WClass;

/** Log category of the game module. */
extern ENGINE_API FLogCategory LogGameModule;

/**
 * The scripts of a game: the library WhiteWolfGame, whose classes register themselves when it is loaded, and which is
 * unloaded again once nothing of it lives, so that it can be loaded anew after it was built again (D-138).
 *
 * A module is built into a directory of its own, with its library, the stamp of it (FGameModuleStamp) and on Windows
 * its program database. It is loaded from a copy, so that the next build can write its files while the copy is
 * loaded, and a debugger takes the program database beside the copy. The module is checked before any of its code
 * runs, because one that was built against other headers of the engine, or with another compiler, would break the
 * engine in ways that nothing could report.
 *
 * One module is loaded at a time. Destroying a module that is loaded does nothing to its library and its classes,
 * which then stay until the process ends, as those of a plugin do: unloading can be refused, which a destructor could
 * not say. Everything here is of the main thread.
 */
class FGameModule
{
private:
	/** A library that Load has loaded, with what it found of it. */
	struct FLoadedLibrary;

public:
	/** The name of the library of every game module, without what the system puts around it, as ".dll". */
	static constexpr std::string_view LibraryName = "WhiteWolfGame";

	/**
	 * Checks whether Load would take a module that was built, short of copying and loading it, and changes nothing.
	 *
	 * @param BuiltDirectory The whole path of the directory with the module's library and its stamp.
	 * @param Replaced The module that is to be unloaded before this one is loaded, whose classes may have the names of
	 *		  classes of this one, or null.
	 * @param OutError Set to a sentence that says what is wrong with the module if Load would refuse it.
	 * @return True if nothing is wrong with it.
	 */
	ENGINE_API static bool CheckBuild(
		const std::filesystem::path& BuiltDirectory, const FGameModule* Replaced, std::string& OutError);

	/**
	 * Copies a module that was built and loads the copy, whose classes are then registered.
	 *
	 * Refused, with nothing loaded and the load directory left as it was: a path that is not whole; a stamp that
	 * cannot be read; a module of another compiler, configuration or set of sanitizers than the engine's, or that was
	 * built for other headers of the engine than those of WhiteWolfEngine.wwinterface beside the engine's library, and
	 * every module where that file cannot be read; a library that is not there, or whose size or time is not that of
	 * the stamp; a class whose name a registered class has, also one of a plugin that is not active, or that the
	 * descriptor of an available plugin names; a load directory or a copy that cannot be made; a copy that the system
	 * cannot load; and, unloaded again, a library of which the system does not say which file it is and one whose
	 * classes are not those of its stamp. So is every module while a collection is in progress
	 * (FGarbageCollector::IsCollectionInProgress), in which no class can be unregistered.
	 *
	 * It is a fatal error while another module is loaded.
	 *
	 * @param BuiltDirectory The whole path of the directory with the module's library and its stamp: what a build
	 *		  made, or the directory of a copy that was loaded before (GetLoadedFile), which has both.
	 * @param LoadDirectory The whole path of the directory that the copy is made in, which is made where it is not
	 *		  there. The copy has a directory of its own there, whose name is a number that none there has and that none
	 *		  had in this process before. Once the copy is loaded, the other directories there whose names are numbers
	 *		  are removed, those of earlier copies; one that cannot be removed is left for the next load, with a
	 *		  warning.
	 * @param OutError Set to a sentence that says why the module was refused.
	 * @return The module, or null if it was refused.
	 */
	ENGINE_API static std::unique_ptr<FGameModule> Load(
		const std::filesystem::path& BuiltDirectory, const std::filesystem::path& LoadDirectory, std::string& OutError);

	/** Takes a library that was loaded. For Load, which makes every object of this class: no one else has one. */
	explicit FGameModule(FLoadedLibrary InLibrary);

	ENGINE_API ~FGameModule();

	FGameModule(const FGameModule&) = delete;
	FGameModule& operator=(const FGameModule&) = delete;

	/**
	 * Takes away what would keep the module loaded, as far as the engine can see it: destroys every object of its
	 * classes that is not destroyed yet, also one in the root set, which it takes out of it; removes from the log every
	 * sink that the module's code added; and puts back the default handler of fatal errors where the module's code has
	 * set the one in force. It collects nothing, so the objects are there until the next collection.
	 *
	 * A handler that was in force before the module set its own is not put back. What the module's code makes while it
	 * is let go of can still be in the way of Unload: an object that an OnDestroyed made and put into the root set, or
	 * a sink that a BeginDestroy or a destructor gave the log in the collection that follows.
	 *
	 * @return What was found and let go of, which a script should not have left behind.
	 */
	ENGINE_API FGameModuleRemains LetGo();

	/**
	 * Unregisters the module's classes and unloads its library. It destroys no object and collects nothing: whoever
	 * unloads lets go of what is left of the module (LetGo) and collects garbage before.
	 *
	 * Refused, with the module loaded and working as before: while an object of one of its classes exists, also one
	 * that is destroyed and that no collection has freed yet; while the log has a sink that the module's code added, or
	 * the handler of fatal errors in force is one that it set; while a class that is not the module's derives from one
	 * of its classes; and while a collection is in progress.
	 *
	 * After it the module has no classes, and its copy is left where it is, from which it can be loaded again. It is a
	 * fatal error for a module that was unloaded before.
	 *
	 * @param OutError Set to a sentence that says what keeps the module, with the classes and the numbers of objects.
	 * @return True if the module is unloaded.
	 */
	ENGINE_API bool Unload(std::string& OutError);

	/** Returns whether a game module is loaded. */
	ENGINE_API static bool IsLoaded();

	/** Returns the classes that the module registered, a class after its base class; none once it is unloaded. */
	const std::vector<WClass*>& GetClasses() const
	{
		return Classes;
	}

	/** Returns the file of the copy that was loaded, also once it is unloaded. */
	const std::filesystem::path& GetLoadedFile() const
	{
		return LoadedFile;
	}

private:
	/** The loaded library, or nothing once it is unloaded. */
	std::optional<FNativeLibraryHandle> Library;

	std::filesystem::path LoadedFile;

	/** The same file as the system names it, by which the log knows the module's code (FNativeLibrary::FindFile). */
	std::filesystem::path CodeFile;

	std::vector<WClass*> Classes;
};
