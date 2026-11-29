#include "Ui/UiProgress.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>

TEST_SUITE("FUiProgress")
{
	TEST_CASE("The work is described by what it does and the part that it does next, of all of them")
	{
		CHECK(FUiProgress{0, 5}.Describe("Importing") == "Importing 1 of 5");
		CHECK(FUiProgress{1, 5}.Describe("Importing") == "Importing 2 of 5");
		CHECK(FUiProgress{4, 5}.Describe("Importing") == "Importing 5 of 5");
		CHECK(FUiProgress{2, 12}.Describe("Drawing pictures") == "Drawing pictures 3 of 12");
	}
}
