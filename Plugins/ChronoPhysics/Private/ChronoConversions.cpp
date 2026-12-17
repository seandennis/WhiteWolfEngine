#include "ChronoConversions.h"

#include "Physics/PhysicsMassProperties.h"

chrono::ChVector3d FChronoConversions::ToChronoVector(const FVector& Location)
{
	return chrono::ChVector3d(Location.x, Location.y, Location.z);
}

chrono::ChVector3d FChronoConversions::ToChronoVector(const FVector3f& Vector)
{
	return chrono::ChVector3d(Vector.x, Vector.y, Vector.z);
}

chrono::ChQuaterniond FChronoConversions::ToChronoQuaternion(const FQuat& Rotation)
{
	// What rounding left of a rotation's length would otherwise stretch Chrono's matrices of it.
	return chrono::ChQuaterniond(Rotation.w, Rotation.x, Rotation.y, Rotation.z).GetNormalized();
}

chrono::ChMatrix33d FChronoConversions::ToChronoInertia(const FPhysicsMassProperties& MassProperties)
{
	return chrono::ChMatrix33d(
		ToChronoVector(MassProperties.InertiaDiagonal), ToChronoVector(MassProperties.InertiaOffDiagonal));
}

FVector FChronoConversions::ToLocation(const chrono::ChVector3d& Location)
{
	return FVector(Location.x(), Location.y(), Location.z());
}

FVector3f FChronoConversions::ToVector3f(const chrono::ChVector3d& Vector)
{
	return FVector3f(static_cast<float>(Vector.x()), static_cast<float>(Vector.y()), static_cast<float>(Vector.z()));
}

FQuat FChronoConversions::ToQuat(const chrono::ChQuaterniond& Rotation)
{
	return FQuat(static_cast<float>(Rotation.e0()),
		static_cast<float>(Rotation.e1()),
		static_cast<float>(Rotation.e2()),
		static_cast<float>(Rotation.e3()));
}
