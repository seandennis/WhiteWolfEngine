#include "Reflection/EnumNames.h"

#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Physics/BodyMotion.h"
#include "Reflection/ArrayProperty.h"
#include "Reflection/EnumValueName.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyValueTraits.h"
#include "Reflection/TestEnumProperties.h"
#include "Reflection/TestReflectionObjects.h"
#include "Reflection/TestSpacedEnums.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "Scene/TransformRule.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** An enum whose names are given in another order than its values. */
	enum class ETestShuffledEnum : uint8
	{
		First,
		Second,
	};

	/** An enum whose names leave out a value that is not its last. */
	enum class ETestGappedEnum : uint8
	{
		First,
		Second,
		Third,
	};

	/** An enum whose values begin below zero. */
	enum class ETestNegativeEnum : int8
	{
		BelowZero = -1,
		Zero,
	};

	/** An enum whose names name none of its values. */
	enum class ETestNoValuesEnum : uint8
	{
		Only,
	};

	/** An enum whose value has an empty name. */
	enum class ETestNamelessEnum : uint8
	{
		Only,
	};

	/** An enum whose two values have the same name. */
	enum class ETestTwinNamedEnum : uint8
	{
		First,
		Second,
	};

	/** An enum that has no TEnumNames. */
	enum class ETestPlainEnum : uint8
	{
		Only,
	};

	/** An enum that keeps its values in a type that has a sign, so that it can be given a number below zero. */
	enum class ETestSignedEnum : int8
	{
		Zero,
		One,
	};

	/** A type that is no enum, which a TEnumNames is written for all the same. */
	struct FTestNotAnEnum
	{
	};

	/** An enum that declares gaps and whose names are given in another order than its values. */
	enum class ETestUnorderedGapsEnum : uint8
	{
		Low = 2,
		High = 6,
	};

	/** An enum that declares gaps and whose names give one value twice. */
	enum class ETestRepeatedGapsEnum : uint8
	{
		Low = 2,
		AlsoLow = 2,
		High = 6,
	};

	/** An enum that declares gaps and whose names name none of its values. */
	enum class ETestEmptyGapsEnum : uint8
	{
		Only = 4,
	};

	/** An enum whose TEnumNames declares that it has no gaps, which is as declaring nothing. */
	enum class ETestNoGapsEnum : uint8
	{
		First,
		Second,
	};
}

template <>
struct TEnumNames<ETestShuffledEnum>
{
	static constexpr std::string_view TypeName = "ETestShuffledEnum";
	static constexpr std::array<TEnumValueName<ETestShuffledEnum>, 2> Values{{
		{ETestShuffledEnum::Second, "Second"},
		{ETestShuffledEnum::First, "First"},
	}};
};

template <>
struct TEnumNames<ETestGappedEnum>
{
	static constexpr std::string_view TypeName = "ETestGappedEnum";
	static constexpr std::array<TEnumValueName<ETestGappedEnum>, 2> Values{{
		{ETestGappedEnum::First, "First"},
		{ETestGappedEnum::Third, "Third"},
	}};
};

template <>
struct TEnumNames<ETestNegativeEnum>
{
	static constexpr std::string_view TypeName = "ETestNegativeEnum";
	static constexpr std::array<TEnumValueName<ETestNegativeEnum>, 2> Values{{
		{ETestNegativeEnum::BelowZero, "BelowZero"},
		{ETestNegativeEnum::Zero, "Zero"},
	}};
};

template <>
struct TEnumNames<ETestNoValuesEnum>
{
	static constexpr std::string_view TypeName = "ETestNoValuesEnum";
	static constexpr std::array<TEnumValueName<ETestNoValuesEnum>, 0> Values{};
};

template <>
struct TEnumNames<ETestNamelessEnum>
{
	static constexpr std::string_view TypeName = "ETestNamelessEnum";
	static constexpr std::array<TEnumValueName<ETestNamelessEnum>, 1> Values{{
		{ETestNamelessEnum::Only, ""},
	}};
};

template <>
struct TEnumNames<ETestTwinNamedEnum>
{
	static constexpr std::string_view TypeName = "ETestTwinNamedEnum";
	static constexpr std::array<TEnumValueName<ETestTwinNamedEnum>, 2> Values{{
		{ETestTwinNamedEnum::First, "Same"},
		{ETestTwinNamedEnum::Second, "Same"},
	}};
};

