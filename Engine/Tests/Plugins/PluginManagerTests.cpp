#include "Plugins/PluginManager.h"

#include "Core/FileHelper.h"
#include "Logging/LogMessage.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginDescriptor.h"
#include "Reflection/Function.h"
#include "Reflection/Property.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "TestSupport/ScopedWorkingDirectory.h"
#include "TestSupport/TestFolderLinks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	constexpr std::string_view BaseName = "TestPluginBase";
	constexpr std::string_view DependentName = "TestPluginDependent";
	constexpr std::string_view BaseClassName = "WTestPluginComponent";
	constexpr std::string_view DependentClassName = "WTestPluginDependentComponent";

	/** Whether a plugin that a test writes has a file where its library belongs. */
	enum class ELibraryFile : uint8
	{
		Written,
		Missing,
	};

	/**
	 * Writes the descriptor of a plugin into a directory of descriptors and, unless told not to, a file of text where
	 * its library belongs, in the directory above, which the manager takes for the library and the system cannot load.
	 *
	 * @param Dependencies The JSON text of the descriptor's "Dependencies".
	 * @param Classes The JSON text of its "Classes", as the build adds them, or nothing for a descriptor without them.
	 */
	void WriteTestPlugin(const std::filesystem::path& Directory,
		std::string_view Name,
		std::string_view Dependencies = "[]",
		ELibraryFile Library = ELibraryFile::Written,
		std::string_view Classes = "")
	{
		const std::string Descriptor = std::format(R"({{"Format": "WhiteWolfPlugin", "Version": 1, "Name": "{}", )"
												   R"("PluginVersion": "1.0.0", "Dependencies": {}{}}})",
			Name,
			Dependencies,
			Classes.empty() ? std::string() : std::format(R"(, "Classes": {})", Classes));
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(
							Descriptor, Directory / FFileHelper::PathFromUtf8(std::format("{}.wwplugin", Name)), Error),
			Error);
		if (Library == ELibraryFile::Written)
		{
			const std::filesystem::path LibraryFile =
				Directory.parent_path() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Name));
			REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("This is no library.\n", LibraryFile, Error), Error);
		}
	}

	/** Returns the names of the available plugins, in the manager's order. */
	std::vector<std::string> GetAvailableNames()
	{
		std::vector<std::string> Names;
		for (const FPluginDescriptor& Descriptor : FPluginManager::GetAvailable())
		{
			Names.push_back(Descriptor.Name);
		}
		return Names;
	}

	/** Returns the texts of the warnings that a capture saw logged to LogPlugins, in order. */
	std::vector<std::string> FindPluginWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogPlugins" && Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/** How the message begins with which the manager says, to LogPlugins, that it loaded the library of a plugin. */
	constexpr std::string_view LoadedWords = "Loaded the plugin ";

	/** Returns how many libraries a capture saw the manager say that it loaded. */
	int32 CountLoggedLoads(const FScopedLogCapture& Capture)
	{
		int32 Count = 0;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogPlugins" && Message.Text.starts_with(LoadedWords))
			{
				++Count;
			}
		}
		return Count;
	}

	/** Returns whether WClass::GetAllClasses lists a class. */
	bool IsListed(const WClass* Class)
	{
		const std::vector<WClass*> Classes = WClass::GetAllClasses();
		return std::ranges::find(Classes, Class) != Classes.end();
	}

	/** Activates plugins, and fails the test with the manager's reason if it cannot. */
	void ActivatePlugins(const std::vector<std::string>& Names)
	{
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate(Names, Error), Error);
	}

	/** Returns the class of a test plugin, which the plugin's library has registered once it was activated. */
	WClass* FindRegisteredClass(std::string_view ClassName)
	{
		WClass* const Class = WClass::FindByName(ClassName);
		REQUIRE_MESSAGE(Class != nullptr, std::format("the class {} is not found", ClassName));
		return Class;
	}

	/**
	 * Writes plugins of every kind of dependency into the directory Plugins of a temporary directory, whose names are
	 * not in the order of their dependencies: Alpha depends on Zulu, which depends on Mike, Bravo depends on Mike,
	 * and Yankee and Mike depend on nothing.
	 */
	std::filesystem::path WriteDependencyTree(const FScopedTempDirectory& Directory)
	{
		const std::filesystem::path Plugins = Directory.GetPath() / "Plugins";
		WriteTestPlugin(Plugins, "Alpha", R"(["Zulu"])");
		WriteTestPlugin(Plugins, "Bravo", R"(["Mike"])");
		WriteTestPlugin(Plugins, "Mike");
		WriteTestPlugin(Plugins, "Yankee");
		WriteTestPlugin(Plugins, "Zulu", R"(["Mike"])");
		return Plugins;
	}
}

