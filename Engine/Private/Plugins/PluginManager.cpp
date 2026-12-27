#include "Plugins/PluginManager.h"

#include "Core/FileHelper.h"
#include "Object/Class.h"
#include "Object/ObjectSystem.h"
#include "Platform/NativeLibrary.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

constinit FLogCategory LogPlugins("LogPlugins", ELogVerbosity::Log);

namespace
{
	/** A plugin that is available: its descriptor, and where its library is. */
	struct FAvailablePlugin
	{
		FPluginDescriptor Descriptor;
		std::filesystem::path LibraryFile;
	};

	/** What the manager knows. It lasts until the process ends, as the libraries do. */
	struct FPluginManagerState
	{
		/**
		 * Whether a directory has been read: the default one is read when the manager is first asked anything, or
		 * WClass first finds or lists classes.
		 */
		bool bHasReadDirectory = false;

		std::filesystem::path Directory;

		/** The available plugins, in the order of their names. */
		std::vector<FAvailablePlugin> Available;

		/** The names of the active plugins, in order. */
		std::vector<std::string> Active;

		/**
		 * The revision of the class registry when the classes were last given their plugins and hidden or shown. Those
		 * that register after, as the system loads a library without the manager, are given theirs when WClass next
		 * finds or lists classes. Zero before the first time, a revision that the registry never has: it holds the
		 * classes of WObject and WClass from the start.
		 */
		uint64 UpdatedRegistryRevision = 0;
	};

	FPluginManagerState& GetState()
	{
		static FPluginManagerState State;
		return State;
	}

	const FAvailablePlugin* FindAvailable(const FPluginManagerState& State, std::string_view Name)
	{
		const auto Iterator = std::ranges::find(State.Available,
			Name,
			[](const FAvailablePlugin& Plugin) -> const std::string& { return Plugin.Descriptor.Name; });
		return Iterator != State.Available.end() ? &*Iterator : nullptr;
	}

	/** Returns the descriptors of a directory, in the order of their files' names; nothing for no directory. */
	std::vector<std::filesystem::path> FindDescriptorFiles(const std::filesystem::path& Directory)
	{
		std::vector<std::filesystem::path> Files;
		std::error_code Error;
		if (!std::filesystem::exists(Directory, Error))
		{
			return Files;
		}
		std::filesystem::directory_iterator Entry(Directory, Error);
		for (; !Error && Entry != std::filesystem::directory_iterator(); Entry.increment(Error))
		{
			std::error_code TypeError;
			const bool bIsDescriptor =
				Entry->path().extension() == FPluginDescriptor::FileExtension && Entry->is_regular_file(TypeError);
			if (bIsDescriptor)
			{
				Files.push_back(Entry->path());
			}
		}
		if (Error)
		{
			WW_LOG(LogPlugins,
				Warning,
				"Cannot read the plugin directory {}: {}",
				FFileHelper::PathToUtf8(Directory),
				FFileHelper::DescribeError(Error));
		}
		std::ranges::sort(Files);
		return Files;
	}

	/**
	 * Leaves out every plugin of a list that depends on a plugin that is not in it, with a warning each, until each
	 * plugin that is left has all of its dependencies.
	 *
	 * @param Plugins The plugins, in the order of their names.
	 * @param LeftOut The names of the plugins that were left out before: a dependency among them is said to be left
	 *		  out rather than not available. Receives the names of those that this leaves out.
	 */
	void LeaveOutUnmetDependencies(std::vector<FAvailablePlugin>& Plugins, std::set<std::string>& LeftOut)
	{
		bool bHasLeftOutAny = true;
		while (bHasLeftOutAny)
		{
			bHasLeftOutAny = false;
			for (auto Iterator = Plugins.begin(); Iterator != Plugins.end();)
			{
				const auto Missing = std::ranges::find_if(Iterator->Descriptor.Dependencies,
					[&Plugins](const std::string& Dependency)
					{
						return std::ranges::none_of(Plugins,
							[&Dependency](const FAvailablePlugin& Plugin)
							{ return Plugin.Descriptor.Name == Dependency; });
					});
				if (Missing == Iterator->Descriptor.Dependencies.end())
				{
					++Iterator;
					continue;
				}
				WW_LOG(LogPlugins,
					Warning,
					"Leaving out the plugin {}: it depends on {}, which is {}",
					Iterator->Descriptor.Name,
					*Missing,
					LeftOut.contains(*Missing) ? "left out" : "not available");
				LeftOut.insert(Iterator->Descriptor.Name);
				Iterator = Plugins.erase(Iterator);
				bHasLeftOutAny = true;
			}
		}
	}

