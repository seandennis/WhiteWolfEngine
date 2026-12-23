#include "Ui/PropertyDefaults.h"

#include "Commands/ScenePropertyContext.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Reflection/ObjectProperties.h"
#include "Reflection/Property.h"

#include <utility>

const FJsonValue* FPropertyDefaults::Find(WClass& Class, const FProperty& Property, const WScene& Scene)
{
	// A class that was unregistered is gone with its properties, and what the values are found by may be where the
	// class of the same name is that took its place, or another.
	const uint64 CurrentRevision = WClass::GetRegistryRevision();
	if (RegistryRevision != CurrentRevision)
	{
		ValuesByClass.clear();
		RegistryRevision = CurrentRevision;
	}

	auto Found = ValuesByClass.find(&Class);
	if (Found == ValuesByClass.end())
	{
		FValues Values;
		if (!Class.IsAbstract())
		{
			// The object belongs to nothing: no entity, no scene. It is read here and then is garbage.
			const WObject* const NewlyCreated = NewObject(&Class);
			FScenePropertyContext Context(Scene);
			for (const FProperty* const Saved : FObjectProperties::GetSaved(Class))
			{
				Values.emplace(Saved, Saved->ExportJson(Saved->GetValuePtr(NewlyCreated), Context));
			}
		}
		Found = ValuesByClass.emplace(&Class, std::move(Values)).first;
	}

	const auto Value = Found->second.find(&Property);
	return Value != Found->second.end() ? &Value->second : nullptr;
}
