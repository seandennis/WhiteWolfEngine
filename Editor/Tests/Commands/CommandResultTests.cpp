#include "Commands/CommandResult.h"

#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <ostream>
#include <string>
#include <vector>

TEST_SUITE("FCommandResult")
{
	TEST_CASE("A success carries the value the command returned")
	{
		const FCommandResult Result = FCommandResult::Success(FJsonValue(42));

		CHECK(Result.HasSucceeded());
		CHECK(Result.GetValue() == FJsonValue(42));
		CHECK(Result.GetError().empty());
		CHECK(WriteTestJson(Result.ToJson()) == R"({"Succeeded":true,"Value":42})");
	}

	TEST_CASE("A success without a value carries null")
	{
		const FCommandResult Result = FCommandResult::Success();

		CHECK(Result.HasSucceeded());
		CHECK(Result.GetValue().IsNull());
		CHECK(WriteTestJson(Result.ToJson()) == R"({"Succeeded":true,"Value":null})");
	}

	TEST_CASE("A failure carries the reason and no value")
	{
		const FCommandResult Result = FCommandResult::Failure("There is no entity with the identifier 7.");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetValue().IsNull());
		CHECK(Result.GetError() == "There is no entity with the identifier 7.");
		CHECK(WriteTestJson(Result.ToJson()) ==
			R"({"Succeeded":false,"Error":"There is no entity with the identifier 7."})");
	}

	TEST_CASE("A failure without a reason is a fatal error")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FCommandResult::Failure(""), FFatalErrorException);
	}

	TEST_CASE("A failure with details carries the reason and the details, and its JSON has both")
	{
		const FJsonValue Details = ParseTestJson(R"({"Diagnostics":[{"File":"Source/Mover.cpp","Line":14}],"Log":""})");

		const FCommandResult Result = FCommandResult::Failure("The scripts did not compile.", Details);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetValue().IsNull());
		CHECK(Result.GetError() == "The scripts did not compile.");
		CHECK(Result.GetDetails() == Details);
		CHECK(WriteTestJson(Result.ToJson()) ==
			R"({"Succeeded":false,"Error":"The scripts did not compile.",)"
			R"("Details":{"Diagnostics":[{"File":"Source/Mover.cpp","Line":14}],"Log":""}})");
	}

	TEST_CASE("Details without a member are details all the same")
	{
		const FCommandResult Result = FCommandResult::Failure("Nothing is known.", FJsonValue::MakeObject());

		CHECK(Result.GetDetails() == FJsonValue::MakeObject());
		CHECK(WriteTestJson(Result.ToJson()) == R"({"Succeeded":false,"Error":"Nothing is known.","Details":{}})");
	}

	TEST_CASE("Other results have no details, and their JSON names none")
	{
		const FCommandResult Failure = FCommandResult::Failure("There is nothing to undo.");
		CHECK(Failure.GetDetails().IsNull());
		CHECK(Failure.ToJson().FindMember("Details") == nullptr);

		const FCommandResult Success = FCommandResult::Success(FJsonValue(42));
		CHECK(Success.GetDetails().IsNull());
		CHECK(Success.ToJson().FindMember("Details") == nullptr);
	}

	TEST_CASE("Details that are no JSON object, and details without a reason, are fatal errors")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FCommandResult::Failure("It failed.", FJsonValue()), FFatalErrorException);
		CHECK_THROWS_AS(FCommandResult::Failure("It failed.", FJsonValue("More.")), FFatalErrorException);
		CHECK_THROWS_AS(FCommandResult::Failure("It failed.", FJsonValue::MakeArray()), FFatalErrorException);
		CHECK_THROWS_AS(FCommandResult::Failure("", FJsonValue::MakeObject()), FFatalErrorException);
	}

	TEST_CASE("A success with a picture carries the value and the picture, and its JSON is the value's alone")
	{
		const std::vector<std::byte> Picture = {std::byte{0x89}, std::byte{'P'}, std::byte{'N'}, std::byte{'G'}};

		const FCommandResult Result = FCommandResult::SuccessWithPicture(FJsonValue(42), Picture);

		CHECK(Result.HasSucceeded());
		CHECK(Result.GetValue() == FJsonValue(42));
		CHECK(Result.GetPicture() == Picture);
		CHECK(WriteTestJson(Result.ToJson()) == R"({"Succeeded":true,"Value":42})");
	}

	TEST_CASE("Other results carry no picture")
	{
		CHECK(FCommandResult::Success(FJsonValue(42)).GetPicture().empty());
		CHECK(FCommandResult::Failure("There is nothing to undo.").GetPicture().empty());
	}

	TEST_CASE("A picture without a byte is a fatal error")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FCommandResult::SuccessWithPicture(FJsonValue(), {}), FFatalErrorException);
	}
}
