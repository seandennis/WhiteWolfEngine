#include "Scripting/GameModule.h"

#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Logging/LogModuleUse.h"
#include "Object/Class.h"
#include "Object/ClassObjectCount.h"
#include "Object/GarbageCollector.h"
#include "Object/Object.h"
#include "Object/ObjectSystem.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModuleStamp.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <format>
#include <iterator>
#include <system_error>
#include <thread>
#include <utility>

constinit FLogCategory LogGameModule("LogGameModule", ELogVerbosity::Log);

namespace
{
	/** The name of the file beside the engine's library that holds the hash of the engine's public headers (D-136). */
	constexpr std::string_view EngineInterfaceFileName = "WhiteWolfEngine.wwinterface";

	/** The name of the program database of a game module, which only Windows has, and not in every configuration. */
	constexpr std::string_view ProgramDatabaseFileName = "WhiteWolfGame.pdb";

	/** How long the directories of earlier copies are tried to be removed. */
	constexpr std::chrono::seconds RemovalPatience(1);

	/** The module that is loaded, or null. */
	const FGameModule* LoadedModule = nullptr;

	/** The number of the last directory that a copy was made in by this process. */
	uint64 LastCopyNumber = 0;

	std::filesystem::path GetLibraryFile(const std::filesystem::path& Directory)
	{
		return Directory / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
	}

	/**
	 * Adds a value to the text of what is different, unless it is the engine's.
	 *
	 * @param What The value in words, as "the configuration".
	 */
	void AppendDifference(
		std::string& Differences, std::string_view What, const std::string& Module, std::string Engine)
	{
		if (Module != Engine)
		{
			Differences += std::format(
				"{}{} is \"{}\" and the engine's \"{}\"", Differences.empty() ? "" : ", ", What, Module, Engine);
		}
	}

	// The checks of a module that was built. Each looks at the directory of the module's files and says what is wrong
	// in OutError, and none knows whether the library is to be copied, so that only CheckLibraryIsStamped, the one that
	// holds a time of the file, is of a library that lies where it was built (D-138).

	/** Checks that a module was built with what the engine was built with. */
	bool CheckToolchain(const FGameModuleStamp& Stamp, const std::filesystem::path& Directory, std::string& OutError)
	{
		std::string Differences;
		AppendDifference(Differences, "its compiler", Stamp.CompilerId, WW_ENGINE_COMPILER_ID);
		AppendDifference(Differences, "the version of its compiler", Stamp.CompilerVersion, WW_ENGINE_COMPILER_VERSION);
		AppendDifference(Differences, "its configuration", Stamp.Configuration, WW_ENGINE_CONFIGURATION);
		AppendDifference(Differences, "the list of its sanitizers", Stamp.Sanitizers, WW_ENGINE_SANITIZERS);
		if (Differences.empty())
		{
			return true;
		}
		OutError = std::format("the game module in '{}' was not built as the engine was: {}",
			FFileHelper::PathToUtf8(Directory),
			Differences);
		return false;
	}

	/** Checks that a module was built for the engine's public headers as they were when this engine was built. */
	bool CheckEngineInterface(
		const FGameModuleStamp& Stamp, const std::filesystem::path& Directory, std::string& OutError)
	{
		std::string EngineInterface;
		std::string ReadError;
		const std::filesystem::path InterfaceFile =
			FNativeLibrary::GetEngineLibraryPath().parent_path() / FFileHelper::PathFromUtf8(EngineInterfaceFileName);
		if (!FFileHelper::LoadFileToString(InterfaceFile, EngineInterface, ReadError))
		{
			OutError = std::format("whether the game module in '{}' fits the engine cannot be told: {}",
				FFileHelper::PathToUtf8(Directory),
				ReadError);
			return false;
		}
		if (Stamp.EngineInterface != EngineInterface)
		{
			OutError = std::format("the game module in '{}' was built for other headers of the engine: build it again",
				FFileHelper::PathToUtf8(Directory));
			return false;
		}
		return true;
	}

	/** Checks that a module's library is there. */
	bool CheckLibraryIsThere(const std::filesystem::path& Directory, std::string& OutError)
	{
		std::error_code Error;
		const std::filesystem::path LibraryFile = GetLibraryFile(Directory);
		if (!std::filesystem::is_regular_file(LibraryFile, Error))
		{
			OutError =
				std::format("the library of the game module, '{}', is not there", FFileHelper::PathToUtf8(LibraryFile));
			return false;
		}
		return true;
	}

