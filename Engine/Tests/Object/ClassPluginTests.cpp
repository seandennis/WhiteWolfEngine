#include "Object/Class.h"

#include "Object/GarbageCollector.h"
#include "Object/Object.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Plugins/PluginManager.h"
#include "Scene/Component.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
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
