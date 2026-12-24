#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Json/JsonValue.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <ostream>
#include <vector>

// What Asset.GetProperties says of a sound beside what it says of every asset.

TEST_SUITE("Asset commands and sounds")
{
	TEST_CASE("Asset.GetProperties says how long a sound is, its channels and its rate")
	{
		FAssetCommandTest Test;
		// 4000 frames of two samples each, of which 8000 are a second.
		REQUIRE(Test.Import(Test.WriteSound("Click.wav", 2, 8000, std::vector<int16>(8000, 100))).HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.GetProperties", R"({"Asset": "Click.wav"})");

		REQUIRE(Result.HasSucceeded());
		CHECK(Result.GetValue() == ParseTestJson(R"({"Path": "Click.wav", "Class": "WSound", "Unsaved": false,
			"Properties": {}, "Warnings": [], "Sound": {"Seconds": 0.5, "ChannelCount": 2, "SampleRate": 8000}})"));
	}

	TEST_CASE("Asset.GetProperties says nothing of a sound of an asset that is none")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteMaterial("Brick.wwmaterial")).HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.GetProperties", R"({"Asset": "Brick.wwmaterial"})");

		REQUIRE(Result.HasSucceeded());
		CHECK(Result.GetValue().FindMember("Class") != nullptr);
		CHECK(Result.GetValue().FindMember("Sound") == nullptr);
	}
}