	/** Checks that a module's library is the one that its stamp was written for, by its size and its time. */
	bool CheckLibraryIsStamped(
		const FGameModuleStamp& Stamp, const std::filesystem::path& Directory, std::string& OutError)
	{
		const std::filesystem::path LibraryFile = GetLibraryFile(Directory);
		const FFileStamp LibraryStamp = FFileStamp::Read(LibraryFile);
		if (LibraryStamp.Size != Stamp.LibrarySize ||
			LibraryStamp.GetWriteTimeSeconds() != Stamp.LibraryWriteTimeSeconds)
		{
			OutError = std::format("the library '{}' is not the one that its stamp {} was written for: build it again",
				FFileHelper::PathToUtf8(LibraryFile),
				FGameModuleStamp::FileName);
			return false;
		}
		return true;
	}

	/**
	 * Checks that no registered class has the name of a class of a module, but for the classes of Replaced, which is
	 * null for none, and that no descriptor of an available plugin names one. The registry is asked and not WClass,
	 * which hides the classes of plugins that are not active. The descriptors of every available plugin are asked: a
	 * plugin that names a class of the module could not be activated while the module is loaded, where its library is
	 * not loaded yet. They are asked for the names of the classes of Replaced too, which go and come back with the
	 * module.
	 */
	bool CheckClassNames(const FGameModuleStamp& Stamp,
		const std::filesystem::path& Directory,
		const FGameModule* Replaced,
		std::string& OutError)
	{
		const std::vector<FPluginDescriptor> Plugins = FPluginManager::GetAvailable();
		for (const std::string& ClassName : Stamp.Classes)
		{
			WClass* const Class = FObjectSystem::Get().FindClass(ClassName);
			const bool bIsReplaced =
				Replaced != nullptr && std::ranges::find(Replaced->GetClasses(), Class) != Replaced->GetClasses().end();
			if (Class != nullptr && !bIsReplaced)
			{
				const std::filesystem::path OtherModule = Class->GetModuleFile();
				OutError =
					std::format("the game module in '{}' has a class {}, and there is a class of that name{} already",
						FFileHelper::PathToUtf8(Directory),
						ClassName,
						OtherModule.empty() ? std::string()
											: std::format(" in {}", FFileHelper::PathToUtf8(OtherModule.filename())));
				return false;
			}

			const auto Plugin = std::ranges::find_if(Plugins,
				[&ClassName](const FPluginDescriptor& Descriptor)
				{ return std::ranges::find(Descriptor.Classes, ClassName) != Descriptor.Classes.end(); });
			if (Plugin != Plugins.end())
			{
				OutError = std::format(
					"the game module in '{}' has a class {}, and so has the plugin {}, whether or not it is active",
					FFileHelper::PathToUtf8(Directory),
					ClassName,
					Plugin->Name);
				return false;
			}
		}
		return true;
	}

