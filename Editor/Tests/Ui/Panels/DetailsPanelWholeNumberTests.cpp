#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Ui/Panels/TestWholeNumbers.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <array>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// The rows of whole numbers in the Details panel, typed into and dragged as a person does, through FEditorUi.

namespace
{
	constexpr int32 SurfaceWidth = 1280;
	// High enough for every row of the gadget (WEditorTestGadgetComponent).
	constexpr int32 SurfaceHeight = 1600;

	/** How many frames are longer than the time within which two presses at one place are a double click. */
	constexpr int32 DoubleClickPauseFrameCount = 30;

	/** Returns the name of the widget of a property of a component, or of a part of it. */
	std::string Row(int64 ComponentId, std::string_view Property)
	{
		return std::format("Details/{}/{}", ComponentId, Property);
	}

	/** Makes a text field of a number that is otherwise dragged, with all of its text selected. */
	void OpenField(FEditorUiTest& Test, const std::string& ItemName)
	{
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Click(ItemName);
		Test.SetKeyDown(EKey::LeftControl, false);
	}

	/** Types a text into a number's field in place of what is in it, and Enter. */
	void TypeNumber(FEditorUiTest& Test, const std::string& ItemName, std::string_view Text)
	{
		OpenField(Test, ItemName);
		Test.Type(Text);
		Test.PressKey(EKey::Enter);
	}

	/** Adds a component of a class to a new entity that is selected, and returns the component's identifier. */
	template <typename ComponentClass>
	int64 AddSelectedComponent(FEditorUiTest& Test)
	{
		WEntity* const Entity = Test.Editor.GetScene().CreateEntity("Counter");
		const int64 ComponentId = Entity->AddComponent<ComponentClass>()->GetId();
		Test.Editor.SetSelection({Entity->GetId()});
		// A command, so that the history has seen the component and counts only what the rows do.
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", "Seen");
		REQUIRE(Test.Editor.ExecuteCommand("Entity.Create", Arguments).HasSucceeded());
		Test.DrawFrames(3);
		return ComponentId;
	}

	/** Returns the component with an identifier, as it is in the editor's scene now. */
	template <typename ComponentClass>
	const ComponentClass& GetComponent(const FEditorUiTest& Test, int64 ComponentId)
	{
		const ComponentClass* const Component =
			Cast<ComponentClass>(Test.Editor.GetScene().FindComponentById(ComponentId));
		REQUIRE(Component != nullptr);
		return *Component;
	}

	/** Returns the names of the steps that can be undone, the newest first. */
	std::vector<std::string> GetSteps(const FEditorUiTest& Test)
	{
		return Test.Editor.GetHistory().GetUndoStepNames();
	}

	/** A property of WEditorTestWholeNumbersComponent, and the ends of its type, as text. */
	struct FWholeNumberRow
	{
		std::string_view Property;

		/** What the step of the history is called that a change of the property is. */
		std::string_view StepName;

		std::string Lowest;
		std::string Highest;

		/** Returns the number that a component has. */
		std::string (*Read)(const WEditorTestWholeNumbersComponent&) = nullptr;
	};

	/** Describes the row of the property that Member points to. */
	template <auto Member>
	FWholeNumberRow MakeWholeNumberRow(std::string_view Property, std::string_view StepName)
	{
		using NumberType =
			std::remove_cvref_t<decltype(std::declval<const WEditorTestWholeNumbersComponent&>().*Member)>;
		return {Property,
			StepName,
			std::to_string(std::numeric_limits<NumberType>::min()),
			std::to_string(std::numeric_limits<NumberType>::max()),
			[](const WEditorTestWholeNumbersComponent& Component)
			{
				return std::to_string(Component.*Member);
			}};
	}