TEST_SUITE("FPluginManager")
{
	TEST_CASE("The default directory is Plugins beside the engine's library")
	{
		CHECK(
			FPluginManager::GetDefaultDirectory() == FNativeLibrary::GetEngineLibraryPath().parent_path() / "Plugins");
	}

	TEST_CASE("The test plugins are found in the directory the manager is given, in the order of their names")
	{
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;

		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();

		REQUIRE(Available.size() == 2);
		CHECK(Available[0].Name == BaseName);
		CHECK(Available[0].Version == FVersion{1, 2, 3});
		CHECK(Available[0].Description ==
			"A component class and physics backends, for the tests of the plugin system and of physics.");
		CHECK(Available[0].Dependencies.empty());
		CHECK(Available[1].Name == DependentName);
		CHECK(Available[1].Version == FVersion{0, 4, 0});
		CHECK(Available[1].Dependencies == std::vector<std::string>{std::string(BaseName)});
		CHECK(FPluginManager::GetDirectory() == FScopedTestPlugins::GetTestPluginDirectory());
		CHECK(FPluginManager::GetActive().empty());
		CHECK(FindPluginWarnings(Capture).empty());
	}

	TEST_CASE("A directory that does not exist has no plugins, and nothing is warned about")
	{
		const FScopedTempDirectory Directory;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins(Directory.GetPath() / "Missing" / "Plugins");

		CHECK(FPluginManager::GetAvailable().empty());
		CHECK(FPluginManager::GetActive().empty());
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A descriptor that cannot be read is left out, with a warning that names its file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha");
		std::string Error;
		// A descriptor of the plugin Tyres in a file named after another.
		const std::filesystem::path Misnamed = PluginDirectory / "Wheels.wwplugin";
		REQUIRE(FFileHelper::SaveStringToFile(
			R"({"Format": "WhiteWolfPlugin", "Version": 1, "Name": "Tyres", "PluginVersion": "1.0.0", "Dependencies": []})",
			Misnamed,
			Error));
		const std::filesystem::path Broken = PluginDirectory / "Broken.wwplugin";
		REQUIRE(FFileHelper::SaveStringToFile("{", Broken, Error));
		// A file of another extension is no descriptor, and is not read at all.
		REQUIRE(FFileHelper::SaveStringToFile("{", PluginDirectory / "Notes.txt", Error));
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Alpha"});
		const std::vector<std::string> Warnings = FindPluginWarnings(Capture);
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0].starts_with(std::format(
			"Leaving out a plugin: {}: the descriptor is not valid JSON: ", FFileHelper::PathToUtf8(Broken))));
		CHECK(Warnings[1] ==
			std::format("Leaving out a plugin: {}: the descriptor of the plugin Tyres must be called "
						"Tyres.wwplugin",
				FFileHelper::PathToUtf8(Misnamed)));
	}

	TEST_CASE("A descriptor with a key that is not known is read, with a warning that names its file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		const std::filesystem::path File = PluginDirectory / "Alpha.wwplugin";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfPlugin", "Version": 1, "Name": "Alpha",
			"PluginVersion": "1.0.0", "Dependencies": [], "Homepage": "none"})",
			File,
			Error));
		REQUIRE(FFileHelper::SaveStringToFile(
			"", Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Alpha")), Error));
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Alpha"});
		CHECK(FindPluginWarnings(Capture) ==
			std::vector<std::string>{
				std::format("{}: the descriptor has the unknown key \"Homepage\", which was ignored",
					FFileHelper::PathToUtf8(File))});
	}

	TEST_CASE("A plugin whose library is not there is left out, with a warning")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Missing);
		WriteTestPlugin(PluginDirectory, "Bravo");
		// A directory under the library's name is no library.
		WriteTestPlugin(PluginDirectory, "Charlie", "[]", ELibraryFile::Missing);
		REQUIRE(std::filesystem::create_directory(
			Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Charlie"))));
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Bravo"});
		const auto DescribeMissing = [&Directory](std::string_view Name)
		{
			return std::format("Leaving out the plugin {}: its library {} is not there",
				Name,
				FFileHelper::PathToUtf8(
					Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Name))));
		};
		CHECK(FindPluginWarnings(Capture) ==
			std::vector<std::string>{DescribeMissing("Alpha"), DescribeMissing("Charlie")});
	}

	TEST_CASE("A plugin whose dependency is not available is left out, as is what depends on it, with a warning each")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// Able depends on Mike, which depends on Zulu, which is not there: Able comes before Mike by its name.
		WriteTestPlugin(PluginDirectory, "Able", R"(["Mike"])");
		WriteTestPlugin(PluginDirectory, "Mike", R"(["Zulu"])");
		WriteTestPlugin(PluginDirectory, "Bravo");
		// Charlie depends on Delta, whose library is not there.
		WriteTestPlugin(PluginDirectory, "Charlie", R"(["Bravo", "Delta"])");
		WriteTestPlugin(PluginDirectory, "Delta", "[]", ELibraryFile::Missing);
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Bravo"});
		const std::vector<std::string> Warnings = FindPluginWarnings(Capture);
		REQUIRE(Warnings.size() == 4);
		CHECK(Warnings[0].starts_with("Leaving out the plugin Delta: its library "));
		CHECK(Warnings[1] == "Leaving out the plugin Charlie: it depends on Delta, which is left out");
		CHECK(Warnings[2] == "Leaving out the plugin Mike: it depends on Zulu, which is not available");
		CHECK(Warnings[3] == "Leaving out the plugin Able: it depends on Mike, which is left out");
	}

	TEST_CASE("Plugins whose dependencies go round in a circle are left out, naming the circle")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha", R"(["Charlie"])");
		WriteTestPlugin(PluginDirectory, "Bravo", R"(["Delta"])");
		WriteTestPlugin(PluginDirectory, "Charlie", R"(["Bravo"])");
		WriteTestPlugin(PluginDirectory, "Delta", R"(["Echo", "Charlie"])");
		WriteTestPlugin(PluginDirectory, "Echo");
		WriteTestPlugin(PluginDirectory, "Kilo", R"(["Lima"])");
		WriteTestPlugin(PluginDirectory, "Lima", R"(["Kilo"])");
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Echo"});
		CHECK(FindPluginWarnings(Capture) ==
			std::vector<std::string>{
				"Leaving out the plugins whose dependencies go round in a circle: Bravo -> Delta -> Charlie -> Bravo",
				"Leaving out the plugin Alpha: it depends on Charlie, which is left out",
				"Leaving out the plugins whose dependencies go round in a circle: Kilo -> Lima -> Kilo"});
	}

	TEST_CASE("Plugins in a directory whose path has letters of other languages are read, and named in warnings")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path Root = Directory.GetPath() / FFileHelper::PathFromUtf8("Модули 插件 Modulé");
		const std::filesystem::path PluginDirectory = Root / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha");
		WriteTestPlugin(PluginDirectory, "Bravo", "[]", ELibraryFile::Missing);
		const FScopedLogCapture Capture;

		const FScopedTestPlugins Plugins(PluginDirectory);

		CHECK(GetAvailableNames() == std::vector<std::string>{"Alpha"});
		CHECK(FPluginManager::GetDirectory() == PluginDirectory);
		CHECK(FindPluginWarnings(Capture) ==
			std::vector<std::string>{std::format("Leaving out the plugin Bravo: its library {} is not there",
				FFileHelper::PathToUtf8(
					Root / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Bravo"))))});
	}

	TEST_CASE("Once a plugin is activated, its library is loaded and its component class is found and listed")
	{
		const FScopedTestPlugins Plugins;

		ActivatePlugins({std::string(BaseName)});

		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});
		CHECK(FPluginManager::IsActive(BaseName));
		CHECK_FALSE(FPluginManager::IsActive(DependentName));
		CHECK(FPluginManager::IsLoaded(BaseName));
		const WClass* const Class = FindRegisteredClass(BaseClassName);
		CHECK(Class->GetName() == BaseClassName);
		CHECK(Class->GetPluginName() == BaseName);
		CHECK(Class->IsChildOf(WComponent::StaticClass()));
		CHECK(IsListed(Class));
		CHECK(WClass::FindByName(DependentClassName) == nullptr);
	}

	TEST_CASE("Activating a set that lacks a dependency of one of its plugins fails, naming it, and changes nothing")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const WClass* const BaseClass = FindRegisteredClass(BaseClassName);
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({std::string(DependentName)}, Error));

		CHECK(Error ==
			"the plugin TestPluginDependent depends on TestPluginBase, which is not among the plugins to activate");
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});
		CHECK(WClass::FindByName(BaseClassName) == BaseClass);
		CHECK(WClass::FindByName(DependentClassName) == nullptr);
	}

	TEST_CASE("A set that lacks a dependency is refused for the dependency, not for a library that cannot be loaded")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// Libraries that are files of text, which the system cannot load: had the manager loaded Alpha's before it
		// looked for what Alpha depends on, the set would have been refused for the library, with the system's reason.
		// That no load is even tried is for the next case, which is run by itself.
		WriteTestPlugin(PluginDirectory, "Alpha", R"(["Bravo"])");
		WriteTestPlugin(PluginDirectory, "Bravo");
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(GetAvailableNames() == std::vector<std::string>{"Alpha", "Bravo"});
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha"}, Error));

		CHECK(Error == "the plugin Alpha depends on Bravo, which is not among the plugins to activate");
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK_FALSE(FPluginManager::IsLoaded("Bravo"));
	}

	// Run by itself, by the CTest entry EngineTests.RefusesBeforeItLoads, in a process that has loaded no test plugin's
	// library yet: in a run of all tests, others have loaded them, and a library stays loaded. The case's name is in
	// Engine/CMakeLists.txt, which runs it.
	TEST_CASE("A set that lacks a dependency is refused before libraries that the system can load are loaded" *
		doctest::skip())
	{
		const FScopedTestPlugins Plugins;
		REQUIRE_FALSE(FPluginManager::IsLoaded(BaseName));
		REQUIRE_FALSE(FPluginManager::IsLoaded(DependentName));
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({std::string(DependentName)}, Error));

		CHECK(Error ==
			"the plugin TestPluginDependent depends on TestPluginBase, which is not among the plugins to activate");
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded(DependentName));
		CHECK_FALSE(FPluginManager::IsLoaded(BaseName));
		CHECK(CountLoggedLoads(Capture) == 0);

		// The libraries are ones that the system loads: with the dependency among them, both are, and the manager says
		// so of each, in the words by which the case of a second activation knows a load.
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		CHECK(FPluginManager::IsLoaded(BaseName));
		CHECK(FPluginManager::IsLoaded(DependentName));
		CHECK(CountLoggedLoads(Capture) == 2);
	}

	TEST_CASE("Activating the dependent plugin with its dependency activates both, its class deriving from the base's")
	{
		const FScopedTestPlugins Plugins;

		// In any order: the manager loads what a plugin depends on first.
		ActivatePlugins({std::string(DependentName), std::string(BaseName)});

		CHECK(
			FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName), std::string(DependentName)});
		CHECK(FPluginManager::IsLoaded(BaseName));
		CHECK(FPluginManager::IsLoaded(DependentName));
		const WClass* const BaseClass = FindRegisteredClass(BaseClassName);
		const WClass* const DependentClass = FindRegisteredClass(DependentClassName);
		CHECK(DependentClass->GetSuperClass() == BaseClass);
		CHECK(DependentClass->IsChildOf(BaseClass));
		CHECK(IsListed(BaseClass));
		CHECK(IsListed(DependentClass));
	}

	TEST_CASE("The built descriptors of the test plugins name the classes that their libraries register")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
		REQUIRE(Available.size() == 2);

		for (const FPluginDescriptor& Descriptor : Available)
		{
			CAPTURE(Descriptor.Name);
			// Sorted, because the classes need not register in the order in which the build names them.
			std::vector<std::string> Named = Descriptor.Classes;
			std::ranges::sort(Named);
			std::vector<std::string> Registered;
			for (const WClass* const Class : WClass::GetClassesOfPlugin(Descriptor.Name))
			{
				Registered.push_back(Class->GetName());
			}
			std::ranges::sort(Registered);
			CHECK_FALSE(Named.empty());
			CHECK(Named == Registered);
		}
	}

	TEST_CASE("Deactivating a plugin hides its classes, while objects of them go on working and casting")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		WClass* const BaseClass = FindRegisteredClass(BaseClassName);
		WClass* const DependentClass = FindRegisteredClass(DependentClassName);
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Car");
		WComponent* const Component = Entity->AddComponent(DependentClass);
		REQUIRE(Component != nullptr);

		ActivatePlugins({std::string(BaseName)});

		CHECK(WClass::FindByName(DependentClassName) == nullptr);
		CHECK_FALSE(IsListed(DependentClass));
		CHECK(WClass::FindByName(BaseClassName) == BaseClass);
		CHECK(DependentClass->GetPluginName() == DependentName);

		ActivatePlugins({});

		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		CHECK(WClass::FindByName(DependentClassName) == nullptr);
		CHECK_FALSE(IsListed(BaseClass));
		CHECK_FALSE(IsListed(DependentClass));
		CHECK(FPluginManager::IsLoaded(BaseName));
		CHECK(FPluginManager::IsLoaded(DependentName));

		// The object keeps its class, is kept alive by its entity through a collection, and its reflected members work.
		CollectGarbage();
		REQUIRE(IsValid(Component));
		CHECK(Component->GetClass() == DependentClass);
		CHECK(Component->IsA(BaseClass));
		CHECK(Cast<WComponent>(static_cast<WObject*>(Component)) == Component);
		CHECK(Component->GetOwner() == Entity);
		const FProperty* const CountProperty = DependentClass->FindProperty("Count");
		REQUIRE(CountProperty != nullptr);
		int32 Amount = 5;
		int32 NewCount = 0;
		const std::array<void*, 1> Arguments{&Amount};
		const FFunction* const AddToCount = DependentClass->FindFunction("AddToCount");
		REQUIRE(AddToCount != nullptr);
		AddToCount->Invoke(Component, Arguments, &NewCount);
		CHECK(NewCount == 5);
		CHECK(*static_cast<const int32*>(CountProperty->GetValuePtr(Component)) == 5);
		float ScaledCount = 0.0f;
		const FFunction* const GetScaledCount = DependentClass->FindFunction("GetScaledCount");
		REQUIRE(GetScaledCount != nullptr);
		GetScaledCount->Invoke(Component, {}, &ScaledCount);
		CHECK(ScaledCount == 10.0f);
	}

	TEST_CASE("Activating a plugin again finds the same class: its library is loaded once")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const WClass* const FirstClass = FindRegisteredClass(BaseClassName);
		ActivatePlugins({});
		// The manager says each library that it loads, as the case that is run by itself counts: activating a plugin
		// whose library is loaded says none.
		const FScopedLogCapture Capture;

		ActivatePlugins({std::string(BaseName)});

		CHECK(CountLoggedLoads(Capture) == 0);
		CHECK(WClass::FindByName(BaseClassName) == FirstClass);
		const std::vector<WClass*> Classes = WClass::GetAllClasses();
		CHECK(
			std::ranges::count_if(Classes, [](const WClass* Class) { return Class->GetName() == BaseClassName; }) == 1);
	}

	TEST_CASE("Reading another directory makes no plugin active, and the classes of those that were keep their plugin")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const WClass* const Class = FindRegisteredClass(BaseClassName);
		const FScopedTempDirectory Directory;

		FPluginManager::SetDirectory(Directory.GetPath());

		CHECK(FPluginManager::GetActive().empty());
		CHECK(FPluginManager::GetAvailable().empty());
		CHECK_FALSE(FPluginManager::IsLoaded(BaseName));
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		CHECK(Class->GetPluginName() == BaseName);
	}

	TEST_CASE("A relative directory is taken from the working directory, and a separator at its end is left off")
	{
		const std::filesystem::path TestPlugins = FScopedTestPlugins::GetTestPluginDirectory();
		const FScopedWorkingDirectory WorkingDirectory(TestPlugins.parent_path());
		std::filesystem::path Given;
		SUBCASE("Relative")
		{
			Given = "TestPlugins";
		}
		SUBCASE("Relative with a separator at its end")
		{
			Given = "TestPlugins/";
		}
		SUBCASE("Relative through the directory itself and the one above")
		{
			Given = "./TestPlugins/../TestPlugins/.";
		}
		SUBCASE("Whole with a separator at its end")
		{
			Given = TestPlugins / "";
		}
		CAPTURE(Given);

		const FScopedTestPlugins Plugins(Given);

		// The libraries are found in the directory above, beside the binaries.
		CHECK(FPluginManager::GetDirectory() == TestPlugins);
		CHECK(GetAvailableNames() == std::vector<std::string>{std::string(BaseName), std::string(DependentName)});
	}

	TEST_CASE("Activating a plugin whose library the system cannot load fails with the system's reason")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// Not the name of a test plugin, whose library may be loaded: another file of its name would be refused.
		WriteTestPlugin(PluginDirectory, "Unloadable");
		WriteTestPlugin(PluginDirectory, "NeedsUnloadable", R"(["Unloadable"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(GetAvailableNames() == std::vector<std::string>{"NeedsUnloadable", "Unloadable"});
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"NeedsUnloadable", "Unloadable"}, Error));

		// What the system says is the system's: only the beginning of the sentence is the engine's.
		const std::string Library = FFileHelper::PathToUtf8(
			Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Unloadable")));
		const std::string Beginning =
			std::format("the plugin Unloadable cannot be activated: cannot load the library '{}': ", Library);
		CHECK(Error.starts_with(Beginning));
		CHECK(Error.size() > Beginning.size());
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Unloadable"));
		CHECK_FALSE(FPluginManager::IsLoaded("NeedsUnloadable"));
	}

	TEST_CASE("A plugin whose library is named as a loaded library of another file is refused before anything loads")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// As the same plugin of another build, whose classes would have the names of those that are registered.
		std::string Name;
		SUBCASE("Named as the loaded library")
		{
			Name = BaseName;
		}
