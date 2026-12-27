#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

/**
 * The one class of the game module Clashing, which has the name of a class of the plugin TestPluginBase: such a module
 * must be refused before its library is loaded, whether the plugin's library is loaded or not, because two classes of
 * one name are a fatal error when the second registers.
 */
WCLASS()
class WTestPluginComponent : public WScript
{
	WW_DECLARE_CLASS(WTestPluginComponent, WScript)
};