	/**
	 * Returns the plugins of a list that cannot be put in an order in which each comes after its dependencies,
	 * because they depend on one another in a circle or on such plugins. Every dependency is among the plugins.
	 */
	std::vector<const FAvailablePlugin*> FindUnorderable(const std::vector<FAvailablePlugin>& Plugins)
	{
		std::set<std::string> Ordered;
		bool bHasOrderedAny = true;
		while (bHasOrderedAny)
		{
			bHasOrderedAny = false;
			for (const FAvailablePlugin& Plugin : Plugins)
			{
				const bool bIsReady = !Ordered.contains(Plugin.Descriptor.Name) &&
					std::ranges::all_of(Plugin.Descriptor.Dependencies,
						[&Ordered](const std::string& Dependency) { return Ordered.contains(Dependency); });
				if (bIsReady)
				{
					Ordered.insert(Plugin.Descriptor.Name);
					bHasOrderedAny = true;
				}
			}
		}

		std::vector<const FAvailablePlugin*> Unorderable;
		for (const FAvailablePlugin& Plugin : Plugins)
		{
			if (!Ordered.contains(Plugin.Descriptor.Name))
			{
				Unorderable.push_back(&Plugin);
			}
		}
		return Unorderable;
	}

	/**
	 * Returns one circle of dependencies among plugins that cannot be ordered, beginning with the first of it in the
	 * order of names: each depends on the next, and the last on the first. Every plugin that cannot be ordered
	 * depends on another such plugin, so following the first such dependency from any of them comes round.
	 */
	std::vector<std::string> FindCircle(const std::vector<const FAvailablePlugin*>& Unorderable)
	{
		const auto FindPlugin = [&Unorderable](std::string_view Name)
		{
			return *std::ranges::find_if(
				Unorderable, [Name](const FAvailablePlugin* Plugin) { return Plugin->Descriptor.Name == Name; });
		};

		std::vector<std::string> Path;
		const FAvailablePlugin* Current = Unorderable.front();
		while (std::ranges::find(Path, Current->Descriptor.Name) == Path.end())
		{
			Path.push_back(Current->Descriptor.Name);
			const auto Next = std::ranges::find_if(Current->Descriptor.Dependencies,
				[&Unorderable](const std::string& Dependency)
				{
					return std::ranges::any_of(Unorderable,
						[&Dependency](const FAvailablePlugin* Plugin)
						{ return Plugin->Descriptor.Name == Dependency; });
				});
			Current = FindPlugin(*Next);
		}

		std::vector<std::string> Circle(std::ranges::find(Path, Current->Descriptor.Name), Path.end());
		std::ranges::rotate(Circle, std::ranges::min_element(Circle));
		return Circle;
	}

