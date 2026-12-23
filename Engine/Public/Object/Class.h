#pragma once

#include "CoreMinimal.h"

#include "Object/Object.h"
#include "Reflection/Function.h"
#include "Reflection/Property.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

/** Everything the engine needs to know to register a class written in C++. */
struct FNativeClassDescription
{
	/** The class name, including its prefix, for example "WStaticMeshComponent". Must be unique. */
	const char* Name = nullptr;

	/** sizeof and alignof the class. */
	std::size_t Size = 0;
	std::size_t Alignment = 0;

	/** Returns the class of the direct base class. Null only for WObject. */
	WClass* (*GetSuperClass)() = nullptr;

	/**
	 * Constructs an instance in the given memory, which has the size and alignment above, and returns it. Null if
	 * the class cannot be instantiated.
	 */
	WObject* (*Construct)(void* Memory) = nullptr;

	/** Adds the class's reflected members to the class object. May be null. */
	void (*RegisterMembers)(WClass& Class) = nullptr;

	/**
	 * Returns the class itself: the class's own StaticClass function, which WW_IMPLEMENT_CLASS defines in the module
	 * that registers the class, so that its address says which library or program that is (D-116). Null for a class
	 * that is described by hand and comes from no module, which then belongs to no plugin.
	 */
	WClass* (*GetStaticClass)() = nullptr;
};

/**
 * Describes a class of objects at run time: its name, its base class, how to create an instance and its reflected
 * properties. Every WObject class has exactly one WClass, returned by its StaticClass() and by GetClass() on its
 * instances.
 *
 * Class objects are created by registration, never with NewObject.
 */
class ENGINE_API WClass : public WObject
{
public:
	WClass();

	/** Returns the class that describes WClass itself. */
	static WClass* StaticClass();

	/**
	 * Registers a class written in C++ and returns its class object. The base class is registered first if it has
	 * not been yet. Registering two classes with the same name is a fatal error.
	 *
	 * Called by the code that WW_IMPLEMENT_CLASS generates; there is normally no reason to call it directly.
	 */
	static WClass* RegisterNativeClass(const FNativeClassDescription& Description);

	/**
	 * Returns the registered class with the given name, or null if there is none or it is a class of a plugin that
	 * is not active (D-116).
	 */
	static WClass* FindByName(std::string_view ClassName);

	/**
	 * Returns every registered class, of every module that is loaded, in the order they were registered: a class
	 * always comes after its base class. This is how to find the classes that derive from one, such as the
	 * components there are, without naming them. The classes of plugins that are not active are left out (D-116).
	 */
	static std::vector<WClass*> GetAllClasses();

	/**
	 * Returns the classes of a plugin, whether it is active or not, in the order they were registered: a class always
	 * comes after its base class. This is how to say what a plugin has without making it active; FindByName and
	 * GetAllClasses go on leaving out the classes of a plugin that is not active (D-116).
	 *
	 * @param InPluginName The name of the plugin, as GetPluginName has it.
	 * @return The classes, or nothing for a plugin whose library is not loaded and for a name that no plugin has, the
	 * empty name among them.
	 */
	static std::vector<WClass*> GetClassesOfPlugin(std::string_view InPluginName);

	/**
	 * Returns a number that is one higher after each class that is registered, and changes for nothing else. Whoever
	 * keeps something that it worked out from the registered classes keeps the revision with it, and works it out again
	 * once the revision is another (D-138).
	 */
	static uint64 GetRegistryRevision();

	/** Returns the class name, including its prefix. */
	const std::string& GetName() const
	{
		return Name;
	}

	/**
	 * Returns the name of the plugin whose library registered this class, or an empty string for a class of the
	 * engine, of a program or of a library that is no plugin. A class of a plugin that is not active is not found by
	 * name and not listed, and objects of it go on working as before (D-116).
	 *
	 * A class is given its plugin when the plugin manager reads its directory or activates plugins, and before
	 * FindByName, GetAllClasses or GetClassesOfPlugin looks for a class: until then, the class of a library that the
	 * system loaded without the manager has none.
	 */
	const std::string& GetPluginName() const
	{
		return PluginName;
	}

	/** Returns the direct base class, or null for WObject's class. */
	WClass* GetSuperClass() const
	{
		return SuperClass;
	}

	/** Returns true if this class is Other or derives from it. */
	bool IsChildOf(const WClass* Other) const;

	/** Returns true if NewObject cannot create instances of this class. */
	bool IsAbstract() const
	{
		return ConstructFunction == nullptr;
	}

	/**
	 * Adds a reflected property to this class. Only valid while the class is being registered. The name must not
	 * be empty or already used by this class or one of its base classes.
	 */
	void AddProperty(std::unique_ptr<FProperty> Property);

	/** Returns the properties this class declares itself, in declaration order, without inherited ones. */
	const std::vector<std::unique_ptr<FProperty>>& GetOwnProperties() const
	{
		return OwnProperties;
	}

	/** Returns the property with the given name, declared by this class or a base class, or null. */
	const FProperty* FindProperty(std::string_view PropertyName) const;

	/**
	 * Returns every property, inherited ones included, whose value can hold strong object references. This is the
	 * list the garbage collector walks for each instance.
	 */
	const std::vector<const FProperty*>& GetReferenceProperties() const
	{
		return ReferenceProperties;
	}

	/**
	 * Adds a reflected function to this class. Only valid while the class is being registered. The name must not
	 * be empty or already used by a function of this class or one of its base classes.
	 */
	void AddFunction(std::unique_ptr<FFunction> Function);

	/** Returns the functions this class declares itself, in declaration order, without inherited ones. */
	const std::vector<std::unique_ptr<FFunction>>& GetOwnFunctions() const
	{
		return OwnFunctions;
	}

	/** Returns the function with the given name, declared by this class or a base class, or null. */
	const FFunction* FindFunction(std::string_view FunctionName) const;

private:
	friend class FObjectSystem;

	std::string Name;
	WClass* SuperClass = nullptr;
	std::size_t Size = 0;
	std::size_t Alignment = 0;
	WObject* (*ConstructFunction)(void* Memory) = nullptr;
	std::vector<std::unique_ptr<FProperty>> OwnProperties;
	std::vector<const FProperty*> ReferenceProperties;
	std::vector<std::unique_ptr<FFunction>> OwnFunctions;
	bool bIsRegistering = false;

	/**
	 * Where the file of the module that registered the class is in the object system's list of them
	 * (FObjectSystem::GetModuleFiles), or below zero for a class that comes from no module.
	 */
	int32 ModuleIndex = -1;

	/** The plugin whose library is that module, which the plugin manager sets, through the object system. */
	std::string PluginName;

	/** Whether the class is left out of FindByName and GetAllClasses: its plugin is not active. */
	bool bIsHidden = false;
};
