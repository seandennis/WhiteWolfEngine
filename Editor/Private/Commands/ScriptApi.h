#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"

#include <vector>

class FGameModule;
class WClass;

/**
 * What a C++ script can use of the engine, as Script.ListApi says it (D-140): the classes that its module links or has
 * itself, and of each the functions and properties that are made for scripts.
 */
class FScriptApi
{
public:
	/**
	 * Returns the classes that a script can name: those of the engine's library and those of the scripts that are
	 * loaded. The class of a plugin is not one of them, active or not, as a game module links the engine alone (D-136).
	 *
	 * @param Module The scripts that are loaded, or null if none are.
	 * @return The classes in the order in which WClass::GetAllClasses gives them.
	 */
	static std::vector<const WClass*> FindClasses(const FGameModule* Module);

	/**
	 * Describes a class: its name, the name of its base class, whether it is abstract, and what it declares itself, its
	 * functions that are BlueprintCallable or BlueprintPure and its properties that are BlueprintReadOnly or
	 * BlueprintReadWrite, each in the order in which the class declares them. What it inherits is said of its base.
	 *
	 * @return {"Name", "Base", "Abstract", "Functions": [{"Name", "Kind", "Category", "Parameters": [{"Name",
	 * "Type"}], "Returns"}], "Properties": [{"Name", "Type", "Access", "Category"}]}. A parameter through which the
	 * function returns a value has "Out": true, and no other has an "Out". "Base" is null for WObject, and "Returns"
	 * for a function that returns nothing.
	 */
	static FJsonValue DescribeClass(const WClass& Class);
};
