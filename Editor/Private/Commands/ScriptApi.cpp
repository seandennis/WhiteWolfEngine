#include "Commands/ScriptApi.h"

#include "Object/Class.h"
#include "Object/Object.h"
#include "Reflection/Function.h"
#include "Reflection/FunctionFlags.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyFlags.h"
#include "Scripting/GameModule.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <utility>

namespace
{
	FJsonValue DescribeFunction(const FFunction& Function)
	{
		FJsonValue Parameters = FJsonValue::MakeArray();
		for (const std::unique_ptr<FProperty>& Parameter : Function.GetParameters())
		{
			FJsonValue Item = FJsonValue::MakeObject();
			Item.SetMember("Name", Parameter->GetName());
			Item.SetMember("Type", Parameter->GetTypeName());
			if (Parameter->HasAnyFlags(EPropertyFlags::OutParameter))
			{
				Item.SetMember("Out", true);
			}
			Parameters.AddElement(std::move(Item));
		}
		const FProperty* const Returned = Function.GetReturnProperty();

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Name", Function.GetName());
		Value.SetMember("Kind", Function.HasAnyFlags(EFunctionFlags::BlueprintPure) ? "Pure" : "Callable");
		Value.SetMember("Category", Function.GetCategory());
		Value.SetMember("Parameters", std::move(Parameters));
		Value.SetMember("Returns", Returned != nullptr ? FJsonValue(Returned->GetTypeName()) : FJsonValue());
		return Value;
	}

	FJsonValue DescribeProperty(const FProperty& Property)
	{
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Name", Property.GetName());
		Value.SetMember("Type", Property.GetTypeName());
		Value.SetMember("Access", Property.HasAnyFlags(EPropertyFlags::BlueprintReadWrite) ? "ReadWrite" : "ReadOnly");
		Value.SetMember("Category", Property.GetCategory());
		return Value;
	}
}

std::vector<const WClass*> FScriptApi::FindClasses(const FGameModule* Module)
{
	// All classes of the engine name its library in one text, by which they are told from those of others (D-138).
	const std::filesystem::path EngineFile = WObject::StaticClass()->GetModuleFile();
	std::vector<const WClass*> Classes;
	for (const WClass* const Class : WClass::GetAllClasses())
	{
		const bool bIsOfTheScripts =
			Module != nullptr && std::ranges::find(Module->GetClasses(), Class) != Module->GetClasses().end();
		if (bIsOfTheScripts || Class->GetModuleFile() == EngineFile)
		{
			Classes.push_back(Class);
		}
	}
	return Classes;
}

FJsonValue FScriptApi::DescribeClass(const WClass& Class)
{
	FJsonValue Functions = FJsonValue::MakeArray();
	for (const std::unique_ptr<FFunction>& Function : Class.GetOwnFunctions())
	{
		if (Function->HasAnyFlags(EFunctionFlags::BlueprintCallable | EFunctionFlags::BlueprintPure))
		{
			Functions.AddElement(DescribeFunction(*Function));
		}
	}
	FJsonValue Properties = FJsonValue::MakeArray();
	for (const std::unique_ptr<FProperty>& Property : Class.GetOwnProperties())
	{
		if (Property->HasAnyFlags(EPropertyFlags::BlueprintReadOnly | EPropertyFlags::BlueprintReadWrite))
		{
			Properties.AddElement(DescribeProperty(*Property));
		}
	}
	const WClass* const Base = Class.GetSuperClass();

	FJsonValue Value = FJsonValue::MakeObject();
	Value.SetMember("Name", Class.GetName());
	Value.SetMember("Base", Base != nullptr ? FJsonValue(Base->GetName()) : FJsonValue());
	Value.SetMember("Abstract", Class.IsAbstract());
	Value.SetMember("Functions", std::move(Functions));
	Value.SetMember("Properties", std::move(Properties));
	return Value;
}
