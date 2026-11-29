#include "Ui/UiInput.h"

#include "Core/Utf8.h"
#include "Input/FileDrop.h"
#include "Input/InputEvent.h"
#include "Input/InputState.h"
#include "Input/Key.h"
#include "Input/KeyboardEvent.h"
#include "Input/MouseButton.h"
#include "Math/Vector.h"
#include "Ui/ImGuiLibrary.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

namespace
{
	/** A key of the engine and the key of Dear ImGui that it is. */
	struct FKeyPair
	{
		EKey Key;
		ImGuiKey UiKey;
	};

	constexpr std::array KeyPairs = {
		FKeyPair{EKey::Space, ImGuiKey_Space},
		FKeyPair{EKey::Apostrophe, ImGuiKey_Apostrophe},
		FKeyPair{EKey::Comma, ImGuiKey_Comma},
		FKeyPair{EKey::Minus, ImGuiKey_Minus},
		FKeyPair{EKey::Period, ImGuiKey_Period},
		FKeyPair{EKey::Slash, ImGuiKey_Slash},
		FKeyPair{EKey::Zero, ImGuiKey_0},
		FKeyPair{EKey::One, ImGuiKey_1},
		FKeyPair{EKey::Two, ImGuiKey_2},
		FKeyPair{EKey::Three, ImGuiKey_3},
		FKeyPair{EKey::Four, ImGuiKey_4},
		FKeyPair{EKey::Five, ImGuiKey_5},
		FKeyPair{EKey::Six, ImGuiKey_6},
		FKeyPair{EKey::Seven, ImGuiKey_7},
		FKeyPair{EKey::Eight, ImGuiKey_8},
		FKeyPair{EKey::Nine, ImGuiKey_9},
		FKeyPair{EKey::Semicolon, ImGuiKey_Semicolon},
		FKeyPair{EKey::Equal, ImGuiKey_Equal},
		FKeyPair{EKey::A, ImGuiKey_A},
		FKeyPair{EKey::B, ImGuiKey_B},
		FKeyPair{EKey::C, ImGuiKey_C},
		FKeyPair{EKey::D, ImGuiKey_D},
		FKeyPair{EKey::E, ImGuiKey_E},
		FKeyPair{EKey::F, ImGuiKey_F},
		FKeyPair{EKey::G, ImGuiKey_G},
		FKeyPair{EKey::H, ImGuiKey_H},
		FKeyPair{EKey::I, ImGuiKey_I},
		FKeyPair{EKey::J, ImGuiKey_J},
		FKeyPair{EKey::K, ImGuiKey_K},
		FKeyPair{EKey::L, ImGuiKey_L},
		FKeyPair{EKey::M, ImGuiKey_M},
		FKeyPair{EKey::N, ImGuiKey_N},
		FKeyPair{EKey::O, ImGuiKey_O},
		FKeyPair{EKey::P, ImGuiKey_P},
		FKeyPair{EKey::Q, ImGuiKey_Q},
		FKeyPair{EKey::R, ImGuiKey_R},
		FKeyPair{EKey::S, ImGuiKey_S},
		FKeyPair{EKey::T, ImGuiKey_T},
		FKeyPair{EKey::U, ImGuiKey_U},
		FKeyPair{EKey::V, ImGuiKey_V},
		FKeyPair{EKey::W, ImGuiKey_W},
		FKeyPair{EKey::X, ImGuiKey_X},
		FKeyPair{EKey::Y, ImGuiKey_Y},
		FKeyPair{EKey::Z, ImGuiKey_Z},
		FKeyPair{EKey::LeftBracket, ImGuiKey_LeftBracket},
		FKeyPair{EKey::Backslash, ImGuiKey_Backslash},
		FKeyPair{EKey::RightBracket, ImGuiKey_RightBracket},
		FKeyPair{EKey::GraveAccent, ImGuiKey_GraveAccent},
		FKeyPair{EKey::Escape, ImGuiKey_Escape},
		FKeyPair{EKey::Enter, ImGuiKey_Enter},
		FKeyPair{EKey::Tab, ImGuiKey_Tab},
		FKeyPair{EKey::Backspace, ImGuiKey_Backspace},
		FKeyPair{EKey::Insert, ImGuiKey_Insert},
		FKeyPair{EKey::Delete, ImGuiKey_Delete},
		FKeyPair{EKey::Right, ImGuiKey_RightArrow},
		FKeyPair{EKey::Left, ImGuiKey_LeftArrow},
		FKeyPair{EKey::Down, ImGuiKey_DownArrow},
		FKeyPair{EKey::Up, ImGuiKey_UpArrow},
		FKeyPair{EKey::PageUp, ImGuiKey_PageUp},
		FKeyPair{EKey::PageDown, ImGuiKey_PageDown},
		FKeyPair{EKey::Home, ImGuiKey_Home},
		FKeyPair{EKey::End, ImGuiKey_End},
		FKeyPair{EKey::CapsLock, ImGuiKey_CapsLock},
		FKeyPair{EKey::F1, ImGuiKey_F1},
		FKeyPair{EKey::F2, ImGuiKey_F2},
		FKeyPair{EKey::F3, ImGuiKey_F3},
		FKeyPair{EKey::F4, ImGuiKey_F4},
		FKeyPair{EKey::F5, ImGuiKey_F5},
		FKeyPair{EKey::F6, ImGuiKey_F6},
		FKeyPair{EKey::F7, ImGuiKey_F7},
		FKeyPair{EKey::F8, ImGuiKey_F8},
		FKeyPair{EKey::F9, ImGuiKey_F9},
		FKeyPair{EKey::F10, ImGuiKey_F10},
		FKeyPair{EKey::F11, ImGuiKey_F11},
		FKeyPair{EKey::F12, ImGuiKey_F12},
		FKeyPair{EKey::Numpad0, ImGuiKey_Keypad0},
		FKeyPair{EKey::Numpad1, ImGuiKey_Keypad1},
		FKeyPair{EKey::Numpad2, ImGuiKey_Keypad2},
		FKeyPair{EKey::Numpad3, ImGuiKey_Keypad3},
		FKeyPair{EKey::Numpad4, ImGuiKey_Keypad4},
		FKeyPair{EKey::Numpad5, ImGuiKey_Keypad5},
		FKeyPair{EKey::Numpad6, ImGuiKey_Keypad6},
		FKeyPair{EKey::Numpad7, ImGuiKey_Keypad7},
		FKeyPair{EKey::Numpad8, ImGuiKey_Keypad8},
		FKeyPair{EKey::Numpad9, ImGuiKey_Keypad9},
		FKeyPair{EKey::NumpadDecimal, ImGuiKey_KeypadDecimal},
		FKeyPair{EKey::NumpadDivide, ImGuiKey_KeypadDivide},
		FKeyPair{EKey::NumpadMultiply, ImGuiKey_KeypadMultiply},
		FKeyPair{EKey::NumpadSubtract, ImGuiKey_KeypadSubtract},
		FKeyPair{EKey::NumpadAdd, ImGuiKey_KeypadAdd},
		FKeyPair{EKey::NumpadEnter, ImGuiKey_KeypadEnter},
		FKeyPair{EKey::LeftShift, ImGuiKey_LeftShift},
		FKeyPair{EKey::LeftControl, ImGuiKey_LeftCtrl},
		FKeyPair{EKey::LeftAlt, ImGuiKey_LeftAlt},
		FKeyPair{EKey::LeftSuper, ImGuiKey_LeftSuper},
		FKeyPair{EKey::RightShift, ImGuiKey_RightShift},
		FKeyPair{EKey::RightControl, ImGuiKey_RightCtrl},
		FKeyPair{EKey::RightAlt, ImGuiKey_RightAlt},
		FKeyPair{EKey::RightSuper, ImGuiKey_RightSuper},
	};

