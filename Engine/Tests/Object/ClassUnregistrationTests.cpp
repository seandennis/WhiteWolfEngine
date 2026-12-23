#include "Object/Class.h"

#include "Json/JsonValue.h"
#include "Object/ClassObjectCount.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Object/WeakObjectPtr.h"
#include "Reflection/Property.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <vector>

namespace
{
	/** The names of the classes whose property was destroyed, in the order in which that happened. */
	std::vector<std::string>& GetDestroyedClassNames()
	{
		static std::vector<std::string> Names;
		return Names;
	}

	/**
	 * A property that writes down the name of its class when it is destroyed, which the class does as it is destroyed
	 * itself. It describes no value.
	 */
	class FTestDestructionNotingProperty final : public FProperty
	{
	public:
		explicit FTestDestructionNotingProperty(const WClass& Class)
			: FProperty("Noted" + Class.GetName(), nullptr)
			, ClassName(Class.GetName())
		{
		}

		~FTestDestructionNotingProperty() override
		{
			GetDestroyedClassNames().push_back(ClassName);
		}

		std::string GetTypeName() const override
		{
			return "nothing";
		}

		FJsonValue ExportJson(const void* /*Value*/, IPropertyJsonContext& /*Context*/) const override
		{
			return FJsonValue();
		}

		bool ImportJson(void* /*Value*/,
			const FJsonValue& /*Json*/,
			IPropertyJsonContext& /*Context*/,
			std::string& OutError) const override
		{
			OutError = "the property has no value";
			return false;
		}

	private:
		std::string ClassName;
	};

	/**
	 * Registers a class by hand whose objects are WTestObjects.
	 *
	 * @param Name The class's name, which no class may have.
	 * @param GetSuperClass The function that returns the base class, which is WTestObject's or derives from it.
	 */
	WClass* RegisterObjectClass(const char* Name, WClass* (*GetSuperClass)() = &WTestObject::StaticClass)
	{
		FNativeClassDescription Description = DescribeTestClass(Name);
		Description.Size = sizeof(WTestObject);
		Description.Alignment = alignof(WTestObject);
		Description.GetSuperClass = GetSuperClass;
		Description.Construct = [](void* Memory) -> WObject*
		{
			return ::new (Memory) WTestObject();
		};
		Description.RegisterMembers = [](WClass& Class)
		{
			Class.AddProperty(std::make_unique<FTestDestructionNotingProperty>(Class));
		};
		return WClass::RegisterNativeClass(Description);
	}

	WClass* FindTestBase()
	{
		return WClass::FindByName("WTestUnregisteredBase");
	}

	WClass* FindTestMiddle()
	{
		return WClass::FindByName("WTestUnregisteredMiddle");
	}

	/** Returns whether WClass::GetAllClasses lists a class of a name. */
	bool IsNameListed(const std::string& Name)
	{
		const std::vector<WClass*> Classes = WClass::GetAllClasses();
		return std::ranges::any_of(Classes, [&Name](const WClass* Class) { return Class->GetName() == Name; });
	}

	/** Unregisters classes, and returns the text of the fatal error that it ended in, or nothing if it did not. */
	std::string FindFatalError(const std::vector<WClass*>& Classes)
	{
		try
		{
			WClass::UnregisterClasses(Classes);
		}
		catch (const FFatalErrorException& Exception)
		{
			return Exception.what();
		}
		return std::string();
	}

	bool Contains(const std::string& Text, const std::string& Part)
	{
		return Text.find(Part) != std::string::npos;
	}
}

