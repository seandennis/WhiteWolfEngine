#include "TestPluginDependentComponent.h"

float WTestPluginDependentComponent::GetScaledCount() const
{
	return static_cast<float>(Count) * Factor;
}
