#include "Input/Key.h"

#include "Input/MouseButton.h"
#include "Input/TestInputObjects.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"
#include "Reflection/Property.h"
#include "Reflection/PropertyValueTraits.h"
#include "Reflection/TestReflectionObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** A key, its name and the code that it has, written out once here against the enum. */
	struct FKeyLine
	{
		EKey Key = EKey::Unknown;
		std::string_view Name;
		int32 Code = 0;
	};

	/** Every key that has a name, Unknown first, in the order of their codes. */
	constexpr std::array<FKeyLine, 100> KeyLines{{
		{EKey::Unknown, "Unknown", 0},
		{EKey::Space, "Space", 32},
		{EKey::Apostrophe, "Apostrophe", 39},
		{EKey::Comma, "Comma", 44},
		{EKey::Minus, "Minus", 45},
		{EKey::Period, "Period", 46},
		{EKey::Slash, "Slash", 47},
		{EKey::Zero, "Zero", 48},
		{EKey::One, "One", 49},
		{EKey::Two, "Two", 50},
		{EKey::Three, "Three", 51},
		{EKey::Four, "Four", 52},
		{EKey::Five, "Five", 53},
		{EKey::Six, "Six", 54},
		{EKey::Seven, "Seven", 55},
		{EKey::Eight, "Eight", 56},
		{EKey::Nine, "Nine", 57},
		{EKey::Semicolon, "Semicolon", 59},
		{EKey::Equal, "Equal", 61},
		{EKey::A, "A", 65},
		{EKey::B, "B", 66},
		{EKey::C, "C", 67},
		{EKey::D, "D", 68},
		{EKey::E, "E", 69},
		{EKey::F, "F", 70},
		{EKey::G, "G", 71},
		{EKey::H, "H", 72},
		{EKey::I, "I", 73},
		{EKey::J, "J", 74},
		{EKey::K, "K", 75},
		{EKey::L, "L", 76},
		{EKey::M, "M", 77},
		{EKey::N, "N", 78},
		{EKey::O, "O", 79},
		{EKey::P, "P", 80},
		{EKey::Q, "Q", 81},
		{EKey::R, "R", 82},
		{EKey::S, "S", 83},
		{EKey::T, "T", 84},
		{EKey::U, "U", 85},
		{EKey::V, "V", 86},
		{EKey::W, "W", 87},
		{EKey::X, "X", 88},
		{EKey::Y, "Y", 89},
		{EKey::Z, "Z", 90},
		{EKey::LeftBracket, "LeftBracket", 91},
		{EKey::Backslash, "Backslash", 92},
		{EKey::RightBracket, "RightBracket", 93},
		{EKey::GraveAccent, "GraveAccent", 96},
		{EKey::Escape, "Escape", 256},
		{EKey::Enter, "Enter", 257},
		{EKey::Tab, "Tab", 258},
		{EKey::Backspace, "Backspace", 259},
		{EKey::Insert, "Insert", 260},
		{EKey::Delete, "Delete", 261},
		{EKey::Right, "Right", 262},
		{EKey::Left, "Left", 263},
		{EKey::Down, "Down", 264},
		{EKey::Up, "Up", 265},
		{EKey::PageUp, "PageUp", 266},
		{EKey::PageDown, "PageDown", 267},
		{EKey::Home, "Home", 268},
		{EKey::End, "End", 269},
		{EKey::CapsLock, "CapsLock", 280},
		{EKey::F1, "F1", 290},
		{EKey::F2, "F2", 291},
		{EKey::F3, "F3", 292},
		{EKey::F4, "F4", 293},
		{EKey::F5, "F5", 294},
		{EKey::F6, "F6", 295},
		{EKey::F7, "F7", 296},
		{EKey::F8, "F8", 297},
		{EKey::F9, "F9", 298},
		{EKey::F10, "F10", 299},
		{EKey::F11, "F11", 300},
		{EKey::F12, "F12", 301},
		{EKey::Numpad0, "Numpad0", 320},
		{EKey::Numpad1, "Numpad1", 321},
		{EKey::Numpad2, "Numpad2", 322},
		{EKey::Numpad3, "Numpad3", 323},
		{EKey::Numpad4, "Numpad4", 324},
		{EKey::Numpad5, "Numpad5", 325},
		{EKey::Numpad6, "Numpad6", 326},
		{EKey::Numpad7, "Numpad7", 327},
		{EKey::Numpad8, "Numpad8", 328},
		{EKey::Numpad9, "Numpad9", 329},
		{EKey::NumpadDecimal, "NumpadDecimal", 330},
		{EKey::NumpadDivide, "NumpadDivide", 331},
		{EKey::NumpadMultiply, "NumpadMultiply", 332},
		{EKey::NumpadSubtract, "NumpadSubtract", 333},
		{EKey::NumpadAdd, "NumpadAdd", 334},
		{EKey::NumpadEnter, "NumpadEnter", 335},
		{EKey::LeftShift, "LeftShift", 340},
		{EKey::LeftControl, "LeftControl", 341},
		{EKey::LeftAlt, "LeftAlt", 342},
		{EKey::LeftSuper, "LeftSuper", 343},
		{EKey::RightShift, "RightShift", 344},
		{EKey::RightControl, "RightControl", 345},
		{EKey::RightAlt, "RightAlt", 346},
		{EKey::RightSuper, "RightSuper", 347},
	}};

	/** Every mouse button, by its name in the code. */
	constexpr std::array<std::string_view, 5> ButtonNames = {"Left", "Right", "Middle", "Extra1", "Extra2"};

	const FProperty& FindInputProperty(std::string_view Name)
	{
		const FProperty* const Property = WTestInputObject::StaticClass()->FindProperty(Name);
		REQUIRE(Property != nullptr);
		return *Property;
	}

	/** Returns the property Name of Object as it is saved. */
	FJsonValue ExportInput(const WTestInputObject& Object, std::string_view Name)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindInputProperty(Name);
		return Property.ExportJson(Property.GetValuePtr(&Object), Context);
	}

	/** Reads Json into the property Name of Object and returns whether it could. */
	bool ImportInput(WTestInputObject& Object, std::string_view Name, const FJsonValue& Json, std::string& OutError)
	{
		FTestPropertyJsonContext Context;
		const FProperty& Property = FindInputProperty(Name);
		return Property.ImportJson(Property.GetValuePtr(&Object), Json, Context, OutError);
	}

	/** Returns the names of the keys of KeyLines, with a comma between two. */
	std::string ListKeyNames()
	{
		std::string List;
		for (const FKeyLine& Line : KeyLines)
		{
			if (!List.empty())
			{
				List += ", ";
			}
			List += Line.Name;
		}
		return List;
	}
}

