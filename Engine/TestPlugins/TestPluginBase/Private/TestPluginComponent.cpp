#include "TestPluginComponent.h"

int32 WTestPluginComponent::AddToCount(int32 Amount)
{
	Count += Amount;
	return Count;
}
