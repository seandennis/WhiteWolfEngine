#include "TestGameCounter.h"

int32 WTestGameCounter::AddToCount(int32 Amount)
{
	Count += Amount;
	return Count;
}
