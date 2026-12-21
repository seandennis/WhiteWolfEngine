// EKey and EMouseButton have the values of GLFW's key and button codes, so that an event from GLFW becomes an
// engine key with a cast and no table. This file is the proof: it compiles only while every value agrees. It also
// holds that every key and button whose code it checks has a name in TEnumNames, so that a key added to EKey and
// to this list cannot lack one; the two Last, which are no key and no button, have none.
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Platform/Glfw.h"
#include "Reflection/EnumNames.h"

#define WW_CHECK_KEY_CODE(EngineName, GlfwName) \
	static_assert(static_cast<int>(EKey::EngineName) == GLFW_KEY_##GlfwName, \
		"EKey::" #EngineName " does not have the value of GLFW_KEY_" #GlfwName); \
	static_assert(HasEnumValueName(EKey::EngineName), "EKey::" #EngineName " has no name in TEnumNames<EKey>")

#define WW_CHECK_MOUSE_BUTTON_CODE(EngineName, GlfwName) \
	static_assert(static_cast<int>(EMouseButton::EngineName) == GLFW_MOUSE_BUTTON_##GlfwName, \
		"EMouseButton::" #EngineName " does not have the value of GLFW_MOUSE_BUTTON_" #GlfwName); \
	static_assert(HasEnumValueName(EMouseButton::EngineName), \
		"EMouseButton::" #EngineName " has no name in TEnumNames<EMouseButton>")

// GLFW's code for a key that it does not know is -1, which EKey keeps as 0: only its name is checked.
static_assert(HasEnumValueName(EKey::Unknown), "EKey::Unknown has no name in TEnumNames<EKey>");

WW_CHECK_KEY_CODE(Space, SPACE);
WW_CHECK_KEY_CODE(Apostrophe, APOSTROPHE);
WW_CHECK_KEY_CODE(Comma, COMMA);
WW_CHECK_KEY_CODE(Minus, MINUS);
WW_CHECK_KEY_CODE(Period, PERIOD);
WW_CHECK_KEY_CODE(Slash, SLASH);
WW_CHECK_KEY_CODE(Zero, 0);
WW_CHECK_KEY_CODE(One, 1);
WW_CHECK_KEY_CODE(Two, 2);
WW_CHECK_KEY_CODE(Three, 3);
WW_CHECK_KEY_CODE(Four, 4);
WW_CHECK_KEY_CODE(Five, 5);
WW_CHECK_KEY_CODE(Six, 6);
WW_CHECK_KEY_CODE(Seven, 7);
WW_CHECK_KEY_CODE(Eight, 8);
WW_CHECK_KEY_CODE(Nine, 9);
WW_CHECK_KEY_CODE(Semicolon, SEMICOLON);
WW_CHECK_KEY_CODE(Equal, EQUAL);
WW_CHECK_KEY_CODE(A, A);
WW_CHECK_KEY_CODE(B, B);
WW_CHECK_KEY_CODE(C, C);
WW_CHECK_KEY_CODE(D, D);
WW_CHECK_KEY_CODE(E, E);
WW_CHECK_KEY_CODE(F, F);
WW_CHECK_KEY_CODE(G, G);
WW_CHECK_KEY_CODE(H, H);
WW_CHECK_KEY_CODE(I, I);
WW_CHECK_KEY_CODE(J, J);
WW_CHECK_KEY_CODE(K, K);
WW_CHECK_KEY_CODE(L, L);
WW_CHECK_KEY_CODE(M, M);
WW_CHECK_KEY_CODE(N, N);
WW_CHECK_KEY_CODE(O, O);
WW_CHECK_KEY_CODE(P, P);
WW_CHECK_KEY_CODE(Q, Q);
WW_CHECK_KEY_CODE(R, R);
WW_CHECK_KEY_CODE(S, S);
WW_CHECK_KEY_CODE(T, T);
WW_CHECK_KEY_CODE(U, U);
WW_CHECK_KEY_CODE(V, V);
WW_CHECK_KEY_CODE(W, W);
WW_CHECK_KEY_CODE(X, X);
WW_CHECK_KEY_CODE(Y, Y);
WW_CHECK_KEY_CODE(Z, Z);
WW_CHECK_KEY_CODE(LeftBracket, LEFT_BRACKET);
WW_CHECK_KEY_CODE(Backslash, BACKSLASH);
WW_CHECK_KEY_CODE(RightBracket, RIGHT_BRACKET);
WW_CHECK_KEY_CODE(GraveAccent, GRAVE_ACCENT);
WW_CHECK_KEY_CODE(Escape, ESCAPE);
WW_CHECK_KEY_CODE(Enter, ENTER);
WW_CHECK_KEY_CODE(Tab, TAB);
WW_CHECK_KEY_CODE(Backspace, BACKSPACE);
WW_CHECK_KEY_CODE(Insert, INSERT);
WW_CHECK_KEY_CODE(Delete, DELETE);
WW_CHECK_KEY_CODE(Right, RIGHT);
WW_CHECK_KEY_CODE(Left, LEFT);
WW_CHECK_KEY_CODE(Down, DOWN);
WW_CHECK_KEY_CODE(Up, UP);
WW_CHECK_KEY_CODE(PageUp, PAGE_UP);
WW_CHECK_KEY_CODE(PageDown, PAGE_DOWN);
WW_CHECK_KEY_CODE(Home, HOME);
WW_CHECK_KEY_CODE(End, END);
WW_CHECK_KEY_CODE(CapsLock, CAPS_LOCK);
WW_CHECK_KEY_CODE(F1, F1);
WW_CHECK_KEY_CODE(F2, F2);
WW_CHECK_KEY_CODE(F3, F3);
WW_CHECK_KEY_CODE(F4, F4);
WW_CHECK_KEY_CODE(F5, F5);
WW_CHECK_KEY_CODE(F6, F6);
WW_CHECK_KEY_CODE(F7, F7);
WW_CHECK_KEY_CODE(F8, F8);
WW_CHECK_KEY_CODE(F9, F9);
WW_CHECK_KEY_CODE(F10, F10);
WW_CHECK_KEY_CODE(F11, F11);
WW_CHECK_KEY_CODE(F12, F12);
WW_CHECK_KEY_CODE(Numpad0, KP_0);
WW_CHECK_KEY_CODE(Numpad1, KP_1);
WW_CHECK_KEY_CODE(Numpad2, KP_2);
WW_CHECK_KEY_CODE(Numpad3, KP_3);
WW_CHECK_KEY_CODE(Numpad4, KP_4);
WW_CHECK_KEY_CODE(Numpad5, KP_5);
WW_CHECK_KEY_CODE(Numpad6, KP_6);
WW_CHECK_KEY_CODE(Numpad7, KP_7);
WW_CHECK_KEY_CODE(Numpad8, KP_8);
WW_CHECK_KEY_CODE(Numpad9, KP_9);
WW_CHECK_KEY_CODE(NumpadDecimal, KP_DECIMAL);
WW_CHECK_KEY_CODE(NumpadDivide, KP_DIVIDE);
WW_CHECK_KEY_CODE(NumpadMultiply, KP_MULTIPLY);
WW_CHECK_KEY_CODE(NumpadSubtract, KP_SUBTRACT);
WW_CHECK_KEY_CODE(NumpadAdd, KP_ADD);
WW_CHECK_KEY_CODE(NumpadEnter, KP_ENTER);
WW_CHECK_KEY_CODE(LeftShift, LEFT_SHIFT);
WW_CHECK_KEY_CODE(LeftControl, LEFT_CONTROL);
WW_CHECK_KEY_CODE(LeftAlt, LEFT_ALT);
WW_CHECK_KEY_CODE(LeftSuper, LEFT_SUPER);
WW_CHECK_KEY_CODE(RightShift, RIGHT_SHIFT);
WW_CHECK_KEY_CODE(RightControl, RIGHT_CONTROL);
WW_CHECK_KEY_CODE(RightAlt, RIGHT_ALT);
WW_CHECK_KEY_CODE(RightSuper, RIGHT_SUPER);
static_assert(static_cast<int>(EKey::Last) == GLFW_KEY_LAST, "EKey::Last does not have the value of GLFW_KEY_LAST");
static_assert(!HasEnumValueName(EKey::Last), "EKey::Last is no key, and has no name");

WW_CHECK_MOUSE_BUTTON_CODE(Left, LEFT);
WW_CHECK_MOUSE_BUTTON_CODE(Right, RIGHT);
WW_CHECK_MOUSE_BUTTON_CODE(Middle, MIDDLE);
WW_CHECK_MOUSE_BUTTON_CODE(Extra1, 4);
WW_CHECK_MOUSE_BUTTON_CODE(Extra2, 5);
static_assert(static_cast<int>(EMouseButton::Last) == GLFW_MOUSE_BUTTON_LAST,
	"EMouseButton::Last does not have the value of GLFW_MOUSE_BUTTON_LAST");
static_assert(!HasEnumValueName(EMouseButton::Last), "EMouseButton::Last is no button, and has no name");

#undef WW_CHECK_KEY_CODE
#undef WW_CHECK_MOUSE_BUTTON_CODE
