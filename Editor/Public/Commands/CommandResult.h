#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"

#include <cstddef>
#include <string>
#include <vector>

/**
 * What an editor command returns: either success, with a value, or failure, with the reason. A success can also
 * carry a picture, as the PNG file of a screenshot, which the agent interface hands an agent as an image, and a
 * failure details, as data for whoever is to act on what went wrong.
 *
 * Every command returns one, whether a person, a test or an agent gave it, so that whoever gave a command can check
 * what it did.
 */
class FCommandResult
{
public:
	/**
	 * Returns a successful result.
	 *
	 * @param InValue What the command returns; JSON null for a command that has nothing to return.
	 */
	EDITOR_API static FCommandResult Success(FJsonValue InValue = FJsonValue());

	/**
	 * Returns a successful result with a picture.
	 *
	 * @param InValue What the command returns besides the picture.
	 * @param InPngFile The bytes of a PNG file. An empty picture is a fatal error.
	 */
	EDITOR_API static FCommandResult SuccessWithPicture(FJsonValue InValue, std::vector<std::byte> InPngFile);

	/**
	 * Returns a failed result.
	 *
	 * @param InError Why the command failed, as a sentence for whoever gave it. Must not be empty.
	 */
	EDITOR_API static FCommandResult Failure(std::string InError);

	/**
	 * Returns a failed result with details: what the reason says and more, as data that a program can read.
	 *
	 * @param InError Why the command failed, as a sentence that says it without the details. Must not be empty.
	 * @param InDetails A JSON object. Anything else is a fatal error.
	 */
	EDITOR_API static FCommandResult Failure(std::string InError, FJsonValue InDetails);

	bool HasSucceeded() const
	{
		return bSucceeded;
	}

	/** Returns what the command returned. JSON null after a failure. */
	const FJsonValue& GetValue() const
	{
		return Value;
	}

	/** Returns why the command failed. Empty after a success. */
	const std::string& GetError() const
	{
		return Error;
	}

	/** Returns the details of a failure, a JSON object. JSON null after a success and after a failure without any. */
	const FJsonValue& GetDetails() const
	{
		return Details;
	}

	/** Returns the bytes of the PNG file of the picture that the command returned; empty if it returned none. */
	const std::vector<std::byte>& GetPicture() const
	{
		return Picture;
	}

	/**
	 * Returns the result as JSON: {"Succeeded": true, "Value": ...} or {"Succeeded": false, "Error": "..."}, with
	 * "Details" after the error where the failure has some. A picture is not part of it.
	 */
	EDITOR_API FJsonValue ToJson() const;

private:
	FCommandResult() = default;

	bool bSucceeded = false;
	FJsonValue Value;
	std::string Error;
	FJsonValue Details;
	std::vector<std::byte> Picture;
};
