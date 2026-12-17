#pragma once

#include "CoreMinimal.h"

class WClass;

/** Finds the physics backend that games are given (D-122). */
class FPhysicsBackends
{
public:
	/**
	 * Returns the class of the physics backend that games are to use: of the classes that derive from WPhysicsBackend,
	 * are not abstract and belong to a plugin that is active (WClass::GetPluginName), the first by name. A class that
	 * belongs to no plugin is passed over, as a backend of a test is, because physics comes from plugins. Where
	 * several such classes are found, of one plugin or of several, it logs a warning to LogPhysics that names them
	 * with their plugins, and still returns the first.
	 *
	 * @return The class, or null if no active plugin has a backend.
	 */
	ENGINE_API static WClass* FindActive();
};