TEST_SUITE("WClass::CountObjectsOfClasses")
{
	TEST_CASE("Objects are counted by their own class, destroyed ones until they are freed, and those in the root set")
	{
		const FScopedObjectTest ObjectTest;
		WClass* const Base = RegisterObjectClass("WTestUnregisteredBase");
		WClass* const Derived = RegisterObjectClass("WTestUnregisteredDerived", &FindTestBase);
		WClass* const Empty = RegisterObjectClass("WTestUnregisteredEmpty");
		NewObject(Base);
		WObject* const Rooted = NewObject(Base);
		Rooted->AddToRoot();
		WObject* const Destroyed = NewObject(Base);
		Destroyed->AddToRoot();
		// Destroying an object takes it out of the root set, and leaves it allocated until the next collection.
		Destroyed->Destroy();
		NewObject(Derived);

		// In the order that they are given in, one of them twice.
		const std::vector<WClass*> Classes{Derived, Base, Empty, Base};
		std::vector<FClassObjectCount> Counts = WClass::CountObjectsOfClasses(Classes);

		REQUIRE(Counts.size() == 4);
		CHECK(Counts[0].ObjectCount == 1);
		CHECK(Counts[0].RootedObjectCount == 0);
		CHECK(Counts[1].ObjectCount == 3);
		CHECK(Counts[1].RootedObjectCount == 1);
		CHECK(Counts[2].ObjectCount == 0);
		CHECK(Counts[2].RootedObjectCount == 0);
		CHECK(Counts[3].ObjectCount == 3);
		CHECK(Counts[3].RootedObjectCount == 1);

		CollectGarbage();
		Counts = WClass::CountObjectsOfClasses(Classes);
		CHECK(Counts[0].ObjectCount == 0);
		CHECK(Counts[1].ObjectCount == 1);
		CHECK(Counts[1].RootedObjectCount == 1);
		Rooted->RemoveFromRoot();
		CHECK(WClass::CountObjectsOfClasses(Classes)[1].ObjectCount == 1);
		CHECK(WClass::CountObjectsOfClasses(Classes)[1].RootedObjectCount == 0);

		CollectGarbage();
		CHECK(WClass::CountObjectsOfClasses(Classes)[1].ObjectCount == 0);
		CHECK(WClass::CountObjectsOfClasses({}).empty());
		WClass::UnregisterClasses(std::vector<WClass*>{Base, Derived, Empty});
	}

	TEST_CASE("The class objects are the objects of the class of all classes, each in the root set")
	{
		const std::vector<WClass*> Classes{WClass::StaticClass()};
		const FClassObjectCount Before = WClass::CountObjectsOfClasses(Classes).front();
		CHECK(Before.ObjectCount > 0);

		WClass* const Class = RegisterObjectClass("WTestUnregisteredBase");

		CHECK(WClass::CountObjectsOfClasses(Classes).front().ObjectCount == Before.ObjectCount + 1);
		CHECK(WClass::CountObjectsOfClasses(Classes).front().RootedObjectCount == Before.RootedObjectCount + 1);
		WClass::UnregisterClasses(std::vector<WClass*>{Class});
		CHECK(WClass::CountObjectsOfClasses(Classes).front().ObjectCount == Before.ObjectCount);
		CHECK(WClass::CountObjectsOfClasses(Classes).front().RootedObjectCount == Before.RootedObjectCount);
	}
}