	/** Reads a directory's descriptors and returns the plugins that are available, with a warning for each other. */
	std::vector<FAvailablePlugin> ReadDirectory(const std::filesystem::path& Directory)
	{
		std::vector<FAvailablePlugin> Plugins;
		std::set<std::string> LeftOut;
		for (const std::filesystem::path& File : FindDescriptorFiles(Directory))
		{
			std::string Error;
			std::vector<std::string> Warnings;
			std::optional<FPluginDescriptor> Descriptor = FPluginDescriptor::LoadFromFile(File, Error, Warnings);
			for (const std::string& Warning : Warnings)
			{
				WW_LOG(LogPlugins, Warning, "{}: {}", FFileHelper::PathToUtf8(File), Warning);
			}
			if (!Descriptor.has_value())
			{
				WW_LOG(LogPlugins, Warning, "Leaving out a plugin: {}", Error);
				continue;
			}

			// The libraries are beside the program and the engine, where the system finds the libraries that each
			// needs, and the descriptors in a directory below them (D-116).
			std::filesystem::path LibraryFile = Directory.parent_path() /
				FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Descriptor->Name));
			std::error_code TypeError;
			if (!std::filesystem::is_regular_file(LibraryFile, TypeError))
			{
				WW_LOG(LogPlugins,
					Warning,
					"Leaving out the plugin {}: its library {} is not there",
					Descriptor->Name,
					FFileHelper::PathToUtf8(LibraryFile));
				LeftOut.insert(Descriptor->Name);
				continue;
			}
			Plugins.push_back(FAvailablePlugin{std::move(*Descriptor), std::move(LibraryFile)});
		}
		std::ranges::sort(
			Plugins, {}, [](const FAvailablePlugin& Plugin) -> const std::string& { return Plugin.Descriptor.Name; });

		LeaveOutUnmetDependencies(Plugins, LeftOut);
		for (std::vector<const FAvailablePlugin*> Unorderable = FindUnorderable(Plugins); !Unorderable.empty();
			 Unorderable = FindUnorderable(Plugins))
		{
			const std::vector<std::string> Circle = FindCircle(Unorderable);
			std::string Description;
			for (const std::string& Name : Circle)
			{
				Description += Name + " -> ";
			}
			Description += Circle.front();
			WW_LOG(LogPlugins,
				Warning,
				"Leaving out the plugins whose dependencies go round in a circle: {}",
				Description);

			std::erase_if(Plugins,
				[&Circle](const FAvailablePlugin& Plugin)
				{ return std::ranges::find(Circle, Plugin.Descriptor.Name) != Circle.end(); });
			LeftOut.insert(Circle.begin(), Circle.end());
			LeaveOutUnmetDependencies(Plugins, LeftOut);
		}
		return Plugins;
	}

	/**
	 * Gives each class whose module is the library of an available plugin the name of that plugin, once, and hides
	 * the classes of the plugins that are not active. A class keeps the name it was given first, also when its
	 * plugin is no longer available, as after another directory was read.
	 */
	void UpdateClasses(FPluginManagerState& State)
	{
		const FObjectSystem& ObjectSystem = FObjectSystem::Get();
		const std::vector<std::filesystem::path>& ModuleFiles = ObjectSystem.GetModuleFiles();

		// A module is compared with each library as a file, which is the same file however its path is spelt.
		std::vector<const FAvailablePlugin*> PluginOfModule(ModuleFiles.size(), nullptr);
		for (std::size_t Index = 0; Index < ModuleFiles.size(); ++Index)
		{
			for (const FAvailablePlugin& Plugin : State.Available)
			{
				std::error_code Error;
				if (std::filesystem::equivalent(ModuleFiles[Index], Plugin.LibraryFile, Error) && !Error)
				{
					PluginOfModule[Index] = &Plugin;
					break;
				}
			}
		}

		for (WClass* const Class : ObjectSystem.GetClasses())
		{
			const int32 ModuleIndex = FObjectSystem::GetModuleIndex(*Class);
			if (Class->GetPluginName().empty() && ModuleIndex >= 0)
			{
				const FAvailablePlugin* const Plugin = PluginOfModule[static_cast<std::size_t>(ModuleIndex)];
				if (Plugin != nullptr)
				{
					FObjectSystem::SetPluginName(*Class, Plugin->Descriptor.Name);
				}
			}
			const bool bIsOfInactivePlugin =
				!Class->GetPluginName().empty() && !std::ranges::binary_search(State.Active, Class->GetPluginName());
			FObjectSystem::SetHidden(*Class, bIsOfInactivePlugin);
		}
		State.UpdatedRegistryRevision = WClass::GetRegistryRevision();
	}

	/**
	 * Returns true if two files have one name as the system tells names apart, which on Windows is not by capitals.
	 * The name of a plugin's library is of ASCII letters and digits, so capitals of other letters need no folding.
	 */
	bool HaveOneFileName(const std::filesystem::path& First, const std::filesystem::path& Second)
	{
#if defined(_WIN32)
		const auto ToSmallLetter = [](wchar_t Character)
		{
			return Character >= L'A' && Character <= L'Z' ? static_cast<wchar_t>(Character - L'A' + L'a') : Character;
		};
		return std::ranges::equal(
			First.filename().native(), Second.filename().native(), {}, ToSmallLetter, ToSmallLetter);
#else
		return First.filename() == Second.filename();
#endif
	}

	/** Returns the file of a module that registered classes and has the name of a plugin's library. */
	std::optional<std::filesystem::path> FindModuleNamedAs(const std::filesystem::path& LibraryFile)
	{
		for (const std::filesystem::path& ModuleFile : FObjectSystem::Get().GetModuleFiles())
		{
			if (HaveOneFileName(ModuleFile, LibraryFile))
			{
				return ModuleFile;
			}
		}
		return std::nullopt;
	}

	/** Makes the plugins of a directory the available ones, with none active. */
	void ReadPlugins(FPluginManagerState& State, const std::filesystem::path& Directory)
	{
		// Libraries are loaded from whole paths only, so the directory is made whole while the working directory is
		// the one it was given in. A separator at its end is no part of it: the libraries are in the directory above.
		std::error_code Error;
		const std::filesystem::path WholeDirectory = std::filesystem::absolute(Directory, Error);
		State.Directory = (Error ? Directory : WholeDirectory).lexically_normal();
		if (!State.Directory.has_filename() && State.Directory.has_relative_path())
		{
			State.Directory = State.Directory.parent_path();
		}
		State.bHasReadDirectory = true;
		State.Available = ReadDirectory(State.Directory);
		State.Active.clear();
		UpdateClasses(State);
	}

	/** Returns the state, with the default directory read if no directory has been read yet. */
	FPluginManagerState& GetReadState()
	{
		FPluginManagerState& State = GetState();
		if (!State.bHasReadDirectory)
		{
			ReadPlugins(State, FPluginManager::GetDefaultDirectory());
		}
		return State;
	}

	/**
	 * Orders available plugins so that each comes after the plugins it depends on that are among them, and
	 * otherwise by name: of the plugins whose dependencies are all ordered, the first by name comes next.
	 */
	std::vector<std::string> OrderByDependencies(const FPluginManagerState& State, const std::set<std::string>& Names)
	{
		std::vector<std::string> Ordered;
		std::set<std::string> Waiting = Names;
		while (!Waiting.empty())
		{
			const auto Ready = std::ranges::find_if(Waiting,
				[&State, &Waiting](const std::string& Name)
				{
					return std::ranges::none_of(FindAvailable(State, Name)->Descriptor.Dependencies,
						[&Waiting](const std::string& Dependency) { return Waiting.contains(Dependency); });
				});
			// The plugins that are available have no circles of dependencies: the directory was read without them.
			WW_CHECK(Ready != Waiting.end());
			Ordered.push_back(*Ready);
			Waiting.erase(Ready);
		}
		return Ordered;
	}

	/**
	 * Finds, in the order in which plugins would be loaded, the first class of one that is not loaded yet whose name
	 * is taken: by a class that is registered, hidden or not, or by a class of a plugin before it that is not loaded
	 * either. The names are those that the descriptors give, so that no library has to be loaded to ask.
	 *
	 * @return The sentence that refuses the plugin, or nothing if no name is taken.
	 */
	std::optional<std::string> FindTakenClassName(
		const FPluginManagerState& State, const std::vector<std::string>& Ordered)
	{
		// The plugin that has each class of the plugins before that are not loaded.
		std::map<std::string, std::string> PluginsOfClasses;
		for (const std::string& Name : Ordered)
		{
			const FAvailablePlugin& Plugin = *FindAvailable(State, Name);
			if (FNativeLibrary::IsLoaded(Plugin.LibraryFile))
			{
				// Its own classes are registered.
				continue;
			}
			for (const std::string& ClassName : Plugin.Descriptor.Classes)
			{
				// The registry and not WClass, which hides the classes of plugins that are not active.
				if (const WClass* const Class = FObjectSystem::Get().FindClass(ClassName))
				{
					const std::filesystem::path ModuleFile = Class->GetModuleFile();
					return std::format("the plugin {} cannot be activated: it has a class {}, and there is a class of "
									   "that name{} already",
						Name,
						ClassName,
						ModuleFile.empty() ? std::string()
										   : std::format(" in {}", FFileHelper::PathToUtf8(ModuleFile.filename())));
				}
				const auto [Other, bIsFree] = PluginsOfClasses.emplace(ClassName, Name);
				if (!bIsFree)
				{
					return std::format("the plugin {} cannot be activated: it has a class {}, and so has the plugin "
									   "{}, which is to be activated with it",
						Name,
						ClassName,
						Other->second);
				}
			}
		}
		return std::nullopt;
	}
}

