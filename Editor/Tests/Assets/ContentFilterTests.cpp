#include "Assets/ContentFilter.h"

#include "Assets/ContentKind.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <ostream>
#include <vector>

TEST_SUITE("FContentFilter")
{
	TEST_CASE("A filter that asks for nothing shows everything, and narrows nothing")
	{
		const FContentFilter Filter;

		CHECK_FALSE(Filter.IsNarrowing());
		CHECK(Filter.Matches("Crate", EContentKind::Model));
		CHECK(Filter.Matches("", EContentKind::Scene));
	}

	TEST_CASE("The text is looked for in the name, in any case of the letters A to Z")
	{
		FContentFilter Filter;
		Filter.SearchText = "rat";

		CHECK(Filter.IsNarrowing());
		CHECK(Filter.Matches("Crate", EContentKind::Model));
		CHECK(Filter.Matches("PIRATE", EContentKind::Picture));
		CHECK_FALSE(Filter.Matches("Wood", EContentKind::Picture));
		CHECK_FALSE(Filter.Matches("ra", EContentKind::Picture));
	}

	TEST_CASE("Only the kinds that are asked for are shown, and a second toggle of a kind shows it no more")
	{
		FContentFilter Filter;

		Filter.ToggleKind(EContentKind::Scene);
		Filter.ToggleKind(EContentKind::Model);

		CHECK(Filter.IsNarrowing());
		// Each kind once, in the order of the kinds, whatever the order of the toggles.
		CHECK(Filter.Kinds == std::vector<EContentKind>{EContentKind::Model, EContentKind::Scene});
		CHECK(Filter.Matches("Crate", EContentKind::Model));
		CHECK(Filter.Matches("Level", EContentKind::Scene));
		CHECK_FALSE(Filter.Matches("Wood", EContentKind::Picture));

		Filter.ToggleKind(EContentKind::Model);
		CHECK(Filter.Kinds == std::vector<EContentKind>{EContentKind::Scene});
		CHECK_FALSE(Filter.Matches("Crate", EContentKind::Model));
		Filter.ToggleKind(EContentKind::Scene);
		CHECK_FALSE(Filter.IsNarrowing());
		CHECK(Filter.Matches("Crate", EContentKind::Model));
	}

	TEST_CASE("HasKind says which kinds are asked for, and none is while the filter asks for none")
	{
		FContentFilter Filter;
		for (const EContentKind Kind : {EContentKind::Model,
				 EContentKind::Mesh,
				 EContentKind::Picture,
				 EContentKind::Environment,
				 EContentKind::Material,
				 EContentKind::Sound,
				 EContentKind::Prefab,
				 EContentKind::Scene})
		{
			CHECK_FALSE(Filter.HasKind(Kind));
		}

		Filter.ToggleKind(EContentKind::Model);
		CHECK(Filter.HasKind(EContentKind::Model));
		CHECK_FALSE(Filter.HasKind(EContentKind::Scene));

		Filter.ToggleKind(EContentKind::Model);
		CHECK_FALSE(Filter.HasKind(EContentKind::Model));
	}

	TEST_CASE("A filter of prefabs keeps a prefab and nothing of another kind")
	{
		FContentFilter Filter;
		Filter.ToggleKind(EContentKind::Prefab);

		CHECK(Filter.HasKind(EContentKind::Prefab));
		CHECK(Filter.Matches("Crate", EContentKind::Prefab));
		for (const EContentKind Kind : {EContentKind::Model,
				 EContentKind::Mesh,
				 EContentKind::Picture,
				 EContentKind::Environment,
				 EContentKind::Material,
				 EContentKind::Sound,
				 EContentKind::Scene})
		{
			CHECK_FALSE(Filter.Matches("Crate", Kind));
		}
	}

	TEST_CASE("A name has to have the text and be of a kind that is asked for")
	{
		FContentFilter Filter;
		Filter.SearchText = "wood";
		Filter.ToggleKind(EContentKind::Material);

		CHECK(Filter.Matches("Dark Wood", EContentKind::Material));
		CHECK_FALSE(Filter.Matches("Dark Wood", EContentKind::Picture));
		CHECK_FALSE(Filter.Matches("Stone", EContentKind::Material));
	}

	TEST_CASE("Filters are equal when they ask for the same")
	{
		FContentFilter First;
		FContentFilter Second;
		CHECK(First == Second);

		First.SearchText = "a";
		CHECK_FALSE(First == Second);
		Second.SearchText = "a";
		Second.ToggleKind(EContentKind::Mesh);
		CHECK_FALSE(First == Second);
		First.ToggleKind(EContentKind::Mesh);
		CHECK(First == Second);
	}
}
