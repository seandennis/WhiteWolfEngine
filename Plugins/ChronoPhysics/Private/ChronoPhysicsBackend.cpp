#include "ChronoPhysicsBackend.h"

#include "ChronoPhysicsScene.h"
#include "Physics/PhysicsScene.h"

std::unique_ptr<IPhysicsScene> WChronoPhysicsBackend::CreateScene() const
{
	return std::make_unique<FChronoPhysicsScene>();
}
