#include "Movement/TestGameMover.h"

#include "Math/Transform.h"
#include "Scene/Entity.h"

void WTestGameMover::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FTransform Transform = GetOwner()->GetRelativeTransform();
	Transform.Location.x += StepLength;
	GetOwner()->SetRelativeTransform(Transform);
}
