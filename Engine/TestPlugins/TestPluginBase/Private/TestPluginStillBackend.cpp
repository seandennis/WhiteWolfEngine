#include "TestPluginStillBackend.h"

#include "Physics/PhysicsScene.h"
#include "TestPluginStillScene.h"

std::unique_ptr<IPhysicsScene> WTestPluginStillBackend::CreateScene() const
{
	return std::make_unique<FTestPluginStillScene>();
}