std::filesystem::path FPluginManager::GetDefaultDirectory()
{
	return FNativeLibrary::GetEngineLibraryPath().parent_path() / "Plugins";
}

std::filesystem::path FPluginManager::GetDirectory()
{
	return GetReadState().Directory;
}

void FPluginManager::SetDirectory(const std::filesystem::path& Directory)
{
	ReadPlugins(GetState(), Directory);
}

std::vector<FPluginDescriptor> FPluginManager::GetAvailable()
{
	std::vector<FPluginDescriptor> Descriptors;
	for (const FAvailablePlugin& Plugin : GetReadState().Available)
	{
		Descriptors.push_back(Plugin.Descriptor);
	}
	return Descriptors;
}

std::vector<std::string> FPluginManager::GetActive()
{
	return GetReadState().Active;
}

bool FPluginManager::IsActive(std::string_view Name)
{
	const std::vector<std::string>& Active = GetReadState().Active;
	return std::ranges::find(Active, Name) != Active.end();
}

bool FPluginManager::IsLoaded(std::string_view Name)
{
	const FAvailablePlugin* const Plugin = FindAvailable(GetReadState(), Name);
	return Plugin != nullptr && FNativeLibrary::IsLoaded(Plugin->LibraryFile);
}

std::string FPluginManager::GetLibraryFileName(std::string_view Name)
{
#if defined(_WIN32)
	return std::format("{}.dll", Name);
#else
	return std::format("lib{}.so", Name);
#endif
}