	/** Returns a row for each of the eight types of whole numbers that a property can have. */
	std::array<FWholeNumberRow, 8> MakeWholeNumberRows()
	{
		using FNumbers = WEditorTestWholeNumbersComponent;
		return {MakeWholeNumberRow<&FNumbers::SignedByte>("SignedByte", "Set Signed Byte"),
			MakeWholeNumberRow<&FNumbers::SignedShort>("SignedShort", "Set Signed Short"),
			MakeWholeNumberRow<&FNumbers::SignedWord>("SignedWord", "Set Signed Word"),
			MakeWholeNumberRow<&FNumbers::SignedLong>("SignedLong", "Set Signed Long"),
			MakeWholeNumberRow<&FNumbers::UnsignedByte>("UnsignedByte", "Set Unsigned Byte"),
			MakeWholeNumberRow<&FNumbers::UnsignedShort>("UnsignedShort", "Set Unsigned Short"),
			MakeWholeNumberRow<&FNumbers::UnsignedWord>("UnsignedWord", "Set Unsigned Word"),
			MakeWholeNumberRow<&FNumbers::UnsignedLong>("UnsignedLong", "Set Unsigned Long")};
	}
}

TEST_SUITE("FDetailsPanel whole numbers")
{
	TEST_CASE("A whole number typed beyond the range of its type is taken as the end that it is beyond")
	{
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);
		const int64 Id = AddSelectedComponent<WEditorTestWholeNumbersComponent>(Test);
		const std::string ThirtyDigits(30, '9');
		std::vector<std::string> Steps = GetSteps(Test);

		for (const FWholeNumberRow& Number : MakeWholeNumberRows())
		{
			CAPTURE(std::string(Number.Property));
			const std::string Item = Row(Id, Number.Property);

			TypeNumber(Test, Item, ThirtyDigits);
			CHECK(Number.Read(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id)) == Number.Highest);
			Steps.emplace(Steps.begin(), Number.StepName);
			CHECK(GetSteps(Test) == Steps);

			TypeNumber(Test, Item, "-" + ThirtyDigits);
			CHECK(Number.Read(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id)) == Number.Lowest);
			Steps.emplace(Steps.begin(), Number.StepName);
			CHECK(GetSteps(Test) == Steps);
			CHECK_FALSE(Test.Editor.IsStepOpen());
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A number longer than its field is read as the field holds it")
	{
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);
		const int64 Id = AddSelectedComponent<WEditorTestWholeNumbersComponent>(Test);

		// The field takes 31 characters: the point and the digit after it are typed and never in it.
		TypeNumber(Test, Row(Id, "SignedLong"), std::string(31, '9') + ".5");

		CHECK(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id).SignedLong == std::numeric_limits<int64>::max());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A text that is no whole number leaves a whole number as it was and makes no step")
	{
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);
		const int64 Id = AddSelectedComponent<WEditorTestWholeNumbersComponent>(Test);
		const std::vector<std::string> Steps = GetSteps(Test);

		for (const FWholeNumberRow& Number : MakeWholeNumberRows())
		{
			CAPTURE(std::string(Number.Property));
			const std::string Item = Row(Id, Number.Property);
			for (const char* const Text : {"2.9", "7abc", "1e3", "-"})
			{
				CAPTURE(Text);
				TypeNumber(Test, Item, Text);
				CHECK(Number.Read(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id)) == "5");
			}

			// An empty text: all of what the field has is taken away.
			OpenField(Test, Item);
			Test.PressKey(EKey::A, {EKey::LeftControl});
			Test.PressKey(EKey::Delete);
			Test.PressKey(EKey::Enter);
			CHECK(Number.Read(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id)) == "5");
		}
		CHECK(GetSteps(Test) == Steps);
		CHECK_FALSE(Test.Editor.IsStepOpen());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A whole number is taken once the user is done with its text")
	{
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);
		const int64 Id = AddSelectedComponent<WEditorTestWholeNumbersComponent>(Test);
		const auto GetNumbers = [&Test, Id]() -> const WEditorTestWholeNumbersComponent&
		{
			return GetComponent<WEditorTestWholeNumbersComponent>(Test, Id);
		};

		OpenField(Test, Row(Id, "SignedShort"));
		Test.Type("12");
		CHECK(GetNumbers().SignedShort == 5);
		Test.PressKey(EKey::Escape);
		CHECK(GetNumbers().SignedShort == 5);

		TypeNumber(Test, Row(Id, "SignedShort"), "12");
		CHECK(GetNumbers().SignedShort == 12);

		// A click on the row above, whose field is laid out before the one that is left.
		OpenField(Test, Row(Id, "SignedShort"));
		Test.Type("13");
		CHECK(GetNumbers().SignedShort == 12);
		OpenField(Test, Row(Id, "SignedByte"));
		CHECK(GetNumbers().SignedShort == 13);
		CHECK(GetNumbers().SignedByte == 5);
		Test.PressKey(EKey::Escape);

		// Tab goes on to the field of the row below, as this row is as it began and has no arrow to put it back.
		OpenField(Test, Row(Id, "UnsignedByte"));
		Test.Type("14");
		CHECK(GetNumbers().UnsignedByte == 5);
		Test.PressKey(EKey::Tab);
		CHECK(GetNumbers().UnsignedByte == 14);
		Test.Type("15");
		CHECK(GetNumbers().UnsignedShort == 5);
		Test.PressKey(EKey::Enter);
		CHECK(GetNumbers().UnsignedShort == 15);
		CHECK(GetNumbers().UnsignedByte == 14);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A part of a sector and an element of a list are typed by the same rules")
	{
		const std::string ThirtyDigits(30, '9');
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);

		const int64 Gadget = AddSelectedComponent<WEditorTestGadgetComponent>(Test);
		TypeNumber(Test, Row(Gadget, "Home/X"), ThirtyDigits);
		CHECK(GetComponent<WEditorTestGadgetComponent>(Test, Gadget).Home.X == std::numeric_limits<int64>::max());
		TypeNumber(Test, Row(Gadget, "Home/X"), "2.5");
		CHECK(GetComponent<WEditorTestGadgetComponent>(Test, Gadget).Home.X == std::numeric_limits<int64>::max());

		const int64 Board = AddSelectedComponent<WEditorTestComponent>(Test);
		Test.Click(Row(Board, "Scores/Add"));
		TypeNumber(Test, Row(Board, "Scores/0"), ThirtyDigits);
		const std::vector<int32> Highest = {std::numeric_limits<int32>::max()};
		CHECK(GetComponent<WEditorTestComponent>(Test, Board).Scores == Highest);
		TypeNumber(Test, Row(Board, "Scores/0"), "2.5");
		CHECK(GetComponent<WEditorTestComponent>(Test, Board).Scores == Highest);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A whole number that is dragged stops at the ends of its type")
	{
		FEditorUiTest Test(SurfaceWidth, SurfaceHeight);
		const int64 Id = AddSelectedComponent<WEditorTestWholeNumbersComponent>(Test);
		const std::string Item = Row(Id, "SignedByte");

		// A drag moves a whole number by one for every five pixels: by twelve, where seven or eight are left. A press
		// soon after the click that opened the field would open it again.
		TypeNumber(Test, Item, "120");
		REQUIRE(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id).SignedByte == 120);
		std::vector<std::string> Steps = GetSteps(Test);
		Test.DrawFrames(DoubleClickPauseFrameCount);
		Test.DragBy(Item, FVector2D(60.0, 0.0));
		CHECK(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id).SignedByte == 127);
		Steps.emplace(Steps.begin(), "Set Signed Byte");
		CHECK(GetSteps(Test) == Steps);

		TypeNumber(Test, Item, "-120");
		REQUIRE(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id).SignedByte == -120);
		Steps = GetSteps(Test);
		Test.DrawFrames(DoubleClickPauseFrameCount);
		Test.DragBy(Item, FVector2D(-60.0, 0.0));
		CHECK(GetComponent<WEditorTestWholeNumbersComponent>(Test, Id).SignedByte == -128);
		Steps.emplace(Steps.begin(), "Set Signed Byte");
		CHECK(GetSteps(Test) == Steps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
