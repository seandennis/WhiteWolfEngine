#include "Object/Class.h"

#include "Object/Object.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Reflection/PropertyFactory.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

namespace
{
	/** The class that is registered as the base of another, when that one asks for it, as StaticClass does. */
	WClass* GetRevisionBaseClass()
	{
		static WClass* const Class = WClass::RegisterNativeClass(DescribeTestClass("WTestRevisionBase"));
		return Class;
	}
}

TEST_SUITE("WClass::GetRegistryRevision")
{
	TEST_CASE("The revision rises by one with each class that is registered, a base class among them")
	{
		const uint64 Before = WClass::GetRegistryRevision();

		WClass* const Class = WClass::RegisterNativeClass(DescribeTestClass("WTestRevision"));

		CHECK(WClass::GetRegistryRevision() == Before + 1);
		REQUIRE(WClass::FindByName("WTestRevision") == Class);
		// The base class is registered by the registration of the class that derives from it.
		REQUIRE(WClass::FindByName("WTestRevisionBase") == nullptr);
		FNativeClassDescription Derived = DescribeTestClass("WTestRevisionDerived");
		Derived.GetSuperClass = &GetRevisionBaseClass;
		WClass::RegisterNativeClass(Derived);
		CHECK(WClass::GetRegistryRevision() == Before + 3);
	}

	TEST_CASE("The revision is above zero and stays as it is when classes are found or listed and objects collected")
	{
		const FScopedObjectTest ObjectTest;
		const uint64 Before = WClass::GetRegistryRevision();
		CHECK(Before > 0);

		CHECK(WClass::FindByName("WTestObject") == WTestObject::StaticClass());
		CHECK(WClass::FindByName("WNoSuchClass") == nullptr);
		CHECK(WClass::GetRegistryRevision() == Before);
		CHECK_FALSE(WClass::GetAllClasses().empty());
		CHECK(WClass::GetClassesOfPlugin("NoSuchPlugin").empty());
		CHECK(WClass::GetRegistryRevision() == Before);
		NewObject<WTestObject>();
		CollectGarbage();
		CHECK(WClass::GetRegistryRevision() == Before);
	}

	TEST_CASE("The revision stays as it is when a registration fails")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		const uint64 Before = WClass::GetRegistryRevision();

		CHECK_THROWS_AS(WClass::RegisterNativeClass(DescribeTestClass("WTestObject")), FFatalErrorException);
		CHECK(WClass::GetRegistryRevision() == Before);

		// One that fails while its members are registered, after the class object was made.
		FNativeClassDescription Broken = DescribeTestClass("WTestRevisionOfTwoProperties");
		Broken.GetSuperClass = &WTestObject::StaticClass;
		Broken.RegisterMembers = [](WClass& Class)
		{
			// "Other" is already a property of the base class.
			Class.AddProperty(MakeProperty<&WTestObject::Unreflected>("Other"));
		};
		CHECK_THROWS_AS(WClass::RegisterNativeClass(Broken), FFatalErrorException);
		CHECK(WClass::GetRegistryRevision() == Before);
	}
}
