#include "Object/Class.h"

#include "Core/FileHelper.h"
#include "Object/GarbageCollector.h"
#include "Object/Object.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginManager.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace
{
	/** Activates plugins, and fails the test with the manager's reason if it cannot. */
	void ActivatePlugins(const std::vector<std::string>& Names)
	{
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate(Names, Error), Error);
	}

	/** Returns whether WClass::GetAllClasses lists a class. */
	bool IsListed(const WClass* Class)
	{
		const std::vector<WClass*> Classes = WClass::GetAllClasses();
		return std::ranges::find(Classes, Class) != Classes.end();
	}

	/** Returns whether two paths name one file. */
	bool IsSameFile(const std::filesystem::path& First, const std::filesystem::path& Second)
	{
		std::error_code Error;
		return std::filesystem::equivalent(First, Second, Error) && !Error;
	}

	/** Returns the names of classes, in the order of the names. */
	std::vector<std::string> GetSortedNames(const std::vector<WClass*>& Classes)
	{
		std::vector<std::string> Names;
		for (const WClass* const Class : Classes)
		{
			Names.push_back(Class->GetName());
		}
		std::ranges::sort(Names);
		return Names;
	}

	/**
	 * Registers a class of no members by hand, as the code that the header tool writes does for a reflected class. A
	 * class without a function that makes objects of it is abstract, which is all the tests here need.
	 *
	 * @param Name The class's name, which no class may have yet. It lives as long as the program.
	 * @param GetStaticClass The function that returns the class, as StaticClass does, whose address says which module
	 *		  registered the class; or null for a description without one.
	 */
	WClass* RegisterTestClass(const char* Name, WClass* (*GetStaticClass)())
	{
		FNativeClassDescription Description;
		Description.Name = Name;
		Description.Size = sizeof(WObject);
		Description.Alignment = alignof(WObject);
		Description.GetSuperClass = &WObject::StaticClass;
		Description.GetStaticClass = GetStaticClass;
		return WClass::RegisterNativeClass(Description);
	}

	/** The name of a class that is described without its StaticClass. */
	constexpr const char* ClassRegisteredWithoutStaticClass = "WTestClassRegisteredWithoutStaticClass";

	/** The names of the classes that are registered while a collection marks, notifies and purges, in that order. */
	constexpr std::array<const char*, 3> ClassesRegisteredInCollection{
		"WTestClassRegisteredWhileMarking", "WTestClassRegisteredWhileNotifying", "WTestClassRegisteredWhilePurging"};

	/** Returns a class that the test executable registers by hand, as its StaticClass would: its address is there. */
	template <std::size_t Index>
	WClass* FindClassRegisteredInCollection()
	{
		return WClass::FindByName(ClassesRegisteredInCollection[Index]);
	}
}

