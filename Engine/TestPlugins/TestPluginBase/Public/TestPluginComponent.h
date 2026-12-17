#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

/**
 * The component class of the plugin TestPluginBase, which is built only with the tests. The tests of the plugin system
 * load it, hide it and show it again, and use objects of it through reflection, as the engine and the editor use the
 * classes of every plugin (D-116).
 */
WCLASS()
class TESTPLUGINBASE_API WTestPluginComponent : public WComponent
{
	WW_DECLARE_CLASS(WTestPluginComponent, WComponent)

public:
	/** A number that the tests change and read through reflection. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	int32 Count = 0;

	/**
	 * Adds a number to Count.
	 *
	 * @return The new value of Count.
	 */
	WFUNCTION(BlueprintCallable, Category = "Test")
	int32 AddToCount(int32 Amount);
};
