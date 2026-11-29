#include "Ui/UiProgress.h"

#include <format>

std::string FUiProgress::Describe(std::string_view Doing) const
{
	// The part that is done next is the one after those that are done.
	return std::format("{} {} of {}", Doing, DoneCount + 1, Count);
}
