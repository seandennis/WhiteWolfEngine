#include "Object/Class.h"

#include "Object/ObjectSystem.h"
#include "Plugins/PluginManager.h"

#include <utility>
#include <vector>

WClass::WClass() = default;

WClass* WClass::StaticClass()
{
	return FObjectSystem::Get().GetClassClass();
}

WClass* WClass::RegisterNativeClass(const FNativeClassDescription& Description)
{
	return FObjectSystem::Get().RegisterNativeClass(Description);
}

std::vector<FClassObjectCount> WClass::CountObjectsOfClasses(std::span<const WClass* const> Classes)
{
	return FObjectSystem::Get().CountObjectsOfClasses(Classes);
}

void WClass::UnregisterClasses(std::span<WClass* const> Classes)
{
	FObjectSystem::Get().UnregisterClasses(Classes);
}

WClass* WClass::FindByName(std::string_view ClassName)
{
	// A library that the system loaded without the plugin manager may have registered classes of a plugin since.
	FPluginManager::UpdateNewClasses();
	WClass* const Class = FObjectSystem::Get().FindClass(ClassName);
	return Class != nullptr && !Class->bIsHidden ? Class : nullptr;
}

std::vector<WClass*> WClass::GetAllClasses()
{
	FPluginManager::UpdateNewClasses();
	std::vector<WClass*> Classes;
	for (WClass* const Class : FObjectSystem::Get().GetClasses())
	{
		if (!Class->bIsHidden)
		{
			Classes.push_back(Class);
		}
	}
	return Classes;
}

std::vector<WClass*> WClass::GetClassesOfPlugin(std::string_view InPluginName)
{
	// The classes of the engine and of other modules have the empty name, and are no plugin's.
	std::vector<WClass*> Classes;
	if (InPluginName.empty())
	{
		return Classes;
	}

	// A library that the system loaded without the plugin manager may have registered classes of a plugin since.
	FPluginManager::UpdateNewClasses();
	for (WClass* const Class : FObjectSystem::Get().GetClasses())
	{
		if (Class->PluginName == InPluginName)
		{
			Classes.push_back(Class);
		}
	}
	return Classes;
}

uint64 WClass::GetRegistryRevision()
{
	return FObjectSystem::Get().GetRegistryRevision();
}

std::filesystem::path WClass::GetModuleFile() const
{
	return ModuleIndex >= 0 ? FObjectSystem::Get().GetModuleFiles()[static_cast<std::size_t>(ModuleIndex)]
							: std::filesystem::path();
}

bool WClass::IsChildOf(const WClass* Other) const
{
	for (const WClass* Current = this; Current != nullptr; Current = Current->SuperClass)
	{
		if (Current == Other)
		{
			return true;
		}
	}

	return false;
}

void WClass::AddProperty(std::unique_ptr<FProperty> Property)
{
	WW_CHECK(Property != nullptr);
	WW_CHECKF(bIsRegistering,
		"Property '{}' was added to class {} after the class was registered",
		Property->GetName(),
		Name);
	WW_CHECKF(!Property->GetName().empty(), "A property of class {} has no name", Name);
	WW_CHECKF(FindProperty(Property->GetName()) == nullptr,
		"Class {} already has a property named '{}'",
		Name,
		Property->GetName());

	OwnProperties.push_back(std::move(Property));
}

void WClass::AddFunction(std::unique_ptr<FFunction> Function)
{
	WW_CHECK(Function != nullptr);
	WW_CHECKF(bIsRegistering,
		"Function '{}' was added to class {} after the class was registered",
		Function->GetName(),
		Name);
	WW_CHECKF(!Function->GetName().empty(), "A function of class {} has no name", Name);
	WW_CHECKF(FindFunction(Function->GetName()) == nullptr,
		"Class {} already has a function named '{}'",
		Name,
		Function->GetName());
	WW_CHECKF(Function->OwnerClass == nullptr,
		"Function '{}' already belongs to class {}",
		Function->GetName(),
		Function->OwnerClass->GetName());

	Function->OwnerClass = this;
	OwnFunctions.push_back(std::move(Function));
}

const FFunction* WClass::FindFunction(std::string_view FunctionName) const
{
	for (const WClass* Current = this; Current != nullptr; Current = Current->SuperClass)
	{
		for (const std::unique_ptr<FFunction>& Function : Current->OwnFunctions)
		{
			if (Function->GetName() == FunctionName)
			{
				return Function.get();
			}
		}
	}

	return nullptr;
}

const FProperty* WClass::FindProperty(std::string_view PropertyName) const
{
	for (const WClass* Current = this; Current != nullptr; Current = Current->SuperClass)
	{
		for (const std::unique_ptr<FProperty>& Property : Current->OwnProperties)
		{
			if (Property->GetName() == PropertyName)
			{
				return Property.get();
			}
		}
	}

	return nullptr;
}
