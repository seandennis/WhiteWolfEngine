#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "TestPluginComponent.h"

/**
 * The component class of the plugin TestPluginDependent, which depends on TestPluginBase and is built only with the
 * tests. It derives from the class of that plugin, as a class of one plugin may derive from a class of another that
 * it depends on (D-116).
 */
WCLASS()
class TESTPLUGINDEPENDENT_API WTestPluginDependentComponent : public WTestPluginComponent
{
	WW_DECLARE_CLASS(WTestPluginDependentComponent, WTestPluginComponent)

public:
	/** What GetScaledCount multiplies Count by. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	float Factor = 2.0f;

	/** Returns Count multiplied by Factor. */
	WFUNCTION(BlueprintPure, Category = "Test")
	float GetScaledCount() const;
};
