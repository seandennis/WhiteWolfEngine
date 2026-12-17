#include "Reflection/EnumNames.h"

#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Reflection/ArrayProperty.h"
#include "Reflection/EnumValueName.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyValueTraits.h"
#include "Reflection/TestEnumProperties.h"
#include "Reflection/TestReflectionObjects.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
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
