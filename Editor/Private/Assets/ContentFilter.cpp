#include "Assets/ContentFilter.h"

#include "Ui/UiText.h"

#include <algorithm>

bool FContentFilter::IsNarrowing() const
{
	return !SearchText.empty() || !Kinds.empty();
}

bool FContentFilter::HasKind(EContentKind Kind) const
{
	return std::ranges::find(Kinds, Kind) != Kinds.end();
}

void FContentFilter::ToggleKind(EContentKind Kind)
{
	const auto Found = std::ranges::find(Kinds, Kind);
	if (Found != Kinds.end())
	{
		Kinds.erase(Found);
		return;
	}
	Kinds.push_back(Kind);
	std::ranges::sort(Kinds);
}

bool FContentFilter::Matches(std::string_view Name, EContentKind Kind) const
{
	return (Kinds.empty() || HasKind(Kind)) && FUiText::ContainsIgnoringCase(Name, SearchText);
}