template <>
struct TEnumNames<ETestSignedEnum>
{
	static constexpr std::string_view TypeName = "ETestSignedEnum";
	static constexpr std::array<TEnumValueName<ETestSignedEnum>, 2> Values{{
		{ETestSignedEnum::Zero, "Zero"},
		{ETestSignedEnum::One, "One"},
	}};
};

template <>
struct TEnumNames<FTestNotAnEnum>
{
	static constexpr std::string_view TypeName = "FTestNotAnEnum";
	static constexpr std::array<TEnumValueName<FTestNotAnEnum>, 1> Values{{
		{FTestNotAnEnum{}, "Only"},
	}};
};

template <>
struct TEnumNames<ETestUnorderedGapsEnum>
{
	static constexpr std::string_view TypeName = "ETestUnorderedGapsEnum";
	static constexpr bool bHasGaps = true;
	static constexpr std::array<TEnumValueName<ETestUnorderedGapsEnum>, 2> Values{{
		{ETestUnorderedGapsEnum::High, "High"},
		{ETestUnorderedGapsEnum::Low, "Low"},
	}};
};

template <>
struct TEnumNames<ETestRepeatedGapsEnum>
{
	static constexpr std::string_view TypeName = "ETestRepeatedGapsEnum";
	static constexpr bool bHasGaps = true;
	static constexpr std::array<TEnumValueName<ETestRepeatedGapsEnum>, 3> Values{{
		{ETestRepeatedGapsEnum::Low, "Low"},
		{ETestRepeatedGapsEnum::AlsoLow, "AlsoLow"},
		{ETestRepeatedGapsEnum::High, "High"},
	}};
};

template <>
struct TEnumNames<ETestEmptyGapsEnum>
{
	static constexpr std::string_view TypeName = "ETestEmptyGapsEnum";
	static constexpr bool bHasGaps = true;
	static constexpr std::array<TEnumValueName<ETestEmptyGapsEnum>, 0> Values{};
};

template <>
struct TEnumNames<ETestNoGapsEnum>
{
	static constexpr std::string_view TypeName = "ETestNoGapsEnum";
	static constexpr bool bHasGaps = false;
	static constexpr std::array<TEnumValueName<ETestNoGapsEnum>, 2> Values{{
		{ETestNoGapsEnum::First, "First"},
		{ETestNoGapsEnum::Second, "Second"},
	}};
};

namespace
{
	/** The names of the values of ETestPace, in their order. */
	const std::vector<std::string_view> PaceNames = {"Slow", "Steady", "Fast"};

	const FProperty& FindValueProperty(std::string_view Name)
	{
		const FProperty* const Property = WTestValueObject::StaticClass()->FindProperty(Name);
		REQUIRE(Property != nullptr);
		return *Property;
	}

	/** Returns the pace of Object as it is saved. */
	FJsonValue ExportPace(const WTestValueObject& Object)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindValueProperty("Pace");
		return Property.ExportJson(Property.GetValuePtr(&Object), Context);
	}

	/** Reads Json into the pace of Object and returns whether it could. */
	bool ImportPace(WTestValueObject& Object, const FJsonValue& Json, std::string& OutError)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindValueProperty("Pace");
		return Property.ImportJson(Property.GetValuePtr(&Object), Json, Context, OutError);
	}

	const FProperty& FindSpacedProperty(std::string_view Name)
	{
		const FProperty* const Property = WTestSpacedObject::StaticClass()->FindProperty(Name);
		REQUIRE(Property != nullptr);
		return *Property;
	}

	/** Returns the property Name of Object as it is saved. */
	FJsonValue ExportSpaced(const WTestSpacedObject& Object, std::string_view Name)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindSpacedProperty(Name);
		return Property.ExportJson(Property.GetValuePtr(&Object), Context);
	}

	/** Reads Json into the property Name of Object and returns whether it could. */
	bool ImportSpaced(WTestSpacedObject& Object, std::string_view Name, const FJsonValue& Json, std::string& OutError)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindSpacedProperty(Name);
		return Property.ImportJson(Property.GetValuePtr(&Object), Json, Context, OutError);
	}

	/** Returns true if a message that Capture recorded has Text in it. */
	bool HasLoggedText(const FScopedLogCapture& Capture, std::string_view Text)
	{
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Text.find(Text) != std::string::npos)
			{
				return true;
			}
		}
		return false;
	}

	/** Returns a JSON array of the names Names. */
	FJsonValue MakeNameArray(const std::vector<std::string_view>& Names)
	{
		FJsonValue Array = FJsonValue::MakeArray();
		for (const std::string_view Name : Names)
		{
			Array.AddElement(FJsonValue(Name));
		}
		return Array;
	}

	/** Wraps the properties of one WTestComponent, the component 2 of the entity 1, in a scene document. */
	std::string SceneWithTestComponent(std::string_view Properties)
	{
		return std::format(R"({{"Format": "WhiteWolfScene", "Version": 1, "Entities": [{{"Id": 1, "Components": [)"
						   R"({{"Id": 2, "Class": "WTestComponent", "Properties": {}}}]}}]}})",
			Properties);
	}
}

