#pragma once

#include "CoreMinimal.h"

#include "Assets/ContentKind.h"

#include <string>
#include <string_view>
#include <vector>

/**
 * What a view of a project's content is to show of it: names that contain a text, of some kinds of assets. A filter
 * that asks for nothing shows everything. One that narrows shows the files or the assets that match, in the place that
 * is looked at and everything below it, and never folders, as the Content Browser does (D-092).
 */
struct FContentFilter
{
	/** A text that the name has to contain, taking the letters A to Z as the same in capitals and small. */
	std::string SearchText;

	/**
	 * The kinds that are asked for, each once and in the order of the kinds. While none is, which is to begin with,
	 * every kind is shown.
	 */
	std::vector<EContentKind> Kinds;

	/** Returns true if the filter asks for anything: a text, or some kinds. */
	EDITOR_API bool IsNarrowing() const;

	/** Returns true if a kind is among those that are asked for: never while none is, when every kind is shown. */
	EDITOR_API bool HasKind(EContentKind Kind) const;

	/** Asks for a kind if it was not asked for, and the other way round. */
	EDITOR_API void ToggleKind(EContentKind Kind);

	/**
	 * Returns true if something with this name, of this kind, is shown: its name contains the text, and its kind is
	 * asked for or no kind is.
	 */
	EDITOR_API bool Matches(std::string_view Name, EContentKind Kind) const;

	bool operator==(const FContentFilter& Other) const = default;
};
