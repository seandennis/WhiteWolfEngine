#include "Physics/PhysicsScene.h"

// The two are defined here, in the engine's library, which exports them to every plugin that implements the interface:
// the engine makes no physics scene of its own, and so would otherwise define neither.
IPhysicsScene::IPhysicsScene() = default;

IPhysicsScene::~IPhysicsScene() = default;