	/**
	 * Makes every check of a module but the one of its library's size and time.
	 *
	 * @return The module's stamp, or nothing if something is wrong with the module.
	 */
	std::optional<FGameModuleStamp> CheckModule(
		const std::filesystem::path& Directory, const FGameModule* Replaced, std::string& OutError)
	{
		if (!Directory.is_absolute())
		{
			OutError = std::format("the directory of a game module must be a whole path, which '{}' is not",
				FFileHelper::PathToUtf8(Directory));
			return std::nullopt;
		}
		std::optional<FGameModuleStamp> Stamp =
			FGameModuleStamp::LoadFromFile(Directory / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), OutError);
		const bool bIsFit = Stamp.has_value() && CheckToolchain(*Stamp, Directory, OutError) &&
			CheckEngineInterface(*Stamp, Directory, OutError) && CheckLibraryIsThere(Directory, OutError) &&
			CheckClassNames(*Stamp, Directory, Replaced, OutError);
		return bIsFit ? std::move(Stamp) : std::nullopt;
	}

	/** Makes every check of a module that lies where it was built; see CheckModule. */
	std::optional<FGameModuleStamp> CheckBuiltModule(
		const std::filesystem::path& Directory, const FGameModule* Replaced, std::string& OutError)
	{
		std::optional<FGameModuleStamp> Stamp = CheckModule(Directory, Replaced, OutError);
		return Stamp.has_value() && CheckLibraryIsStamped(*Stamp, Directory, OutError) ? std::move(Stamp)
																					   : std::nullopt;
	}

	/** Returns the number that a file or folder of the load directory is called, or nothing for another name. */
	std::optional<uint64> FindCopyNumber(const std::filesystem::path& Path)
	{
		const std::string Name = FFileHelper::PathToUtf8(Path.filename());
		uint64 Number = 0;
		const std::from_chars_result Result = std::from_chars(Name.data(), Name.data() + Name.size(), Number);
		// No copy was given a name with something after the number or with zeros before it.
		const bool bIsNumber = Result.ec == std::errc() && std::to_string(Number) == Name;
		return bIsNumber ? std::optional<uint64>(Number) : std::nullopt;
	}

	/** Returns what the load directory holds under a number, or nothing for a directory that is not there. */
	std::vector<std::filesystem::path> FindNumberedEntries(const std::filesystem::path& LoadDirectory)
	{
		std::vector<std::filesystem::path> Entries;
		std::error_code Error;
		std::filesystem::directory_iterator Entry(LoadDirectory, Error);
		for (; !Error && Entry != std::filesystem::directory_iterator(); Entry.increment(Error))
		{
			if (FindCopyNumber(Entry->path()).has_value())
			{
				Entries.push_back(Entry->path());
			}
		}
		return Entries;
	}

	/**
	 * Removes the directory of a copy that is not loaded. Its library goes first: where the system does not let go of
	 * it, as Windows does not while a process has it loaded, the rest stays with it, as that process may load it again.
	 * Another program may have a file of it open for a moment, as a virus scanner does (D-100), so it is tried again
	 * until a time, and the log says once that it waits.
	 */
	bool RemoveCopy(const std::filesystem::path& Directory, std::chrono::steady_clock::time_point Deadline)
	{
		constexpr std::chrono::milliseconds Pause(5);
		bool bHasSaidThatItWaits = false;
		while (true)
		{
			std::error_code Error;
			std::filesystem::remove(GetLibraryFile(Directory), Error);
			if (!Error)
			{
				std::filesystem::remove_all(Directory, Error);
			}
			if (!Error)
			{
				return true;
			}
			if (std::chrono::steady_clock::now() >= Deadline)
			{
				WW_LOG(LogGameModule,
					Warning,
					"The copy of a game module in '{}' cannot be removed: {}",
					FFileHelper::PathToUtf8(Directory),
					FFileHelper::DescribeError(Error));
				return false;
			}
			if (!bHasSaidThatItWaits)
			{
				bHasSaidThatItWaits = true;
				WW_LOG(LogGameModule,
					Log,
					"Waiting to remove the copy of a game module in '{}': {}",
					FFileHelper::PathToUtf8(Directory),
					FFileHelper::DescribeError(Error));
			}
			std::this_thread::sleep_for(Pause);
		}
	}

	/** Removes the directories of earlier copies from the load directory: those whose names are numbers but for one. */
	void RemoveOtherCopies(const std::filesystem::path& LoadDirectory, const std::filesystem::path& CopyDirectory)
	{
		const std::chrono::steady_clock::time_point Deadline = std::chrono::steady_clock::now() + RemovalPatience;
		for (const std::filesystem::path& Entry : FindNumberedEntries(LoadDirectory))
		{
			std::error_code Error;
			if (Entry.filename() != CopyDirectory.filename() && std::filesystem::is_directory(Entry, Error))
			{
				RemoveCopy(Entry, Deadline);
			}
		}
	}

	/** The directory that a copy of a module is made in, and what was made for it. */
	struct FCopyPlace
	{
		std::filesystem::path Directory;

		/** The folders above it that were not there, the deepest first. */
		std::vector<std::filesystem::path> NewFolders;
	};

	/** Takes away the directory of a copy that was not loaded, and the folders that were made for it. */
	void RemoveCopyPlace(const FCopyPlace& Place)
	{
		if (RemoveCopy(Place.Directory, std::chrono::steady_clock::now() + RemovalPatience))
		{
			for (const std::filesystem::path& Folder : Place.NewFolders)
			{
				std::error_code Error;
				std::filesystem::remove(Folder, Error);
			}
		}
	}

	/** Makes a directory for a copy, whose number is above every number there and every one that was used before. */
	std::optional<FCopyPlace> MakeCopyPlace(const std::filesystem::path& LoadDirectory, std::string& OutError)
	{
		uint64 Number = LastCopyNumber;
		for (const std::filesystem::path& Entry : FindNumberedEntries(LoadDirectory))
		{
			Number = std::max(Number, *FindCopyNumber(Entry));
		}
		++Number;

		FCopyPlace Place;
		Place.Directory = LoadDirectory / FFileHelper::PathFromUtf8(std::to_string(Number));
		std::error_code Error;
		for (std::filesystem::path Folder = LoadDirectory;
			 Folder.has_relative_path() && !std::filesystem::exists(Folder, Error) && !Error;
			 Folder = Folder.parent_path())
		{
			Place.NewFolders.push_back(Folder);
		}

		std::string Reason;
		if (FFileHelper::IsFreeOfDeviceNames(Place.Directory, Reason))
		{
			std::filesystem::create_directories(Place.Directory, Error);
			if (!Error)
			{
				LastCopyNumber = Number;
				return Place;
			}
			Reason = FFileHelper::DescribeError(Error);
			RemoveCopyPlace(Place);
		}
		OutError = std::format("cannot make the directory '{}' for a copy of the game module: {}",
			FFileHelper::PathToUtf8(Place.Directory),
			Reason);
		return std::nullopt;
	}

	/** Copies a file into a directory under its own name. */
	bool CopyFileInto(const std::filesystem::path& File, const std::filesystem::path& Directory, std::string& OutError)
	{
		std::error_code Error;
		std::filesystem::copy_file(File, Directory / File.filename(), Error);
		if (Error)
		{
			OutError = std::format("cannot copy '{}' into '{}': {}",
				FFileHelper::PathToUtf8(File),
				FFileHelper::PathToUtf8(Directory),
				FFileHelper::DescribeError(Error));
			return false;
		}
		return true;
	}

	/**
	 * Copies the files of a module: its library, its program database if it has one, and its stamp, which is written
	 * for the copy of the library, whose time not every system keeps, so that the copy is a built module by itself.
	 */
	bool CopyModule(const std::filesystem::path& BuiltDirectory,
		const std::filesystem::path& CopyDirectory,
		FGameModuleStamp Stamp,
		std::string& OutError)
	{
		if (!CopyFileInto(GetLibraryFile(BuiltDirectory), CopyDirectory, OutError))
		{
			return false;
		}
		const std::filesystem::path ProgramDatabase =
			BuiltDirectory / FFileHelper::PathFromUtf8(ProgramDatabaseFileName);
		std::error_code Error;
		if (std::filesystem::is_regular_file(ProgramDatabase, Error) &&
			!CopyFileInto(ProgramDatabase, CopyDirectory, OutError))
		{
			return false;
		}
		const FFileStamp CopyStamp = FFileStamp::Read(GetLibraryFile(CopyDirectory));
		Stamp.LibrarySize = CopyStamp.Size;
		Stamp.LibraryWriteTimeSeconds = CopyStamp.GetWriteTimeSeconds();
		return FFileHelper::SaveStringToFile(
			Stamp.ToText(), CopyDirectory / FFileHelper::PathFromUtf8(FGameModuleStamp::FileName), OutError);
	}

	/** Checks that the classes that a library registered are those of its stamp, in whatever order. */
	bool CheckRegisteredClasses(
		const FGameModuleStamp& Stamp, const std::vector<WClass*>& Classes, std::string& OutError)
	{
		std::vector<std::string> Expected = Stamp.Classes;
		std::vector<std::string> Registered;
		for (const WClass* const Class : Classes)
		{
			Registered.push_back(Class->GetName());
		}
		std::ranges::sort(Expected);
		std::ranges::sort(Registered);
		if (Expected == Registered)
		{
			return true;
		}

		const auto JoinDifference = [](const std::vector<std::string>& First, const std::vector<std::string>& Second)
		{
			std::vector<std::string> Difference;
			std::ranges::set_difference(First, Second, std::back_inserter(Difference));
			std::string Text;
			for (const std::string& Name : Difference)
			{
				Text += (Text.empty() ? "" : ", ") + Name;
			}
			return Text.empty() ? std::string("nothing") : Text;
		};
		OutError = std::format(
			"the library of the game module and its stamp do not agree on its classes: the stamp alone has {}, and the "
			"library alone {}",
			JoinDifference(Expected, Registered),
			JoinDifference(Registered, Expected));
		return false;
	}

	/** Unregisters the classes of a library and gives the library back to the system. Nothing of it may be in use. */
	void UnloadLibrary(FNativeLibraryHandle Library, const std::vector<WClass*>& Classes)
	{
		// The classes go while the library is loaded: destroying their properties and functions runs its code.
		WClass::UnregisterClasses(Classes);
		std::string Error;
		if (!FNativeLibrary::Unload(std::move(Library), Error))
		{
			// The classes are gone, so what stays is memory that nothing uses.
			WW_LOG(LogGameModule, Warning, "The library of the game module stays loaded: {}", Error);
		}
	}
}