TEST_SUITE("WClass")
{
	TEST_CASE("The class of each test plugin belongs to that plugin, the dependent's not to the plugin of its base")
	{
		const FScopedTestPlugins Plugins;

		ActivatePlugins({"TestPluginBase", "TestPluginDependent"});

		const WClass* const BaseClass = WClass::FindByName("WTestPluginComponent");
		const WClass* const DependentClass = WClass::FindByName("WTestPluginDependentComponent");
		REQUIRE(BaseClass != nullptr);
		REQUIRE(DependentClass != nullptr);
		CHECK(BaseClass->GetPluginName() == "TestPluginBase");
		CHECK(DependentClass->GetPluginName() == "TestPluginDependent");
		CHECK(DependentClass->GetSuperClass() == BaseClass);
	}

	TEST_CASE("GetClassesOfPlugin gives a plugin's classes in the order they registered, also while it is not active")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({"TestPluginBase", "TestPluginDependent"});
		// While both are active, every class is listed, in the order the classes registered.
		std::vector<WClass*> ListedBase;
		std::vector<WClass*> ListedDependent;
		for (WClass* const Class : WClass::GetAllClasses())
		{
			if (Class->GetPluginName() == "TestPluginBase")
			{
				ListedBase.push_back(Class);
			}
			else if (Class->GetPluginName() == "TestPluginDependent")
			{
				ListedDependent.push_back(Class);
			}
		}

		CHECK(WClass::GetClassesOfPlugin("TestPluginBase") == ListedBase);
		CHECK(WClass::GetClassesOfPlugin("TestPluginDependent") == ListedDependent);
		ActivatePlugins({});
		const std::vector<WClass*> BaseClasses = WClass::GetClassesOfPlugin("TestPluginBase");
		const std::vector<WClass*> DependentClasses = WClass::GetClassesOfPlugin("TestPluginDependent");

		CHECK(BaseClasses == ListedBase);
		CHECK(DependentClasses == ListedDependent);
		CHECK(GetSortedNames(BaseClasses) ==
			std::vector<std::string>{"WTestPluginAbstractBackend", "WTestPluginComponent", "WTestPluginStillBackend"});
		CHECK(GetSortedNames(DependentClasses) ==
			std::vector<std::string>{"WTestPluginDependentBackend", "WTestPluginDependentComponent"});
		// Asking shows nothing: the classes stay hidden.
		CHECK(WClass::FindByName("WTestPluginComponent") == nullptr);
		for (const WClass* const Class : ListedBase)
		{
			CHECK_FALSE(IsListed(Class));
		}
	}

	// Run by itself, by the CTest entry EngineTests.NamesClassesLoadedWithoutTheManager, in a process that has loaded
	// no test plugin's library yet: in a run of all tests, others have loaded them, and a library stays loaded.
	// The case's name is in Engine/CMakeLists.txt, which runs it.
	TEST_CASE("GetClassesOfPlugin names the classes of a plugin's library that was loaded without the manager" *
		doctest::skip())
	{
		const FScopedTestPlugins Plugins;
		REQUIRE_FALSE(FPluginManager::IsLoaded("TestPluginBase"));
		std::string Error;

		// The system loads a plugin's library without the manager, as it loads one that another library links.
		REQUIRE_MESSAGE(FNativeLibrary::Load(FScopedTestPlugins::GetTestPluginDirectory().parent_path() /
								FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("TestPluginBase")),
							Error),
			Error);

		// Asked before anything else looks for a class, it gives the library's classes their plugin first.
		CHECK(GetSortedNames(WClass::GetClassesOfPlugin("TestPluginBase")) ==
			std::vector<std::string>{"WTestPluginAbstractBackend", "WTestPluginComponent", "WTestPluginStillBackend"});
		CHECK(WClass::FindByName("WTestPluginComponent") == nullptr);
	}

	TEST_CASE("GetClassesOfPlugin gives nothing for a plugin whose library is not loaded, a name of none or no name")
	{
		const FScopedTempDirectory Directory;
		// A plugin whose library the system cannot load, as text where the library belongs.
		const std::filesystem::path PluginDirectory = Directory.GetPath() / "Plugins";
		std::string Error;
		REQUIRE_MESSAGE(
			FFileHelper::SaveStringToFile(
				R"({"Format": "WhiteWolfPlugin", "Version": 1, "Name": "Alpha", "PluginVersion": "1.0.0", "Dependencies": []})",
				PluginDirectory / "Alpha.wwplugin",
				Error),
			Error);
		REQUIRE_MESSAGE(
			FFileHelper::SaveStringToFile("This is no library.\n",
				Directory.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Alpha")),
				Error),
			Error);
		const FScopedTestPlugins Plugins(PluginDirectory);
		REQUIRE(FPluginManager::GetAvailable().size() == 1);

		CHECK(WClass::GetClassesOfPlugin("Alpha").empty());
		CHECK_FALSE(FPluginManager::Activate({"Alpha"}, Error));
		CHECK_FALSE(FPluginManager::IsLoaded("Alpha"));
		CHECK(WClass::GetClassesOfPlugin("Alpha").empty());
		CHECK(WClass::GetClassesOfPlugin("NoSuchPlugin").empty());
		CHECK(WClass::GetClassesOfPlugin("").empty());
	}

	TEST_CASE("A class of the engine or of the test executable belongs to no plugin, nor one without its StaticClass")
	{
		const FScopedTestPlugins Plugins;
		const WClass* const WithoutStaticClass = RegisterTestClass(ClassRegisteredWithoutStaticClass, nullptr);

		ActivatePlugins({"TestPluginBase", "TestPluginDependent"});

		CHECK(WObject::StaticClass()->GetPluginName().empty());
		CHECK(WClass::StaticClass()->GetPluginName().empty());
		CHECK(WComponent::StaticClass()->GetPluginName().empty());
		CHECK(WTestObject::StaticClass()->GetPluginName().empty());
		CHECK(WithoutStaticClass->GetPluginName().empty());
		// Of no plugin, a class is never hidden.
		ActivatePlugins({});
		CHECK(WClass::FindByName("WComponent") == WComponent::StaticClass());
		CHECK(WClass::FindByName("WTestObject") == WTestObject::StaticClass());
		CHECK(WClass::FindByName(ClassRegisteredWithoutStaticClass) == WithoutStaticClass);
		CHECK(IsListed(WithoutStaticClass));
		CHECK(IsListed(WTestObject::StaticClass()));
	}

	TEST_CASE("A class names the file of the module that registered it, in one text for all classes of the engine")
	{
		const FScopedTestPlugins Plugins;
		ActivatePlugins({"TestPluginBase"});
		WClass* const WithoutStaticClass = WClass::RegisterNativeClass(DescribeTestClass("WTestClassOfNoModule"));

		// Whoever tells the engine's classes from others by this compares the texts, letter for letter.
		const std::filesystem::path EngineFile = WEntity::StaticClass()->GetModuleFile();
		CHECK(IsSameFile(EngineFile, FNativeLibrary::GetEngineLibraryPath()));
		CHECK(FFileHelper::PathToUtf8(WObject::StaticClass()->GetModuleFile()) == FFileHelper::PathToUtf8(EngineFile));
		CHECK(FFileHelper::PathToUtf8(WClass::StaticClass()->GetModuleFile()) == FFileHelper::PathToUtf8(EngineFile));
		CHECK(IsSameFile(WClass::FindByName("WTestPluginComponent")->GetModuleFile(),
			EngineFile.parent_path() /
				FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("TestPluginBase"))));
		const std::optional<std::filesystem::path> TestProgram =
			FNativeLibrary::FindModuleOfAddress(reinterpret_cast<const void*>(&FindClassRegisteredInCollection<0>));
		REQUIRE(TestProgram.has_value());
		CHECK(FFileHelper::PathToUtf8(WTestObject::StaticClass()->GetModuleFile()) ==
			FFileHelper::PathToUtf8(*TestProgram));
		CHECK(WithoutStaticClass->GetModuleFile().empty());
		WClass::UnregisterClasses(std::vector<WClass*>{WithoutStaticClass});
	}

	TEST_CASE("A class that registers in any phase of a collection is kept, found and listed, and belongs to no plugin")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTestPlugins Plugins;
		// Unreachable objects, so that the collection notifies and purges, one in each step.
		for (int32 Index = 0; Index < 4; ++Index)
		{
			NewObject<WTestObject>();
		}
		const FTestObjectStats& Stats = FTestObjectStats::Get();
		const int32 BeginDestroyCountBefore = Stats.BeginDestroyCount;
		const int32 DestructorCountBefore = Stats.DestructorCount;
		std::array<WClass*, 3> Registered{};

		FGarbageCollector::StartCollection();
		bool bIsFinished = false;
		while (!bIsFinished)
		{
			// Marking until the first object is told that it is destroyed, notifying until the first is destructed,
			// and purging after.
			std::size_t Phase = 0;
			if (Stats.DestructorCount > DestructorCountBefore)
			{
				Phase = 2;
			}
			else if (Stats.BeginDestroyCount > BeginDestroyCountBefore)
			{
				Phase = 1;
			}
			if (Phase == 0 && Registered[0] == nullptr)
			{
				Registered[0] =
					RegisterTestClass(ClassesRegisteredInCollection[0], &FindClassRegisteredInCollection<0>);
			}
			else if (Phase == 1 && Registered[1] == nullptr)
			{
				Registered[1] =
					RegisterTestClass(ClassesRegisteredInCollection[1], &FindClassRegisteredInCollection<1>);
			}
			else if (Phase == 2 && Registered[2] == nullptr)
			{
				Registered[2] =
					RegisterTestClass(ClassesRegisteredInCollection[2], &FindClassRegisteredInCollection<2>);
			}
			bIsFinished = FGarbageCollector::AdvanceCollection(1);
		}
		ActivatePlugins({"TestPluginBase"});
		CollectGarbage();

		CHECK(Stats.DestructorCount - DestructorCountBefore == 4);
		for (std::size_t Index = 0; Index < Registered.size(); ++Index)
		{
			CAPTURE(ClassesRegisteredInCollection[Index]);
			REQUIRE(Registered[Index] != nullptr);
			CHECK(IsValid(Registered[Index]));
			CHECK(WClass::FindByName(ClassesRegisteredInCollection[Index]) == Registered[Index]);
			CHECK(IsListed(Registered[Index]));
			CHECK(Registered[Index]->GetSuperClass() == WObject::StaticClass());
			CHECK(Registered[Index]->GetPluginName().empty());
		}
	}
}
