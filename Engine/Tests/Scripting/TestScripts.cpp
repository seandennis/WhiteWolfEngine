#include "Scripting/TestScripts.h"

void WTestScript::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	++TickCount;
	if (OnTick)
	{
		OnTick(*this);
	}
}

WTestQuietScript::WTestQuietScript()
{
	bCanEverTick = false;
}

void WTestQuietScript::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	++TickCount;
}