TEST_SUITE("TEnumNames<EKey>")
{
	TEST_CASE("Every key has its name in the code, Unknown first, in the order of their codes")
	{
		REQUIRE(std::size(TEnumNames<EKey>::Values) == KeyLines.size());
		CHECK(TEnumNames<EKey>::TypeName == "EKey");
		CHECK(THasEnumGaps<EKey>);
		for (std::size_t Index = 0; Index < KeyLines.size(); ++Index)
		{
			const FKeyLine& Line = KeyLines[Index];
			INFO("Key: ", Line.Name);
			CHECK(static_cast<int32>(Line.Key) == Line.Code);
			CHECK(TEnumNames<EKey>::Values[Index].Value == Line.Key);
			CHECK(TEnumNames<EKey>::Values[Index].Name == Line.Name);
			CHECK(FindEnumValueIndex(Line.Key) == Index);
			CHECK(TPropertyValueTraits<EKey>::ToJson(Line.Key) == FJsonValue(Line.Name));

			EKey Read = EKey::Last;
			std::string Error;
			CHECK(TPropertyValueTraits<EKey>::FromJson(FJsonValue(Line.Name), Read, Error));
			CHECK(Read == Line.Key);
		}
	}

	TEST_CASE("The codes from 0 to Last that have no name are exactly the gaps between the keys, and Last")
	{
		int32 UnnamedCount = 0;
		for (int32 Code = 0; Code <= static_cast<int32>(EKey::Last); ++Code)
		{
			INFO("Code: ", Code);
			const bool bIsKey =
				std::ranges::any_of(KeyLines, [Code](const FKeyLine& Line) { return Line.Code == Code; });
			CHECK(HasEnumValueName(static_cast<EKey>(Code)) == bIsKey);
			if (!bIsKey)
			{
				++UnnamedCount;
			}
		}
		CHECK(UnnamedCount == static_cast<int32>(EKey::Last) + 1 - static_cast<int32>(KeyLines.size()));
		CHECK_FALSE(HasEnumValueName(EKey::Last));
		CHECK(HasEnumValueName(EKey::Unknown));
	}

	TEST_CASE("A property of a key is saved and read by name, Unknown among them, alone and in a list")
	{
		const FScopedObjectTest ObjectTest;
		WTestInputObject* const Object = NewObject<WTestInputObject>();
		std::string Error;

		// A key that nothing has chosen yet is saved, as the editor saves a scene after every command.
		CHECK(ExportInput(*Object, "Key") == FJsonValue("Unknown"));
		CHECK(ImportInput(*Object, "Key", FJsonValue("Space"), Error));
		CHECK(Object->Key == EKey::Space);
		CHECK(ExportInput(*Object, "Key") == FJsonValue("Space"));
		CHECK(ImportInput(*Object, "Key", FJsonValue("RightSuper"), Error));
		CHECK(Object->Key == EKey::RightSuper);
		CHECK(ImportInput(*Object, "Key", FJsonValue("Unknown"), Error));
		CHECK(Object->Key == EKey::Unknown);

		FJsonValue Keys = FJsonValue::MakeArray();
		Keys.AddElement("W");
		Keys.AddElement("Unknown");
		Keys.AddElement("F12");
		CHECK(ImportInput(*Object, "Keys", Keys, Error));
		const std::vector<EKey> Expected = {EKey::W, EKey::Unknown, EKey::F12};
		CHECK(Object->Keys == Expected);
		CHECK(ExportInput(*Object, "Keys") == Keys);
		CHECK(Error.empty());

		// The list of names that the editor shows goes by the lines of the names, never by the codes.
		const std::span<const std::string_view> Names = FindInputProperty("Key").GetValueNames();
		REQUIRE(Names.size() == KeyLines.size());
		CHECK(Names.front() == "Unknown");
		CHECK(Names[1] == "Space");
		CHECK(Names.back() == "RightSuper");
	}

	TEST_CASE("A name that no key has is refused with the names there are, and the key is kept")
	{
		const FScopedObjectTest ObjectTest;
		WTestInputObject* const Object = NewObject<WTestInputObject>();
		Object->Key = EKey::Enter;
		std::string Name;

		SUBCASE("A name of no key")
		{
			Name = "Jump";
		}
		SUBCASE("Last, which is no key")
		{
			Name = "Last";
		}
		SUBCASE("The code of a key")
		{
			Name = "32";
		}
		SUBCASE("A key in other capitals")
		{
			Name = "space";
		}

		std::string Error;
		CHECK_FALSE(ImportInput(*Object, "Key", FJsonValue(Name), Error));
		CHECK(Error == "\"" + Name + "\" is not one of " + ListKeyNames());
		CHECK(Object->Key == EKey::Enter);
	}

	TEST_CASE("Saving Last or a code between two keys is a mistake in the code, and a fatal error")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		WTestInputObject* const Object = NewObject<WTestInputObject>();

		for (const int32 Code : {static_cast<int32>(EKey::Last), 33, 1, 31, 58, 255, 349, 65535})
		{
			INFO("Code: ", Code);
			Object->Key = static_cast<EKey>(Code);
			CHECK_THROWS_AS(ExportInput(*Object, "Key"), FFatalErrorException);
		}
	}
}

