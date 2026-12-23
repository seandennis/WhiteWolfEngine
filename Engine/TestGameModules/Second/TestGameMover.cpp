#include "TestGameMover.h"

#include "Math/Transform.h"
#include "Scene/Entity.h"

void WTestGameMover::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FTransform Transform = GetOwner()->GetRelativeTransform();
	double& Coordinate = bMovesUp ? Transform.Location.y : Transform.Location.x;
	Coordinate += StepLength;
	GetOwner()->SetRelativeTransform(Transform);
}