#if defined(_WIN32)
		SUBCASE("Named in other capitals, which Windows does not tell apart")
		{
			Name = "testpluginbase";
		}
#endif
		CAPTURE(Name);
		// Its class is of the name of one that is registered, as that of the same plugin is: what is said is that its
		// library is named as a loaded one, and not that a name is taken.
		WriteTestPlugin(PluginDirectory, Name, "[]", ELibraryFile::Written, R"(["WTestPluginComponent"])");
		// Alpha is loaded first, and its library is a file that the system cannot load.
		WriteTestPlugin(PluginDirectory, "Alpha");
		FPluginManager::SetDirectory(PluginDirectory);
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha", Name}, Error));

		const std::filesystem::path Loaded = FScopedTestPlugins::GetTestPluginDirectory().parent_path() /
			FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(BaseName));
		CHECK(Error ==
			std::format("the plugin {} cannot be activated: its library {} is another file than {}, which is loaded "
						"already under that name",
				Name,
				FFileHelper::PathToUtf8(
					Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Name))),
				FFileHelper::PathToUtf8(Loaded)));
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded(Name));
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
	}

	TEST_CASE("A plugin with a class of the name of one of the engine's is refused before anything is loaded")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// Alpha would be loaded first, and its library is a file that the system cannot load. Bravo is between two
		// others and names the class between two others: a check that asked for the last plugin or name alone would let
		// it pass.
		WriteTestPlugin(PluginDirectory, "Alpha");
		WriteTestPlugin(
			PluginDirectory, "Bravo", "[]", ELibraryFile::Written, R"(["WBravoOwn", "WComponent", "WBravoOther"])");
		WriteTestPlugin(PluginDirectory, "Charlie", "[]", ELibraryFile::Written, R"(["WCharlieOwn"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(GetAvailableNames() == std::vector<std::string>{"Alpha", "Bravo", "Charlie"});
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha", "Bravo", "Charlie"}, Error));

		CHECK(Error ==
			std::format("the plugin Bravo cannot be activated: it has a class WComponent, and there is a class of that "
						"name in {} already",
				FPluginManager::GetLibraryFileName("WhiteWolfEngine")));
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK_FALSE(FPluginManager::IsLoaded("Bravo"));
		CHECK_FALSE(FPluginManager::IsLoaded("Charlie"));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	TEST_CASE("A plugin with a class of the name of a hidden one is refused")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Written, R"(["WTestPluginComponent"])");
		FPluginManager::SetDirectory(PluginDirectory);
		REQUIRE(WClass::FindByName(BaseClassName) == nullptr);
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha"}, Error));

		CHECK(Error ==
			std::format(
				"the plugin Alpha cannot be activated: it has a class WTestPluginComponent, and there is a class "
				"of that name in {} already",
				FPluginManager::GetLibraryFileName(BaseName)));
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	TEST_CASE(
		"A plugin with a class of the name of one that no module registered is refused without the name of a file")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Written, R"(["WTestTakenByHand"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		// No code returns the class, so it comes from no module.
		const std::vector<WClass*> Described = {WClass::RegisterNativeClass(DescribeTestClass("WTestTakenByHand"))};
		const FScopedLogCapture Capture;
		std::string Error;

		const bool bIsActivated = FPluginManager::Activate({"Alpha"}, Error);
		WClass::UnregisterClasses(Described);

		CHECK_FALSE(bIsActivated);
		CHECK(Error ==
			"the plugin Alpha cannot be activated: it has a class WTestTakenByHand, and there is a class of that name "
			"already");
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	TEST_CASE("Of two plugins that are activated together with one class name the one that is loaded later is refused")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// The plugin that would be loaded first, the one after it, and what is said of the two together, or how it
		// begins where the system says the rest.
		std::string First;
		std::string Second;
		std::string Expected;
		bool bIsWholeSentence = true;
		SUBCASE("In the order of their names, where neither depends on the other")
		{
			First = "Alpha";
			Second = "Bravo";
			WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Written, R"(["WTestShared"])");
			WriteTestPlugin(PluginDirectory, "Bravo", "[]", ELibraryFile::Written, R"(["WTestShared"])");
			Expected = "the plugin Bravo cannot be activated: it has a class WTestShared, and so has the plugin Alpha, "
					   "which is to be activated with it";
		}
		SUBCASE("In the order of their dependencies, where the first by name depends on the other")
		{
			First = "Zulu";
			Second = "Alpha";
			WriteTestPlugin(PluginDirectory, "Alpha", R"(["Zulu"])", ELibraryFile::Written, R"(["WTestShared"])");
			WriteTestPlugin(PluginDirectory, "Zulu", "[]", ELibraryFile::Written, R"(["WTestShared"])");
			Expected = "the plugin Alpha cannot be activated: it has a class WTestShared, and so has the plugin Zulu, "
					   "which is to be activated with it";
		}
		SUBCASE("Not where the names differ in capitals, which are two names")
		{
			First = "Alpha";
			Second = "Bravo";
			WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Written, R"(["WTestShared"])");
			WriteTestPlugin(PluginDirectory, "Bravo", "[]", ELibraryFile::Written, R"(["WTESTSHARED"])");
			Expected = "the plugin Alpha cannot be activated: cannot load the library '";
			bIsWholeSentence = false;
		}
		CAPTURE(First);
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(GetAvailableNames().size() == 2);
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({First, Second}, Error));
		INFO("Error: ", Error);
		if (bIsWholeSentence)
		{
			CHECK(Error == Expected);
		}
		else
		{
			CHECK(Error.starts_with(Expected));
		}

		// By itself the one that is loaded first takes the name of no class: what is wrong is its library alone.
		CHECK_FALSE(FPluginManager::Activate({First}, Error));
		CHECK(Error.starts_with(std::format("the plugin {} cannot be activated: cannot load the library '", First)));
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded(First));
		CHECK_FALSE(FPluginManager::IsLoaded(Second));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	TEST_CASE("Of five plugins that are activated together the fourth is refused for a class that the second has too")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		// The two that share the class have a plugin between them, one before both and one after both, and each names
		// it between two others: a check that held only the last plugin of a call against the others, that held a
		// plugin against the first or the one before it alone, or that kept the first or the last name of each alone,
		// would let Delta pass.
		WriteTestPlugin(PluginDirectory, "Alpha", "[]", ELibraryFile::Written, R"(["WAlphaOwn"])");
		WriteTestPlugin(
			PluginDirectory, "Bravo", "[]", ELibraryFile::Written, R"(["WBravoOwn", "WTestShared", "WBravoOther"])");
		WriteTestPlugin(PluginDirectory, "Charlie", "[]", ELibraryFile::Written, R"(["WCharlieOwn"])");
		WriteTestPlugin(
			PluginDirectory, "Delta", "[]", ELibraryFile::Written, R"(["WDeltaOwn", "WTestShared", "WDeltaOther"])");
		WriteTestPlugin(PluginDirectory, "Echo", "[]", ELibraryFile::Written, R"(["WEchoOwn"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(GetAvailableNames() == std::vector<std::string>{"Alpha", "Bravo", "Charlie", "Delta", "Echo"});
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha", "Bravo", "Charlie", "Delta", "Echo"}, Error));

		CHECK(Error ==
			"the plugin Delta cannot be activated: it has a class WTestShared, and so has the plugin Bravo, which is "
			"to be activated with it");
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK_FALSE(FPluginManager::IsLoaded("Bravo"));
		CHECK_FALSE(FPluginManager::IsLoaded("Charlie"));
		CHECK_FALSE(FPluginManager::IsLoaded("Delta"));
		CHECK_FALSE(FPluginManager::IsLoaded("Echo"));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	TEST_CASE("What a plugin depends on is asked for before the names of its classes")
	{
		const FScopedTempDirectory Directory;
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		WriteTestPlugin(PluginDirectory, "Alpha", R"(["Bravo"])", ELibraryFile::Written, R"(["WComponent"])");
		WriteTestPlugin(PluginDirectory, "Bravo");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({"Alpha"}, Error));

		CHECK(Error == "the plugin Alpha depends on Bravo, which is not among the plugins to activate");
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK_FALSE(FPluginManager::IsLoaded("Bravo"));
		CHECK(CountLoggedLoads(Capture) == 0);
	}

	// Run by itself, by the CTest entry EngineTests.RefusesATakenClassNameBeforeItLoads, in a process that has not
	// loaded the library of TestPluginDependent yet: in a run of all tests, others have loaded it, and a library stays
	// loaded. The case's name is in Engine/CMakeLists.txt, which runs it.
	TEST_CASE("The active plugins stay where a plugin whose library can be loaded is refused for the name of a class" *
		doctest::skip())
	{
		const FScopedTestPlugins Plugins;
		REQUIRE_FALSE(FPluginManager::IsLoaded(DependentName));
		ActivatePlugins({std::string(BaseName)});
		const FScopedLogCapture Capture;
		const std::vector<WClass*> Described = {
			WClass::RegisterNativeClass(DescribeTestClass("WTestPluginDependentComponent"))};
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({std::string(BaseName), std::string(DependentName)}, Error));

		CHECK(Error ==
			"the plugin TestPluginDependent cannot be activated: it has a class WTestPluginDependentComponent, and "
			"there is a class of that name already");
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});
		CHECK(WClass::FindByName(BaseClassName) != nullptr);
		CHECK_FALSE(FPluginManager::IsLoaded(DependentName));
		CHECK(CountLoggedLoads(Capture) == 0);

		// What is loaded already has its own classes registered, which are not in its way.
		CHECK(FPluginManager::Activate({std::string(BaseName)}, Error));
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});

		// The library is one that the system loads: once the name is free, both plugins are active.
		WClass::UnregisterClasses(Described);
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		CHECK(
			FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName), std::string(DependentName)});
		CHECK(FPluginManager::IsLoaded(DependentName));
		CHECK(CountLoggedLoads(Capture) == 1);
	}

	TEST_CASE("A plugin's library that is loaded is not loaded again from another path of it, as through a link")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const WClass* const Class = FindRegisteredClass(BaseClassName);
		const FScopedTempDirectory Directory;
		// A junction on Windows, which every user may make, to the directory of the binaries.
		const std::filesystem::path Link = Directory.GetPath() / "Binaries";
		REQUIRE(MakeTestFolderLink(Link, FScopedTestPlugins::GetTestPluginDirectory().parent_path()));
		FPluginManager::SetDirectory(Link / "TestPlugins");
		REQUIRE(GetAvailableNames() == std::vector<std::string>{std::string(BaseName), std::string(DependentName)});

		CHECK(FPluginManager::IsLoaded(BaseName));
		ActivatePlugins({std::string(BaseName)});

		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});
		CHECK(WClass::FindByName(BaseClassName) == Class);
		CHECK(Class->GetPluginName() == BaseName);
	}

	// Run by itself, by the CTest entry EngineTests.HidesClassesLoadedWithoutTheManager, in a process that has loaded
	// no test plugin's library yet: in a run of all tests, others have loaded them, and a library stays loaded.
	// The case's name is in Engine/CMakeLists.txt, which runs it.
	TEST_CASE("The classes of a plugin's library loaded without the manager are hidden once classes are looked for" *
		doctest::skip())
	{
		const FScopedTestPlugins Plugins;
		REQUIRE_FALSE(FPluginManager::IsLoaded(BaseName));
		REQUIRE_FALSE(FPluginManager::IsLoaded(DependentName));
		// Through a link to the directory of the binaries, another path of the libraries than the manager's.
		const FScopedTempDirectory Directory;
		const std::filesystem::path Link = Directory.GetPath() / "Binaries";
		REQUIRE(MakeTestFolderLink(Link, FScopedTestPlugins::GetTestPluginDirectory().parent_path()));
		std::string Error;

		// The system loads a plugin's library without the manager, as it loads one that another library links.
		REQUIRE_MESSAGE(
			FNativeLibrary::Load(Link / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(BaseName)), Error),
			Error);
		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		REQUIRE_MESSAGE(FNativeLibrary::Load(
							Link / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(DependentName)), Error),
			Error);
		const std::vector<WClass*> Classes = WClass::GetAllClasses();
		CHECK(
			std::ranges::none_of(Classes, [](const WClass* Class) { return Class->GetName() == DependentClassName; }));

		// The libraries registered the classes as they loaded: activating the plugins loads nothing, and shows them.
		const FScopedLogCapture Capture;
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});

		CHECK(std::ranges::none_of(
			Capture.GetMessages(), [](const FLogMessage& Message) { return Message.Category == "LogPlugins"; }));
		CHECK(FindRegisteredClass(BaseClassName)->GetPluginName() == BaseName);
		CHECK(FindRegisteredClass(DependentClassName)->GetPluginName() == DependentName);
	}

	// Run by itself, by the CTest entry EngineTests.HidesClassesThatTakeThePlaceOfOthers, in a process that has not
	// loaded the library of TestPluginBase yet: a class that was hidden once stays so, whether or not the manager
	// notices that the library was loaded. The case's name is in Engine/CMakeLists.txt, which runs it.
	TEST_CASE("The classes of a plugin's library are hidden also where as many others were unregistered before" *
		doctest::skip())
	{
		const FScopedTestPlugins Plugins;
		REQUIRE_FALSE(FPluginManager::IsLoaded(BaseName));
		const std::vector<WClass*> Others{WClass::RegisterNativeClass(DescribeTestClass("WTestFirstOfThree")),
			WClass::RegisterNativeClass(DescribeTestClass("WTestSecondOfThree")),
			WClass::RegisterNativeClass(DescribeTestClass("WTestThirdOfThree"))};
		// The manager looks at the classes, and notes that it has.
		REQUIRE(WClass::FindByName("WTestThirdOfThree") == Others[2]);
		const std::size_t ClassCount = WClass::GetAllClasses().size();

		// As many classes come as went, so that their number is what it was when the manager looked.
		WClass::UnregisterClasses(Others);
		std::string Error;
		REQUIRE_MESSAGE(FNativeLibrary::Load(FScopedTestPlugins::GetTestPluginDirectory().parent_path() /
								FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(BaseName)),
							Error),
			Error);

		CHECK(WClass::FindByName(BaseClassName) == nullptr);
		CHECK(WClass::GetAllClasses().size() == ClassCount - Others.size());
		CHECK(WClass::GetClassesOfPlugin(BaseName).size() == Others.size());
	}

	TEST_CASE("Activating a name that no plugin has fails and leaves the active plugins as they were")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		std::string Error;

		CHECK_FALSE(FPluginManager::Activate({std::string(BaseName), "NoSuchPlugin"}, Error));

		CHECK(Error == "no plugin named NoSuchPlugin is available");
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{std::string(BaseName)});
		CHECK_FALSE(FPluginManager::IsLoaded("NoSuchPlugin"));
		CHECK_FALSE(FPluginManager::IsActive("NoSuchPlugin"));
	}

	TEST_CASE("Plugins can be activated and deactivated in the middle of a collection, and their classes survive it")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTestPlugins Plugins;
		// Something for the collection to find unreachable, so that it goes through all of its phases.
		for (int32 Index = 0; Index < 4; ++Index)
		{
			NewObject<WTestObject>();
		}
		FGarbageCollector::StartCollection();
		REQUIRE_FALSE(FGarbageCollector::AdvanceCollection(1));

		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		REQUIRE(FGarbageCollector::IsCollectionInProgress());
		ActivatePlugins({std::string(BaseName)});
		while (!FGarbageCollector::AdvanceCollection(1))
		{
		}

		WClass* const BaseClass = FindRegisteredClass(BaseClassName);
		CHECK(IsValid(BaseClass));
		CHECK(WClass::FindByName(DependentClassName) == nullptr);
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		WClass* const DependentClass = FindRegisteredClass(DependentClassName);
		CollectGarbage();
		CHECK(IsValid(BaseClass));
		CHECK(IsValid(DependentClass));
		CHECK(WClass::FindByName(BaseClassName) == BaseClass);
		CHECK(DependentClass->GetSuperClass() == BaseClass);
	}

	TEST_CASE("CollectWithDependencies gives the plugins with their dependencies, each after what it depends on")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins(WriteDependencyTree(Directory));
		std::vector<std::string> Names;
		std::string Error;

		REQUIRE(FPluginManager::CollectWithDependencies({"Alpha"}, Names, Error));
		CHECK(Names == std::vector<std::string>{"Mike", "Zulu", "Alpha"});

		// Of the plugins whose dependencies are given, the first by its name comes next.
		REQUIRE(FPluginManager::CollectWithDependencies({"Alpha", "Bravo"}, Names, Error));
		CHECK(Names == std::vector<std::string>{"Mike", "Bravo", "Zulu", "Alpha"});
		REQUIRE(FPluginManager::CollectWithDependencies({"Yankee", "Alpha", "Alpha"}, Names, Error));
		CHECK(Names == std::vector<std::string>{"Mike", "Yankee", "Zulu", "Alpha"});
		REQUIRE(FPluginManager::CollectWithDependencies({}, Names, Error));
		CHECK(Names.empty());

		Names = {"Kept"};
		CHECK_FALSE(FPluginManager::CollectWithDependencies({"Bravo", "Nobody"}, Names, Error));
		CHECK(Error == "no plugin named Nobody is available");
		CHECK(Names == std::vector<std::string>{"Kept"});
	}

	TEST_CASE("CollectWithDependencies gives the dependent test plugin after the plugin it depends on")
	{
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Names;
		std::string Error;

		REQUIRE(FPluginManager::CollectWithDependencies({std::string(DependentName)}, Names, Error));

		CHECK(Names == std::vector<std::string>{std::string(BaseName), std::string(DependentName)});
	}

	TEST_CASE("FindDependents names, among a list, the plugins that depend on a plugin directly or through others")
	{
		const FScopedTempDirectory Directory;
		const FScopedTestPlugins Plugins(WriteDependencyTree(Directory));
		const std::vector<std::string> All{"Zulu", "Yankee", "Mike", "Bravo", "Alpha", "Nobody"};

		CHECK(FPluginManager::FindDependents("Mike", All) == std::vector<std::string>{"Alpha", "Bravo", "Zulu"});
		CHECK(FPluginManager::FindDependents("Mike", {"Alpha", "Yankee"}) == std::vector<std::string>{"Alpha"});
		CHECK(FPluginManager::FindDependents("Zulu", All) == std::vector<std::string>{"Alpha"});
		CHECK(FPluginManager::FindDependents("Alpha", All).empty());
		CHECK(FPluginManager::FindDependents("Yankee", All).empty());
		CHECK(FPluginManager::FindDependents("Nobody", All).empty());
	}

	TEST_CASE("The library of a plugin is named as the system names libraries")
	{
#if defined(_WIN32)
		CHECK(FPluginManager::GetLibraryFileName("ChronoPhysics") == "ChronoPhysics.dll");
#else
		CHECK(FPluginManager::GetLibraryFileName("ChronoPhysics") == "libChronoPhysics.so");
#endif
		CHECK(FNativeLibrary::GetEngineLibraryPath().filename() ==
			FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("WhiteWolfEngine")));
	}
}