struct FGameModule::FLoadedLibrary
{
	FNativeLibraryHandle Handle;

	/** The file of the copy that was loaded. */
	std::filesystem::path File;

	/** The same file as the system names it. */
	std::filesystem::path CodeFile;

	/** The classes that the library registered, a class after its base class. */
	std::vector<WClass*> RegisteredClasses;
};

bool FGameModule::CheckBuild(
	const std::filesystem::path& BuiltDirectory, const FGameModule* Replaced, std::string& OutError)
{
	return CheckBuiltModule(BuiltDirectory, Replaced, OutError).has_value();
}

std::unique_ptr<FGameModule> FGameModule::Load(
	const std::filesystem::path& BuiltDirectory, const std::filesystem::path& LoadDirectory, std::string& OutError)
{
	WW_CHECKF(LoadedModule == nullptr, "A game module cannot be loaded while another is loaded");
	if (!LoadDirectory.is_absolute())
	{
		OutError = std::format("a copy of a game module is made in a directory of a whole path, which '{}' is not",
			FFileHelper::PathToUtf8(LoadDirectory));
		return nullptr;
	}
	// The classes of a library that turns out not to agree with its stamp could not be unregistered.
	if (FGarbageCollector::IsCollectionInProgress())
	{
		OutError = "a game module cannot be loaded while a collection is in progress";
		return nullptr;
	}
	std::optional<FGameModuleStamp> Stamp = CheckBuiltModule(BuiltDirectory, nullptr, OutError);
	if (!Stamp.has_value())
	{
		return nullptr;
	}

	const std::optional<FCopyPlace> Place = MakeCopyPlace(LoadDirectory, OutError);
	if (!Place.has_value())
	{
		return nullptr;
	}
	if (!CopyModule(BuiltDirectory, Place->Directory, *Stamp, OutError))
	{
		RemoveCopyPlace(*Place);
		return nullptr;
	}

	// Whatever is registered while the library is loaded is the library's: its classes register themselves then, and a
	// game module links the engine and nothing else, so that the system loads no other library of classes with it
	// (ww_add_game_module, D-136).
	const std::filesystem::path LibraryFile = GetLibraryFile(Place->Directory);
	const std::vector<WClass*>& RegisteredClasses = FObjectSystem::Get().GetClasses();
	const std::size_t ClassCountBefore = RegisteredClasses.size();
	std::optional<FNativeLibraryHandle> LoadedLibrary = FNativeLibrary::LoadUnloadable(LibraryFile, OutError);
	if (!LoadedLibrary.has_value())
	{
		RemoveCopyPlace(*Place);
		return nullptr;
	}
	std::vector<WClass*> NewClasses(
		RegisteredClasses.begin() + static_cast<std::ptrdiff_t>(ClassCountBefore), RegisteredClasses.end());
	const std::optional<std::filesystem::path> LoadedCodeFile = FNativeLibrary::FindFile(*LoadedLibrary);
	if (!LoadedCodeFile.has_value())
	{
		OutError = std::format("the system does not say which file the library of the game module is, loaded from '{}'",
			FFileHelper::PathToUtf8(LibraryFile));
		UnloadLibrary(std::move(*LoadedLibrary), NewClasses);
		RemoveCopyPlace(*Place);
		return nullptr;
	}
	if (!CheckRegisteredClasses(*Stamp, NewClasses, OutError))
	{
		// What the library's code gave the log as it was loaded would be called after the code is gone.
		const FLogModuleUse LogUse = FLogModuleUse::Remove(*LoadedCodeFile);
		if (LogUse.SinkCount > 0)
		{
			OutError +=
				std::format("; sinks that its code had added to the log were taken out of it: {}", LogUse.SinkCount);
		}
		if (LogUse.bHasFatalErrorHandler)
		{
			OutError += "; the handler of fatal errors that its code had set was taken out";
		}
		UnloadLibrary(std::move(*LoadedLibrary), NewClasses);
		RemoveCopyPlace(*Place);
		return nullptr;
	}

	RemoveOtherCopies(LoadDirectory, Place->Directory);
	WW_LOG(LogGameModule,
		Log,
		"Loaded the game module '{}' with {} classes",
		FFileHelper::PathToUtf8(LibraryFile),
		NewClasses.size());
	return std::make_unique<FGameModule>(
		FLoadedLibrary{std::move(*LoadedLibrary), LibraryFile, *LoadedCodeFile, std::move(NewClasses)});
}

