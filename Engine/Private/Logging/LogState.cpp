#include "Logging/LogState.h"

FLogState& FLogState::Get()
{
	static FLogState State;
	return State;
}