TEST_SUITE("TEnumNames")
{
	TEST_CASE("An enum property is saved as the name of its value")
	{
		const FScopedObjectTest ObjectTest;
		WTestValueObject* const Object = NewObject<WTestValueObject>();

		CHECK(ExportPace(*Object) == FJsonValue("Steady"));
		Object->Pace = ETestPace::Slow;
		CHECK(ExportPace(*Object) == FJsonValue("Slow"));
		Object->Pace = ETestPace::Fast;
		CHECK(ExportPace(*Object) == FJsonValue("Fast"));
	}

	TEST_CASE("An enum property reads the name of a value")
	{
		const FScopedObjectTest ObjectTest;
		WTestValueObject* const Object = NewObject<WTestValueObject>();
		std::string Error;

		CHECK(ImportPace(*Object, FJsonValue("Fast"), Error));
		CHECK(Object->Pace == ETestPace::Fast);
		CHECK(ImportPace(*Object, FJsonValue("Slow"), Error));
		CHECK(Object->Pace == ETestPace::Slow);
		CHECK(Error.empty());
	}

	TEST_CASE("A name that no value has is refused with the names there are, and the value is kept")
	{
		const FScopedObjectTest ObjectTest;
		WTestValueObject* const Object = NewObject<WTestValueObject>();
		Object->Pace = ETestPace::Slow;
		std::string Name;

		SUBCASE("A name of no value")
		{
			Name = "Sprint";
		}
		SUBCASE("The name of a value in other capitals")
		{
			Name = "fast";
		}
		SUBCASE("The name of a value with a space after it")
		{
			Name = "Fast ";
		}
		SUBCASE("No name")
		{
			Name = "";
		}

		std::string Error;
		CHECK_FALSE(ImportPace(*Object, FJsonValue(Name), Error));
		CHECK(Error == std::format("\"{}\" is not one of Slow, Steady, Fast", Name));
		CHECK(Object->Pace == ETestPace::Slow);
	}

	TEST_CASE("What is not a string is refused with the names there are, and the value is kept")
	{
		const FScopedObjectTest ObjectTest;
		WTestValueObject* const Object = NewObject<WTestValueObject>();
		Object->Pace = ETestPace::Fast;
		FJsonValue Json;
		std::string Found;

		SUBCASE("The number of a value")
		{
			Json = FJsonValue(0);
			Found = "a number";
		}
		SUBCASE("Null")
		{
			Json = FJsonValue();
			Found = "null";
		}
		SUBCASE("The name of a value in a list")
		{
			Json = FJsonValue::MakeArray();
			Json.AddElement("Slow");
			Found = "an array";
		}

		std::string Error;
		CHECK_FALSE(ImportPace(*Object, Json, Error));
		CHECK(Error == std::format("expected one of Slow, Steady, Fast but found {}", Found));
		CHECK(Object->Pace == ETestPace::Fast);
	}

	TEST_CASE("An enum property has the name of the enum for its type, and the names of the values in order")
	{
		const FProperty& Pace = FindValueProperty("Pace");
		CHECK(Pace.GetTypeName() == "ETestPace");
		CHECK(std::ranges::equal(Pace.GetValueNames(), PaceNames));

		// A list of an enum has no names of its own: its elements have them.
		const FArrayProperty* const Paces =
			dynamic_cast<const FArrayProperty*>(WTestComponent::StaticClass()->FindProperty("Paces"));
		REQUIRE(Paces != nullptr);
		CHECK(Paces->GetTypeName() == "std::vector<ETestPace>");
		CHECK(Paces->GetValueNames().empty());
		CHECK(std::ranges::equal(Paces->GetElementProperty().GetValueNames(), PaceNames));

		// Nor has a property of another type.
		CHECK(FindValueProperty("Int32Value").GetValueNames().empty());
		CHECK(FindValueProperty("Text").GetValueNames().empty());
		CHECK(FindValueProperty("Strong").GetValueNames().empty());
	}

	TEST_CASE("Saving a value that has no name is a mistake in the code, and a fatal error")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		WTestValueObject* const Object = NewObject<WTestValueObject>();

		// A value that the names do not reach, as one added to the end of the enum and not to its names would be.
		Object->Pace = static_cast<ETestPace>(PaceNames.size());

		CHECK_THROWS_AS(ExportPace(*Object), FFatalErrorException);

		// Nor one below the first, which an enum that keeps its values in a type with a sign can be given.
		CHECK(TPropertyValueTraits<ETestSignedEnum>::ToJson(ETestSignedEnum::One) == FJsonValue("One"));
		CHECK_THROWS_AS(
			TPropertyValueTraits<ETestSignedEnum>::ToJson(static_cast<ETestSignedEnum>(-1)), FFatalErrorException);
	}

	TEST_CASE("Only an enum that TEnumNames gives names to is a type that properties can have")
	{
		CHECK(THasEnumNames<ETestPace>);
		CHECK_FALSE(THasEnumNames<ETestPlainEnum>);
		CHECK_FALSE(THasEnumNames<uint8>);
		// Nor is a type that is no enum, whatever names are written for it.
		CHECK_FALSE(THasEnumNames<FTestNotAnEnum>);
	}

	TEST_CASE("The names of an enum are checked to have every value in order, each with a name of its own")
	{
		CHECK(AreEnumValuesInOrder<ETestPace>());
		CHECK(AreEnumNamesGiven<ETestPace>());
		CHECK(AreEnumNamesDistinct<ETestPace>());

		// Each mistake is found by its own rule, and by no other.
		CHECK_FALSE(AreEnumValuesInOrder<ETestShuffledEnum>());
		CHECK(AreEnumNamesGiven<ETestShuffledEnum>());
		CHECK(AreEnumNamesDistinct<ETestShuffledEnum>());

		CHECK_FALSE(AreEnumValuesInOrder<ETestGappedEnum>());
		CHECK_FALSE(AreEnumValuesInOrder<ETestNegativeEnum>());
		CHECK_FALSE(AreEnumValuesInOrder<ETestNoValuesEnum>());

		CHECK(AreEnumValuesInOrder<ETestNamelessEnum>());
		CHECK_FALSE(AreEnumNamesGiven<ETestNamelessEnum>());

		CHECK(AreEnumValuesInOrder<ETestTwinNamedEnum>());
		CHECK(AreEnumNamesGiven<ETestTwinNamedEnum>());
		CHECK_FALSE(AreEnumNamesDistinct<ETestTwinNamedEnum>());
	}

	TEST_CASE("A scene saves an enum property and a list of one as names, and loads them back")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Original;
		WTestComponent* const Component = Original->CreateEntity("Runner")->AddComponent<WTestComponent>();
		Component->Pace = ETestPace::Fast;
		Component->Paces = {ETestPace::Slow, ETestPace::Fast, ETestPace::Slow};

		const std::string Text = FSceneSerializer::SaveToText(*Original.Get());
		CHECK(Text.find(R"("Pace": "Fast")") != std::string::npos);
		CHECK(Text.find(R"("Paces": ["Slow", "Fast", "Slow"])") != std::string::npos);

		std::string Error;
		std::vector<std::string> Warnings;
		const WScene* const Loaded = FSceneSerializer::LoadFromText(Text, Error, &Warnings);
		INFO("Error: ", Error);
		REQUIRE(Loaded != nullptr);
		CHECK(Warnings.empty());
		const std::vector<WTestComponent*> Components = Loaded->GetComponents<WTestComponent>();
		REQUIRE(Components.size() == 1);
		CHECK(Components[0]->Pace == ETestPace::Fast);
		CHECK(Components[0]->Paces == Component->Paces);
	}

	TEST_CASE("A scene file with a name that no value has loads with a warning, and the property keeps its value")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		std::string Error;
		std::vector<std::string> Warnings;

		const WScene* const Scene = FSceneSerializer::LoadFromText(
			SceneWithTestComponent(R"({"Pace": "Sprint", "Paces": ["Fast", 2]})"), Error, &Warnings);

		INFO("Error: ", Error);
		REQUIRE(Scene != nullptr);
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0] ==
			"component 2 (WTestComponent) of entity 1: property \"Pace\": \"Sprint\" is not one of Slow, Steady, Fast");
		CHECK(Warnings[1] ==
			"component 2 (WTestComponent) of entity 1: property \"Paces\": element 1: expected one of Slow, Steady, "
			"Fast but found a number");
		// What a new component has: a list is kept whole when one of its elements cannot be read.
		const std::vector<WTestComponent*> Components = Scene->GetComponents<WTestComponent>();
		REQUIRE(Components.size() == 1);
		CHECK(Components[0]->Pace == ETestPace::Steady);
		CHECK(Components[0]->Paces.empty());
	}
}