FGameModule::FGameModule(FLoadedLibrary InLibrary)
	: Library(std::move(InLibrary.Handle))
	, LoadedFile(std::move(InLibrary.File))
	, CodeFile(std::move(InLibrary.CodeFile))
	, Classes(std::move(InLibrary.RegisteredClasses))
{
	LoadedModule = this;
}

FGameModule::~FGameModule()
{
	if (LoadedModule == this)
	{
		LoadedModule = nullptr;
	}
}

bool FGameModule::IsLoaded()
{
	return LoadedModule != nullptr;
}

FGameModuleRemains FGameModule::LetGo()
{
	FGameModuleRemains Remains;
	Remains.Objects.resize(Classes.size());
	// All are counted before the first is destroyed, which may destroy others.
	const std::vector<WObject*> Objects = FObjectSystem::Get().FindObjectsOfClasses(Classes);
	for (const WObject* const Object : Objects)
	{
		const std::ptrdiff_t ClassIndex = std::ranges::find(Classes, Object->GetClass()) - Classes.begin();
		FClassObjectCount& Count = Remains.Objects[static_cast<std::size_t>(ClassIndex)];
		++Count.ObjectCount;
		if (Object->IsRooted())
		{
			++Count.RootedObjectCount;
		}
	}
	for (WObject* const Object : Objects)
	{
		Object->Destroy();
	}

	const FLogModuleUse LogUse = FLogModuleUse::Remove(CodeFile);
	Remains.SinkCount = LogUse.SinkCount;
	Remains.bHadFatalErrorHandler = LogUse.bHasFatalErrorHandler;
	return Remains;
}

