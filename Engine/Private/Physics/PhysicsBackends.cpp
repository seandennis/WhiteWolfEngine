#include "Physics/PhysicsBackends.h"

#include "Object/Class.h"
#include "Physics/PhysicsBackend.h"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

WClass* FPhysicsBackends::FindActive()
{
	// The classes of plugins that are not active are not listed, so every class of a plugin here is of one that is.
	std::vector<WClass*> Backends;
	for (WClass* const Class : WClass::GetAllClasses())
	{
		const bool bIsBackend = Class->IsChildOf(WPhysicsBackend::StaticClass()) && !Class->IsAbstract();
		if (bIsBackend && !Class->GetPluginName().empty())
		{
			Backends.push_back(Class);
		}
	}
	if (Backends.empty())
	{
		return nullptr;
	}

	std::ranges::sort(
		Backends, [](const WClass* Left, const WClass* Right) { return Left->GetName() < Right->GetName(); });
	if (Backends.size() > 1)
	{
		std::string Names;
		for (const WClass* const Backend : Backends)
		{
			Names += std::format(
				"{}{} of the plugin {}", Names.empty() ? "" : ", ", Backend->GetName(), Backend->GetPluginName());
		}
		WW_LOG(LogPhysics,
			Warning,
			"Several physics backends belong to active plugins: {}. Games use the first by name, {}, and none of the "
			"others.",
			Names,
			Backends.front()->GetName());
	}
	return Backends.front();
}