bool FPluginManager::Activate(const std::vector<std::string>& Names, std::string& OutError)
{
	FPluginManagerState& State = GetReadState();

	// Nothing changes until every name is known to be that of an available plugin with its dependencies.
	const std::set<std::string> Requested(Names.begin(), Names.end());
	for (const std::string& Name : Requested)
	{
		const FAvailablePlugin* const Plugin = FindAvailable(State, Name);
		if (Plugin == nullptr)
		{
			OutError = std::format("no plugin named {} is available", Name);
			return false;
		}
		for (const std::string& Dependency : Plugin->Descriptor.Dependencies)
		{
			if (!Requested.contains(Dependency))
			{
				OutError = std::format(
					"the plugin {} depends on {}, which is not among the plugins to activate", Name, Dependency);
				return false;
			}
		}
		// Another file of the name of a library that is loaded, as the same plugin of another build, would register
		// classes of the names that the loaded one registered. The system knows the loaded file itself also by another
		// path of it, as through a link.
		if (!FNativeLibrary::IsLoaded(Plugin->LibraryFile))
		{
			if (const std::optional<std::filesystem::path> ModuleFile = FindModuleNamedAs(Plugin->LibraryFile))
			{
				OutError = std::format("the plugin {} cannot be activated: its library {} is another file than {}, "
									   "which is loaded already under that name",
					Name,
					FFileHelper::PathToUtf8(Plugin->LibraryFile),
					FFileHelper::PathToUtf8(*ModuleFile));
				return false;
			}
		}
	}

	// A second class of a name would end the process as its library registers it, so the names are asked for before any
	// library is loaded.
	const std::vector<std::string> Ordered = OrderByDependencies(State, Requested);
	if (std::optional<std::string> TakenName = FindTakenClassName(State, Ordered))
	{
		OutError = std::move(*TakenName);
		return false;
	}

	// A library that loads before one that fails stays loaded, and its classes are hidden as WClass next looks for
	// classes, because their plugins are not active.
	for (const std::string& Name : Ordered)
	{
		const FAvailablePlugin& Plugin = *FindAvailable(State, Name);
		if (FNativeLibrary::IsLoaded(Plugin.LibraryFile))
		{
			continue;
		}
		std::string LoadError;
		if (!FNativeLibrary::Load(Plugin.LibraryFile, LoadError))
		{
			OutError = std::format("the plugin {} cannot be activated: {}", Name, LoadError);
			return false;
		}
		WW_LOG(LogPlugins, Log, "Loaded the plugin {} from {}", Name, FFileHelper::PathToUtf8(Plugin.LibraryFile));
	}

	State.Active.assign(Requested.begin(), Requested.end());
	UpdateClasses(State);
	return true;
}