TEST_SUITE("WClass::UnregisterClasses")
{
	TEST_CASE("Classes that are unregistered are found and listed no more, and their names can be registered again")
	{
		const FScopedObjectTest ObjectTest;
		WClass* const Base = RegisterObjectClass("WTestUnregisteredBase");
		WClass* const Derived = RegisterObjectClass("WTestUnregisteredDerived", &FindTestBase);
		WClass* const Kept = RegisterObjectClass("WTestUnregisteredKept");
		const TWeakObjectPtr<WClass> WeakBase = Base;
		REQUIRE(NewObject(Derived)->GetClass() == Derived);
		CollectGarbage();
		REQUIRE(IsNameListed("WTestUnregisteredBase"));
		const int32 ObjectCountBefore = FGarbageCollector::GetObjectCount();
		const uint64 RevisionBefore = WClass::GetRegistryRevision();

		WClass::UnregisterClasses(std::vector<WClass*>{Base, Derived});

		CHECK(WClass::GetRegistryRevision() == RevisionBefore + 2);
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCountBefore - 2);
		CHECK(WeakBase.Get() == nullptr);
		CHECK(WClass::FindByName("WTestUnregisteredBase") == nullptr);
		CHECK(WClass::FindByName("WTestUnregisteredDerived") == nullptr);
		CHECK_FALSE(IsNameListed("WTestUnregisteredBase"));
		CHECK_FALSE(IsNameListed("WTestUnregisteredDerived"));
		CHECK(WClass::FindByName("WTestUnregisteredKept") == Kept);
		CHECK(IsNameListed("WTestUnregisteredKept"));

		// A collection goes through the root set and the table of objects, in which nothing of the classes is left.
		CollectGarbage();
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCountBefore - 2);
		WClass* const Again = RegisterObjectClass("WTestUnregisteredBase");
		CHECK(WClass::FindByName("WTestUnregisteredBase") == Again);
		CHECK(IsNameListed("WTestUnregisteredBase"));
		CHECK(NewObject(Again)->GetClass() == Again);
		CollectGarbage();
		CHECK(IsValid(Again));
		WClass::UnregisterClasses(std::vector<WClass*>{Again, Kept});
		CHECK(WClass::FindByName("WTestUnregisteredKept") == nullptr);
	}

	TEST_CASE("Classes are destroyed derived before base, in whatever order they are given, and each once")
	{
		WClass* const Base = RegisterObjectClass("WTestUnregisteredBase");
		WClass* const Middle = RegisterObjectClass("WTestUnregisteredMiddle", &FindTestBase);
		WClass* const Derived = RegisterObjectClass("WTestUnregisteredDerived", &FindTestMiddle);
		const uint64 RevisionBefore = WClass::GetRegistryRevision();
		GetDestroyedClassNames().clear();

		WClass::UnregisterClasses(std::vector<WClass*>{Middle, Base, Derived, Base});

		CHECK(GetDestroyedClassNames() ==
			std::vector<std::string>{"WTestUnregisteredDerived", "WTestUnregisteredMiddle", "WTestUnregisteredBase"});
		CHECK(WClass::GetRegistryRevision() == RevisionBefore + 3);
	}

	TEST_CASE("A reference that an object has to a class that is unregistered is cleared, and no other")
	{
		const FScopedObjectTest ObjectTest;
		WClass* const Base = RegisterObjectClass("WTestUnregisteredBase");
		WClass* const Derived = RegisterObjectClass("WTestUnregisteredDerived", &FindTestBase);
		WClass* const Kept = RegisterObjectClass("WTestUnregisteredKept");
		WTestDerivedObject* const Single = NewObject<WTestDerivedObject>();
		Single->AddToRoot();
		Single->Extra = Base;
		WTestListObject* const List = NewObject<WTestListObject>();
		List->AddToRoot();
		List->Objects = {Derived, Kept, Base, Single};
		// One that is destroyed and that no collection has freed yet.
		WTestDerivedObject* const Destroyed = NewObject<WTestDerivedObject>();
		Destroyed->Extra = Derived;
		Destroyed->Destroy();

		WClass::UnregisterClasses(std::vector<WClass*>{Base, Derived});

		CHECK(Single->Extra == nullptr);
		REQUIRE(List->Objects.size() == 4);
		CHECK(List->Objects[0] == nullptr);
		CHECK(List->Objects[1] == Kept);
		CHECK(List->Objects[2] == nullptr);
		CHECK(List->Objects[3] == Single);
		CHECK(Destroyed->Extra == nullptr);

		// A collection follows every reference that is left.
		CollectGarbage();
		CHECK(IsValid(Single));
		CHECK(IsValid(List));
		CHECK(IsValid(Kept));
		Single->RemoveFromRoot();
		List->RemoveFromRoot();
		CollectGarbage();
		WClass::UnregisterClasses(std::vector<WClass*>{Kept});
	}

	TEST_CASE("Unregistering no classes changes nothing")
	{
		const uint64 RevisionBefore = WClass::GetRegistryRevision();
		const int32 ObjectCountBefore = FGarbageCollector::GetObjectCount();

		WClass::UnregisterClasses({});

		CHECK(WClass::GetRegistryRevision() == RevisionBefore);
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCountBefore);
	}

	TEST_CASE("What cannot be unregistered is a fatal error that says why, and leaves every class registered")
	{
		const FScopedObjectTest ObjectTest;
		WClass* const Base = RegisterObjectClass("WTestUnregisteredBase");
		WClass* const Derived = RegisterObjectClass("WTestUnregisteredDerived", &FindTestBase);
		WClass* const Other = RegisterObjectClass("WTestUnregisteredOther");
		const FScopedLogCapture Capture;
		const uint64 RevisionBefore = WClass::GetRegistryRevision();
		GetDestroyedClassNames().clear();

		SUBCASE("during a collection, in each of its phases")
		{
			NewObject(Base);
			FGarbageCollector::StartCollection();
			int32 StepCount = 0;
			bool bIsFinished = false;
			while (!bIsFinished)
			{
				++StepCount;
				const std::string Error = FindFatalError({Other});
				if (!Contains(Error, "Classes cannot be unregistered while a collection is in progress"))
				{
					FAIL_CHECK("step ", StepCount, " gave: ", Error);
				}
				bIsFinished = FGarbageCollector::AdvanceCollection(1);
			}
			CHECK(StepCount > 3);
		}

		SUBCASE("a class that is not registered, as one that was unregistered before, and none")
		{
			WClass* const Gone = RegisterObjectClass("WTestUnregisteredGone");
			WClass::UnregisterClasses(std::vector<WClass*>{Gone});
			REQUIRE(WClass::GetRegistryRevision() == RevisionBefore + 2);

			CHECK(Contains(FindFatalError({Other, Gone}), "A class that is not registered cannot be unregistered"));
			CHECK(Contains(FindFatalError({Other, nullptr}), "A class that is not registered cannot be unregistered"));
			CHECK(GetDestroyedClassNames() == std::vector<std::string>{"WTestUnregisteredGone"});
			CHECK(WClass::GetRegistryRevision() == RevisionBefore + 2);
		}

		SUBCASE("a class of which an object lives, in the root set or not, or is destroyed and not freed yet")
		{
			WObject* const Object = NewObject(Base);
			CHECK(Contains(FindFatalError({Other, Derived, Base}),
				"Class WTestUnregisteredBase cannot be unregistered: objects of it exist "
				"(1, 0 of them in the root set)"));
			Object->AddToRoot();
			NewObject(Base);
			CHECK(Contains(FindFatalError({Other, Derived, Base}),
				"Class WTestUnregisteredBase cannot be unregistered: objects of it exist "
				"(2, 1 of them in the root set)"));
			CollectGarbage();
			Object->Destroy();
			CHECK(Contains(FindFatalError({Other, Derived, Base}),
				"Class WTestUnregisteredBase cannot be unregistered: objects of it exist "
				"(1, 0 of them in the root set)"));
		}

		SUBCASE("a class from which one derives that is not unregistered with it")
		{
			CHECK(Contains(FindFatalError({Other, Base}),
				"Class WTestUnregisteredBase cannot be unregistered: WTestUnregisteredDerived derives from it and is "
				"not among the classes to unregister"));
		}

		SUBCASE("the classes that every other class needs")
		{
			CHECK(Contains(FindFatalError({Other, WObject::StaticClass()}), "Class WObject cannot be unregistered: "));
			CHECK(Contains(FindFatalError({Other, WClass::StaticClass()}),
				"Class WClass cannot be unregistered: objects of it exist"));
			CHECK(Contains(FindFatalError(WClass::GetAllClasses()), " cannot be unregistered: objects of it exist"));
		}

		CHECK(WClass::FindByName("WTestUnregisteredBase") == Base);
		CHECK(WClass::FindByName("WTestUnregisteredDerived") == Derived);
		CHECK(WClass::FindByName("WTestUnregisteredOther") == Other);
		CHECK(IsNameListed("WTestUnregisteredOther"));
		// The classes work on, in the root set as before: objects of them are made, and a collection keeps the classes.
		CHECK(NewObject(Derived)->GetClass() == Derived);
		CollectGarbage();
		CHECK(IsValid(Base));
		CHECK(IsValid(Derived));
		CHECK(IsValid(Other));
		WClass::UnregisterClasses(std::vector<WClass*>{Base, Derived, Other});
		CHECK_FALSE(IsNameListed("WTestUnregisteredOther"));
	}
}