TEST_SUITE("TEnumNames with gaps")
{
	TEST_CASE("An enum that declares gaps is saved as the names of its values, alone and in a list")
	{
		const FScopedObjectTest ObjectTest;
		WTestSpacedObject* const Object = NewObject<WTestSpacedObject>();

		CHECK(ExportSpaced(*Object, "Spacing") == FJsonValue("Middle"));
		Object->Spacing = ETestSpacedEnum::Near;
		CHECK(ExportSpaced(*Object, "Spacing") == FJsonValue("Near"));
		Object->Spacing = ETestSpacedEnum::Far;
		CHECK(ExportSpaced(*Object, "Spacing") == FJsonValue("Far"));

		Object->Spacings = {ETestSpacedEnum::Far, ETestSpacedEnum::Near, ETestSpacedEnum::Middle};
		CHECK(ExportSpaced(*Object, "Spacings") == MakeNameArray({"Far", "Near", "Middle"}));
	}

	TEST_CASE("An enum that declares gaps reads the names of its values, alone and in a list")
	{
		const FScopedObjectTest ObjectTest;
		WTestSpacedObject* const Object = NewObject<WTestSpacedObject>();
		std::string Error;

		CHECK(ImportSpaced(*Object, "Spacing", FJsonValue("Far"), Error));
		CHECK(Object->Spacing == ETestSpacedEnum::Far);
		CHECK(ImportSpaced(*Object, "Spacing", FJsonValue("Near"), Error));
		CHECK(Object->Spacing == ETestSpacedEnum::Near);

		CHECK(ImportSpaced(*Object, "Spacings", MakeNameArray({"Middle", "Far", "Middle"}), Error));
		const std::vector<ETestSpacedEnum> Expected = {
			ETestSpacedEnum::Middle, ETestSpacedEnum::Far, ETestSpacedEnum::Middle};
		CHECK(Object->Spacings == Expected);
		CHECK(Error.empty());
	}

	TEST_CASE(
		"A name that no value of an enum with gaps has is refused with the names there are, and the value is kept")
	{
		const FScopedObjectTest ObjectTest;
		WTestSpacedObject* const Object = NewObject<WTestSpacedObject>();
		Object->Spacing = ETestSpacedEnum::Far;
		std::string Name;

		SUBCASE("A name of no value")
		{
			Name = "Beside";
		}
		SUBCASE("The number of a gap, as a name")
		{
			Name = "3";
		}
		SUBCASE("The number of a value, as a name")
		{
			Name = "5";
		}

		std::string Error;
		CHECK_FALSE(ImportSpaced(*Object, "Spacing", FJsonValue(Name), Error));
		CHECK(Error == std::format("\"{}\" is not one of Near, Middle, Far", Name));
		CHECK(Object->Spacing == ETestSpacedEnum::Far);

		// A list is kept whole.
		Object->Spacings = {ETestSpacedEnum::Near};
		Error.clear();
		CHECK_FALSE(ImportSpaced(*Object, "Spacings", MakeNameArray({"Far", Name}), Error));
		CHECK(Error == std::format("element 1: \"{}\" is not one of Near, Middle, Far", Name));
		CHECK(Object->Spacings == std::vector<ETestSpacedEnum>{ETestSpacedEnum::Near});
	}

	TEST_CASE("The names of an enum with gaps are in the order of its values, and no number names one")
	{
		const std::vector<std::string_view> SpacedNames = {"Near", "Middle", "Far"};
		CHECK(std::ranges::equal(FindSpacedProperty("Spacing").GetValueNames(), SpacedNames));
		CHECK(FindSpacedProperty("Spacing").GetTypeName() == "ETestSpacedEnum");

		// Each line is found by its value, and every number between and beyond the values by none.
		for (uint8 Number = 0; Number <= 12; ++Number)
		{
			INFO("Number: ", static_cast<int32>(Number));
			const ETestSpacedEnum Value = static_cast<ETestSpacedEnum>(Number);
			std::size_t Expected = 3;
			if (Number == 0)
			{
				Expected = 0;
			}
			else if (Number == 5)
			{
				Expected = 1;
			}
			else if (Number == 9)
			{
				Expected = 2;
			}
			CHECK(FindEnumValueIndex(Value) == Expected);
			CHECK(HasEnumValueName(Value) == (Expected < 3));
		}
	}

	TEST_CASE("Saving a value of an enum with gaps that has no name is a fatal error, and the values around it save")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		WTestSpacedObject* const Object = NewObject<WTestSpacedObject>();

		// Every number that lies between two values, or beyond the last.
		for (const uint8 Number : std::array<uint8, 7>{1, 3, 4, 6, 8, 10, 255})
		{
			INFO("Number: ", static_cast<int32>(Number));
			Object->Spacing = static_cast<ETestSpacedEnum>(Number);
			CHECK_THROWS_AS(ExportSpaced(*Object, "Spacing"), FFatalErrorException);
		}
		CHECK(HasLoggedText(Capture,
			"ETestSpacedEnum has no name for its value 3, which therefore cannot be saved: give it one in "
			"TEnumNames<ETestSpacedEnum>"));

		// In a list too.
		Object->Spacing = ETestSpacedEnum::Near;
		Object->Spacings = {ETestSpacedEnum::Far, static_cast<ETestSpacedEnum>(3)};
		CHECK_THROWS_AS(ExportSpaced(*Object, "Spacings"), FFatalErrorException);

		// The first and the last value, and the one between, save.
		Object->Spacings = {ETestSpacedEnum::Near, ETestSpacedEnum::Middle, ETestSpacedEnum::Far};
		CHECK(ExportSpaced(*Object, "Spacings") == MakeNameArray({"Near", "Middle", "Far"}));
	}

	TEST_CASE("An enum that declares gaps may have values below zero, which are saved and read by name")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		WTestSpacedObject* const Object = NewObject<WTestSpacedObject>();
		std::string Error;

		CHECK(ExportSpaced(*Object, "Height") == FJsonValue("Level"));
		Object->Height = ETestBelowZeroEnum::Under;
		CHECK(ExportSpaced(*Object, "Height") == FJsonValue("Under"));
		Object->Height = ETestBelowZeroEnum::Over;
		CHECK(ExportSpaced(*Object, "Height") == FJsonValue("Over"));

		CHECK(ImportSpaced(*Object, "Height", FJsonValue("Under"), Error));
		CHECK(Object->Height == ETestBelowZeroEnum::Under);
		CHECK_FALSE(ImportSpaced(*Object, "Height", FJsonValue("-3"), Error));
		CHECK(Error == "\"-3\" is not one of Under, Level, Over");
		CHECK(Object->Height == ETestBelowZeroEnum::Under);

		for (const int8 Number : std::array<int8, 8>{-128, -4, -2, -1, 1, 6, 8, 127})
		{
			INFO("Number: ", static_cast<int32>(Number));
			Object->Height = static_cast<ETestBelowZeroEnum>(Number);
			CHECK_THROWS_AS(ExportSpaced(*Object, "Height"), FFatalErrorException);
		}
	}

	TEST_CASE("An enum that declares gaps is held to values that increase, and every other to the values 0, 1, 2")
	{
		CHECK(THasEnumGaps<ETestSpacedEnum>);
		CHECK(THasEnumGaps<ETestBelowZeroEnum>);
		CHECK(THasEnumGaps<EKey>);
		CHECK_FALSE(THasEnumGaps<ETestPace>);
		CHECK_FALSE(THasEnumGaps<ETestNoGapsEnum>);
		CHECK_FALSE(THasEnumGaps<ETestGappedEnum>);
		CHECK_FALSE(THasEnumGaps<EMouseButton>);

		CHECK(AreEnumValuesIncreasing<ETestSpacedEnum>());
		CHECK(AreEnumValuesIncreasing<ETestBelowZeroEnum>());
		CHECK(AreEnumValuesIncreasing<EKey>());
		CHECK(AreEnumValuesLawful<ETestSpacedEnum>());
		CHECK(AreEnumValuesLawful<ETestBelowZeroEnum>());
		CHECK(AreEnumValuesLawful<EKey>());

		// Values out of order, a value twice and no value at all each break the rule of increasing values.
		CHECK_FALSE(AreEnumValuesIncreasing<ETestUnorderedGapsEnum>());
		CHECK_FALSE(AreEnumValuesLawful<ETestUnorderedGapsEnum>());
		CHECK_FALSE(AreEnumValuesIncreasing<ETestRepeatedGapsEnum>());
		CHECK_FALSE(AreEnumValuesLawful<ETestRepeatedGapsEnum>());
		CHECK_FALSE(AreEnumValuesIncreasing<ETestEmptyGapsEnum>());
		CHECK_FALSE(AreEnumValuesLawful<ETestEmptyGapsEnum>());
		// The two of them that are names of their own are not mistaken for another rule.
		CHECK(AreEnumNamesGiven<ETestRepeatedGapsEnum>());
		CHECK(AreEnumNamesDistinct<ETestRepeatedGapsEnum>());

		// An enum that declares nothing, or declares no gaps, is held to 0, 1, 2: a value left out, or one below zero,
		// still breaks it although its values increase.
		CHECK(AreEnumValuesIncreasing<ETestGappedEnum>());
		CHECK_FALSE(AreEnumValuesLawful<ETestGappedEnum>());
		CHECK(AreEnumValuesIncreasing<ETestNegativeEnum>());
		CHECK_FALSE(AreEnumValuesLawful<ETestNegativeEnum>());
		CHECK(AreEnumValuesLawful<ETestNoGapsEnum>());
		CHECK(AreEnumValuesLawful<ETestPace>());
		CHECK(AreEnumValuesLawful<EMouseButton>());
	}

	TEST_CASE("The enums of the engine that have no gaps are saved and read as before, to the letter")
	{
		using FMotionTraits = TPropertyValueTraits<EBodyMotion>;
		CHECK(FMotionTraits::ToJson(EBodyMotion::Static) == FJsonValue("Static"));
		CHECK(FMotionTraits::ToJson(EBodyMotion::Dynamic) == FJsonValue("Dynamic"));
		CHECK(FMotionTraits::ToJson(EBodyMotion::Kinematic) == FJsonValue("Kinematic"));
		CHECK(FMotionTraits::ListValueNames() == "Static, Dynamic, Kinematic");

		EBodyMotion Motion = EBodyMotion::Static;
		std::string Error;
		CHECK(FMotionTraits::FromJson(FJsonValue("Kinematic"), Motion, Error));
		CHECK(Motion == EBodyMotion::Kinematic);
		CHECK_FALSE(FMotionTraits::FromJson(FJsonValue("Flying"), Motion, Error));
		CHECK(Error == "\"Flying\" is not one of Static, Dynamic, Kinematic");
		CHECK_FALSE(FMotionTraits::FromJson(FJsonValue(1), Motion, Error));
		CHECK(Error == "expected one of Static, Dynamic, Kinematic but found a number");
		CHECK(Motion == EBodyMotion::Kinematic);

		using FRuleTraits = TPropertyValueTraits<ETransformRule>;
		CHECK(FRuleTraits::TypeName == "ETransformRule");
		CHECK(FRuleTraits::ToJson(ETransformRule::KeepRelative) == FJsonValue("KeepRelative"));
		CHECK(FRuleTraits::ToJson(ETransformRule::KeepWorld) == FJsonValue("KeepWorld"));
		ETransformRule Rule = ETransformRule::KeepRelative;
		CHECK(FRuleTraits::FromJson(FJsonValue("KeepWorld"), Rule, Error));
		CHECK(Rule == ETransformRule::KeepWorld);
		CHECK_FALSE(FRuleTraits::FromJson(FJsonValue("KeepBoth"), Rule, Error));
		CHECK(Error == "\"KeepBoth\" is not one of KeepRelative, KeepWorld");
		CHECK(Rule == ETransformRule::KeepWorld);

		const FScopedLogCapture Capture;
		CHECK_THROWS_AS(FMotionTraits::ToJson(static_cast<EBodyMotion>(3)), FFatalErrorException);
		CHECK_THROWS_AS(FRuleTraits::ToJson(static_cast<ETransformRule>(2)), FFatalErrorException);
	}
}