bool FPluginManager::CollectWithDependencies(
	const std::vector<std::string>& Names, std::vector<std::string>& OutNames, std::string& OutError)
{
	const FPluginManagerState& State = GetReadState();

	std::set<std::string> Collected;
	std::vector<std::string> Waiting(Names.begin(), Names.end());
	while (!Waiting.empty())
	{
		const std::string Name = std::move(Waiting.back());
		Waiting.pop_back();
		if (Collected.contains(Name))
		{
			continue;
		}
		const FAvailablePlugin* const Plugin = FindAvailable(State, Name);
		if (Plugin == nullptr)
		{
			OutError = std::format("no plugin named {} is available", Name);
			return false;
		}
		Collected.insert(Name);
		Waiting.insert(Waiting.end(), Plugin->Descriptor.Dependencies.begin(), Plugin->Descriptor.Dependencies.end());
	}

	OutNames = OrderByDependencies(State, Collected);
	return true;
}

std::vector<std::string> FPluginManager::FindDependents(std::string_view Name, const std::vector<std::string>& Among)
{
	const FPluginManagerState& State = GetReadState();

	std::vector<std::string> Dependents;
	for (const std::string& Candidate : Among)
	{
		if (Candidate == Name || FindAvailable(State, Candidate) == nullptr)
		{
			continue;
		}
		std::vector<std::string> WithDependencies;
		std::string Error;
		const bool bIsCollected = CollectWithDependencies({Candidate}, WithDependencies, Error);
		WW_CHECKF(bIsCollected, "An available plugin's dependencies are available: {}", Error);
		if (std::ranges::find(WithDependencies, Name) != WithDependencies.end())
		{
			Dependents.push_back(Candidate);
		}
	}
	std::ranges::sort(Dependents);
	const auto Duplicates = std::ranges::unique(Dependents);
	Dependents.erase(Duplicates.begin(), Duplicates.end());
	return Dependents;
}

void FPluginManager::UpdateNewClasses()
{
	FPluginManagerState& State = GetReadState();
	if (State.UpdatedRegistryRevision != WClass::GetRegistryRevision())
	{
		UpdateClasses(State);
	}
}