	/** A mouse button of the engine and its number in Dear ImGui. */
	struct FMouseButtonPair
	{
		EMouseButton Button;
		ImGuiMouseButton UiButton;
	};

	constexpr std::array MouseButtonPairs = {
		FMouseButtonPair{EMouseButton::Left, ImGuiMouseButton_Left},
		FMouseButtonPair{EMouseButton::Right, ImGuiMouseButton_Right},
		FMouseButtonPair{EMouseButton::Middle, ImGuiMouseButton_Middle},
		FMouseButtonPair{EMouseButton::Extra1, 3},
		FMouseButtonPair{EMouseButton::Extra2, 4},
	};

	/** A key that modifies others, and the modifier of Dear ImGui that it is one of the two keys of. */
	struct FModifierKey
	{
		EKey Key;
		ImGuiKey Modifier;
	};

	constexpr std::array ModifierKeys = {
		FModifierKey{EKey::LeftControl, ImGuiMod_Ctrl},
		FModifierKey{EKey::RightControl, ImGuiMod_Ctrl},
		FModifierKey{EKey::LeftShift, ImGuiMod_Shift},
		FModifierKey{EKey::RightShift, ImGuiMod_Shift},
		FModifierKey{EKey::LeftAlt, ImGuiMod_Alt},
		FModifierKey{EKey::RightAlt, ImGuiMod_Alt},
		FModifierKey{EKey::LeftSuper, ImGuiMod_Super},
		FModifierKey{EKey::RightSuper, ImGuiMod_Super},
	};

