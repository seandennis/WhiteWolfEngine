#pragma once

#include "CoreMinimal.h"

#include "Object/Class.h"
#include "Object/GarbageCollectorSettings.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Object/WeakObjectPtr.h"

#include <string>
#include <vector>

/** Counts and records what happens to the test objects, so tests can observe the garbage collector. */
struct FTestObjectStats
{
	/** Objects whose constructor has run and whose destructor has not. */
	int32 AliveCount = 0;

	/** Total BeginDestroy calls. */
	int32 BeginDestroyCount = 0;

	/** Total destructor calls. */
	int32 DestructorCount = 0;

	/** Total OnDestroyed calls. */
	int32 OnDestroyedCount = 0;

	/** OnDestroyed calls that found IsValid already false for the object. */
	int32 InvalidInOnDestroyedCount = 0;

	/** BeginDestroy calls that found the object's WeakOther reference still valid. */
	int32 ValidWeakOtherInBeginDestroyCount = 0;

	/** One entry per lifetime event of a named object, in order: "BeginDestroy <Name>" or "Destructor <Name>". */
	std::vector<std::string> Events;

	/** Returns the stats shared by every test object. */
	static FTestObjectStats& Get();
};

/** An object with every kind of reference the collector must follow, and one it must not. */
WCLASS()
class WTestObject : public WObject
{
	WW_DECLARE_CLASS(WTestObject, WObject)

public:
	WTestObject();
	~WTestObject() override;

	/** Reflected: keeps its target alive. */
	WPROPERTY()
	TObjectPtr<WTestObject> Other;

	/** Reflected: keeps every element alive. */
	WPROPERTY()
	std::vector<TObjectPtr<WTestObject>> Children;

	/** Reflected, but weak: does not keep its target alive. */
	WPROPERTY()
	TWeakObjectPtr<WTestObject> WeakOther;

	/** Not reflected: does not keep its target alive. */
	TObjectPtr<WTestObject> Unreflected;

	/** When set, lifetime events of this object are recorded in FTestObjectStats::Events under this name. */
	std::string Name;

protected:
	void OnDestroyed() override;
	void BeginDestroy() override;
};

/** A derived class, to test inheritance of classes and of reference properties. */
WCLASS()
class WTestDerivedObject : public WTestObject
{
	WW_DECLARE_CLASS(WTestDerivedObject, WTestObject)

public:
	/** Reflected, and typed as the base of all objects. */
	WPROPERTY()
	TObjectPtr<WObject> Extra;
};

/** An object with a list of references to objects of any class. */
WCLASS()
class WTestListObject : public WObject
{
	WW_DECLARE_CLASS(WTestListObject, WObject)

public:
	WPROPERTY()
	std::vector<TObjectPtr<WObject>> Objects;
};

/** A class that cannot be instantiated. It is registered by hand, without WCLASS(), which must keep working. */
class WTestAbstractObject : public WObject
{
	WW_DECLARE_CLASS(WTestAbstractObject, WObject)

public:
	virtual void DoSomething() = 0;
};

/** Creates another object in its constructor and keeps it in a reflected property. */
WCLASS()
class WTestOwnerObject : public WObject
{
	WW_DECLARE_CLASS(WTestOwnerObject, WObject)

public:
	WTestOwnerObject();

	WPROPERTY()
	TObjectPtr<WTestObject> Subobject;
};

/** Misbehaves in BeginDestroy in a way chosen by the test. Registered by hand, like WTestAbstractObject. */
class WTestMisbehavingObject : public WObject
{
	WW_DECLARE_CLASS(WTestMisbehavingObject, WObject)

public:
	enum class EBehavior : uint8
	{
		/** Does not call Super::BeginDestroy. */
		SkipSuper,

		/** Calls CollectGarbage from BeginDestroy. */
		CollectGarbage,

		/** Adds itself to the root set from BeginDestroy. */
		AddSelfToRoot,

		/** Creates a new WTestObject from BeginDestroy. */
		CreateObject,
	};

	EBehavior Behavior = EBehavior::SkipSuper;

	/** Calls BeginDestroy directly, which only the collector may do. */
	void CallBeginDestroyDirectly();

protected:
	void BeginDestroy() override;
};

/**
 * Describes a class of no members that derives from WObject, for a test that registers a class by hand with
 * WClass::RegisterNativeClass, as the code that the header tool writes does for a reflected class. It has no function
 * that makes objects of it, so the class is abstract, and none that returns the class, so it comes from no module; a
 * test sets what it needs.
 *
 * @param Name The class's name, which no class may have yet.
 */
FNativeClassDescription DescribeTestClass(const char* Name);

/** Changes the settings of the garbage collector for the duration of a test and restores them afterwards. */
class FScopedCollectorSettings
{
public:
	explicit FScopedCollectorSettings(const FGarbageCollectorSettings& Settings);
	~FScopedCollectorSettings();

	FScopedCollectorSettings(const FScopedCollectorSettings&) = delete;
	FScopedCollectorSettings& operator=(const FScopedCollectorSettings&) = delete;

private:
	FGarbageCollectorSettings Previous;
};

/**
 * Isolates a test that creates objects: resets the stats when created and, when destroyed, collects garbage so that
 * nothing the test created survives into the next test.
 */
class FScopedObjectTest
{
public:
	FScopedObjectTest();
	~FScopedObjectTest();

	FScopedObjectTest(const FScopedObjectTest&) = delete;
	FScopedObjectTest& operator=(const FScopedObjectTest&) = delete;
};