TEST_SUITE("TEnumNames<EMouseButton>")
{
	TEST_CASE("Every mouse button has its name in the code, and the codes after the last button have none")
	{
		REQUIRE(std::size(TEnumNames<EMouseButton>::Values) == ButtonNames.size());
		CHECK(TEnumNames<EMouseButton>::TypeName == "EMouseButton");
		CHECK_FALSE(THasEnumGaps<EMouseButton>);
		for (std::size_t Index = 0; Index < ButtonNames.size(); ++Index)
		{
			const EMouseButton Button = static_cast<EMouseButton>(Index);
			INFO("Button: ", ButtonNames[Index]);
			CHECK(TEnumNames<EMouseButton>::Values[Index].Value == Button);
			CHECK(TEnumNames<EMouseButton>::Values[Index].Name == ButtonNames[Index]);
			CHECK(TPropertyValueTraits<EMouseButton>::ToJson(Button) == FJsonValue(ButtonNames[Index]));
		}
		CHECK(static_cast<int32>(EMouseButton::Extra2) == 4);

		CHECK_FALSE(HasEnumValueName(static_cast<EMouseButton>(5)));
		CHECK_FALSE(HasEnumValueName(static_cast<EMouseButton>(6)));
		CHECK_FALSE(HasEnumValueName(EMouseButton::Last));
	}

	TEST_CASE("A property of a mouse button is saved and read by name, and a name of no button is refused")
	{
		const FScopedObjectTest ObjectTest;
		WTestInputObject* const Object = NewObject<WTestInputObject>();
		std::string Error;

		CHECK(ExportInput(*Object, "Button") == FJsonValue("Left"));
		CHECK(ImportInput(*Object, "Button", FJsonValue("Extra2"), Error));
		CHECK(Object->Button == EMouseButton::Extra2);
		CHECK(ExportInput(*Object, "Button") == FJsonValue("Extra2"));

		CHECK_FALSE(ImportInput(*Object, "Button", FJsonValue("Last"), Error));
		CHECK(Error == "\"Last\" is not one of Left, Right, Middle, Extra1, Extra2");
		CHECK(Object->Button == EMouseButton::Extra2);
	}

	TEST_CASE("Saving a code after the last button, or Last, is a mistake in the code, and a fatal error")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedLogCapture Capture;
		WTestInputObject* const Object = NewObject<WTestInputObject>();

		for (const int32 Code : {5, 6, static_cast<int32>(EMouseButton::Last)})
		{
			INFO("Code: ", Code);
			Object->Button = static_cast<EMouseButton>(Code);
			CHECK_THROWS_AS(ExportInput(*Object, "Button"), FFatalErrorException);
		}
	}
}