	/** Whether each of ModifierKeys is down, at the same places. */
	using FModifierStates = std::array<bool, ModifierKeys.size()>;

	/**
	 * Returns true if a key was down when the frame began: the opposite of what it did first in the frame, or as it is
	 * now if it did nothing.
	 */
	bool WasDownWhenFrameBegan(const FInputState& Input, const std::vector<FKeyboardEvent>& Events, EKey Key)
	{
		const auto First = std::ranges::find(Events, Key, &FKeyboardEvent::Key);
		return First != Events.end() ? First->Event == EInputEvent::Released : Input.IsKeyDown(Key);
	}

	/**
	 * Tells the library whether each modifier is down, which it is while either of its keys is. It ignores a report
	 * that changes nothing.
	 */
	void ReportModifiers(const FModifierStates& States, ImGuiIO& Io)
	{
		for (const ImGuiKey Modifier : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt, ImGuiMod_Super})
		{
			bool bIsDown = false;
			for (std::size_t Index = 0; Index < ModifierKeys.size(); ++Index)
			{
				bIsDown = bIsDown || (ModifierKeys[Index].Modifier == Modifier && States[Index]);
			}
			Io.AddKeyEvent(Modifier, bIsDown);
		}
	}

	/**
	 * Reports a key or button as down or up through Send. One that went both ways within the frame is first
	 * reported in the state it passed through, which is the opposite of the one it ended in. Dear ImGui ignores a
	 * report that changes nothing, so the state can be reported every frame.
	 */
	template <typename SendType>
	void ReportState(bool bIsDown, bool bWasPressed, bool bWasReleased, const SendType& Send)
	{
		if (bWasPressed && bWasReleased)
		{
			Send(!bIsDown);
		}
		Send(bIsDown);
	}

	/** Tells the library what the mouse buttons and the wheel did in a frame. */
	void ReportMouse(const FInputState& Input, ImGuiIO& Io)
	{
		for (const FMouseButtonPair& Pair : MouseButtonPairs)
		{
			ReportState(Input.IsMouseButtonDown(Pair.Button),
				Input.WasMouseButtonPressed(Pair.Button),
				Input.WasMouseButtonReleased(Pair.Button),
				[&Io, &Pair](bool bIsDown) { Io.AddMouseButtonEvent(Pair.UiButton, bIsDown); });
		}

		const FVector2D& Scroll = Input.GetScrollDelta();
		if (Scroll.x != 0.0 || Scroll.y != 0.0)
		{
			Io.AddMouseWheelEvent(static_cast<float>(Scroll.x), static_cast<float>(Scroll.y));
		}
	}

	/** Tells the library where the mouse was at the end of a frame, or that it was not over the user interface. */
	void ReportPosition(const FInputState& Input, ImGuiIO& Io)
	{
		if (Input.HasMousePosition())
		{
			const FVector2D& Position = Input.GetMousePosition();
			Io.AddMousePosEvent(static_cast<float>(Position.x), static_cast<float>(Position.y));
		}
		else
		{
			// Dear ImGui's way of saying that there is no mouse over the user interface.
			Io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
		}
	}
}

void FUiInput::Feed(const FInputState& Input, ImGuiIO& Io, const FFileDrop* TakenDrop)
{
	// A frame that takes dropped files tells the library that the mouse is where they were dropped, and nothing else:
	// the drop is laid out on the picture that the user saw when dropping it, and the frame's input, which may change
	// that picture, waits for the first frame that takes no drop. A drop changes nothing that the user sees until it
	// is imported, so the input that waits lands on the picture that the user saw as well. Such a frame comes once the
	// library has taken in what it was given before (FEditorUi::Draw), so that it takes the place of the drop in.
	if (TakenDrop != nullptr)
	{
		if (TakenDrop->Position.has_value())
		{
			const FVector2D& Position = *TakenDrop->Position;
			Io.AddMousePosEvent(static_cast<float>(Position.x), static_cast<float>(Position.y));
		}
		else
		{
			ReportPosition(Input, Io);
		}
		WaitingInputs.push_back(Input);
		return;
	}

	// What waits is given first, in the order it came, and the frame's own input after it: a key that was pressed after
	// a click is taken in after it. A frame in which the window got or lost the keyboard is given only before anything
	// else in a frame, once the library has taken in what it was given before, and what comes after it waits behind it.
	// Dear ImGui takes a gain or a loss in with whatever else it takes in in that frame, and after a frame in which it
	// took a loss forgets every key and button: the press or the release of a click taken in with the loss would be
	// lost. And a loss and a gain taken in together undo each other, which would leave the keys that the loss let go of
	// to be taken for a hand letting go of them.
	bool bHasGiven = false;
	const auto CanGive = [this, &bHasGiven](const FInputState& Frame)
	{
		const bool bChangesFocus = Frame.HasFocus() != bHasToldFocus;
		return !bChangesFocus || (!bHasGiven && IsAllInputTaken());
	};
	while (!WaitingInputs.empty() && CanGive(WaitingInputs.front()))
	{
		Give(WaitingInputs.front(), Io);
		WaitingInputs.pop_front();
		bHasGiven = true;
	}
	if (WaitingInputs.empty() && CanGive(Input))
	{
		Give(Input, Io);
	}
	else
	{
		WaitingInputs.push_back(Input);
	}
}