bool FGameModule::Unload(std::string& OutError)
{
	WW_CHECKF(Library.has_value(), "A game module that is not loaded cannot be unloaded");
	if (FGarbageCollector::IsCollectionInProgress())
	{
		OutError = "the game module cannot be unloaded while a collection is in progress";
		return false;
	}

	std::string Objects;
	const std::vector<FClassObjectCount> Counts = WClass::CountObjectsOfClasses(Classes);
	for (std::size_t Index = 0; Index < Counts.size(); ++Index)
	{
		if (Counts[Index].ObjectCount > 0)
		{
			Objects += std::format("{}{} of {} ({} in the root set)",
				Objects.empty() ? "" : ", ",
				Counts[Index].ObjectCount,
				Classes[Index]->GetName(),
				Counts[Index].RootedObjectCount);
		}
	}
	if (!Objects.empty())
	{
		OutError = std::format("the game module cannot be unloaded: objects of its classes exist: {}", Objects);
		return false;
	}

	const FLogModuleUse LogUse = FLogModuleUse::Find(CodeFile);
	if (LogUse.SinkCount > 0)
	{
		OutError = std::format(
			"the game module cannot be unloaded: sinks that its code added are in the log: {}", LogUse.SinkCount);
		return false;
	}
	if (LogUse.bHasFatalErrorHandler)
	{
		OutError = "the game module cannot be unloaded: the handler of fatal errors in force is one that its code set";
		return false;
	}

	for (const WClass* const Class : FObjectSystem::Get().GetClasses())
	{
		const bool bIsOfModule = std::ranges::find(Classes, Class) != Classes.end();
		const bool bDerivesFromModule = std::ranges::find(Classes, Class->GetSuperClass()) != Classes.end();
		if (!bIsOfModule && bDerivesFromModule)
		{
			OutError = std::format("the game module cannot be unloaded: the class {}, which is not its own, derives "
								   "from its class {}",
				Class->GetName(),
				Class->GetSuperClass()->GetName());
			return false;
		}
	}

	UnloadLibrary(*std::exchange(Library, std::nullopt), Classes);
	Classes.clear();
	LoadedModule = nullptr;
	WW_LOG(LogGameModule, Log, "Unloaded the game module '{}'", FFileHelper::PathToUtf8(LoadedFile));
	return true;
}