void FUiInput::Give(const FInputState& Input, ImGuiIO& Io)
{
	// Whether the window has the keyboard comes first of all. A window that loses it lets go of every key, and
	// Dear ImGui must not take that for a hand letting go of them: Alt that is let go of by itself takes the
	// keyboard to the tabs of the panels, which is not what changing to another program is meant to do. It is told
	// only when that changes: the library takes every loss that it is told of for a new one, and forgets the mouse
	// for it, which would leave it no mouse at all while another program has the keyboard, as Explorer has while files
	// are dragged from it onto the window.
	if (Input.HasFocus() != bHasToldFocus)
	{
		Io.AddFocusEvent(Input.HasFocus());
		bHasToldFocus = Input.HasFocus();
	}

	// Where the mouse is comes before the keys, and before what its buttons did there. Dear ImGui takes in nothing
	// more of a frame once a position follows a key that has changed, so a key that it was given before the
	// position would reach it a frame before the button that went down with it, whenever the mouse had moved.
	ReportPosition(Input, Io);

	// The keys and the typed characters, in the order they came: a text field takes a letter and the Enter after it
	// in one frame, as they were typed, where Enter before the letter would leave the field without it. Each key
	// that modifies others is told as a modifier before the keys it modifies, as Dear ImGui's own platform code does,
	// beginning with how the modifiers were when the frame began.
	const std::vector<FKeyboardEvent>& Events = Input.GetKeyboardEvents();
	FModifierStates ModifierStates{};
	for (std::size_t Index = 0; Index < ModifierKeys.size(); ++Index)
	{
		ModifierStates[Index] = WasDownWhenFrameBegan(Input, Events, ModifierKeys[Index].Key);
	}
	ReportModifiers(ModifierStates, Io);
	// Every key is told as it was when the frame began, too. The library ignores a report that changes nothing, and
	// one that changes something puts right a key whose change came in a frame that was not drawn, as while the window
	// is minimised: the library would otherwise take a key that came up then for one that is still down.
	for (const FKeyPair& Pair : KeyPairs)
	{
		Io.AddKeyEvent(Pair.UiKey, WasDownWhenFrameBegan(Input, Events, Pair.Key));
	}
	for (const FKeyboardEvent& Event : Events)
	{
		if (Event.Key == EKey::Unknown)
		{
			std::string Character;
			FUtf8::AppendCharacter(Character, Event.Character);
			Io.AddInputCharactersUTF8(Character.c_str());
			continue;
		}
		const bool bIsDown = Event.Event == EInputEvent::Pressed;
		const auto Modifier = std::ranges::find(ModifierKeys, Event.Key, &FModifierKey::Key);
		if (Modifier != ModifierKeys.end())
		{
			ModifierStates[static_cast<std::size_t>(Modifier - ModifierKeys.begin())] = bIsDown;
			ReportModifiers(ModifierStates, Io);
		}
		const auto Pair = std::ranges::find(KeyPairs, Event.Key, &FKeyPair::Key);
		if (Pair != KeyPairs.end())
		{
			Io.AddKeyEvent(Pair->UiKey, bIsDown);
		}
	}

	// The mouse buttons and the wheel last: the library takes in no key that has changed once a button has.
	ReportMouse(Input, Io);
}

bool FUiInput::HasWaitingInput() const
{
	return !WaitingInputs.empty() || !IsAllInputTaken();
}

bool FUiInput::IsAllInputTaken()
{
	// What the library has not taken in by the end of a frame stays in its queue for the next.
	return ImGui::GetCurrentContext()->InputEventsQueue.empty();
}
