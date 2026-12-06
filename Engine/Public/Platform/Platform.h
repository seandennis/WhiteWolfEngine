#pragma once

#include "CoreMinimal.h"

#include "Platform/PlatformMode.h"

#include <string>
#include <string_view>

/** Log category of the platform layer: windows and input. */
extern ENGINE_API FLogCategory LogPlatform;

/**
 * The connection to the operating system's window system. Initialize it before creating a window and shut it
 * down after the last window is gone. It is used from the main thread only.
 */
class FPlatform
{
public:
	/**
	 * Starts the platform layer. It must not be initialized already.
	 *
	 * @param OutError Receives the reason on failure, for example that there is no display to open windows on.
	 * @return True if the platform layer is running in the given mode.
	 */
	ENGINE_API static bool Initialize(EPlatformMode Mode, std::string& OutError);

	/**
	 * Stops the platform layer. Every window must have been destroyed; shutting down with windows left is a fatal
	 * error. Does nothing if the platform layer is not initialized.
	 */
	ENGINE_API static void Shutdown();

	ENGINE_API static bool IsInitialized();

	/** Returns the mode the platform layer was initialized with. It must be initialized. */
	ENGINE_API static EPlatformMode GetMode();

	/**
	 * Processes what the operating system has reported since the last call: starts a new input frame for every
	 * window (FInputState::BeginFrame) and then delivers key, mouse, resize and close events to them. Call it once
	 * per frame. It must be initialized.
	 */
	ENGINE_API static void PollEvents();

	/**
	 * Returns the text that the clipboard holds, as UTF-8, with U+FFFD in the place of whatever in it is no character.
	 * It must be initialized.
	 *
	 * In windowed mode the clipboard is the system's, which every program of the user shares: the text may be anything
	 * that another program put there. In headless mode it is the platform layer's own, kept in memory, empty when the
	 * platform layer starts and gone when it shuts down, so that nothing which runs headless reads or changes what
	 * the user has copied.
	 *
	 * @return The text, or no text if the clipboard holds none: nothing at all, or something that is no text, as a
	 * picture, neither of which is logged. If the system does not let the clipboard be read, as while another program
	 * has it open, that is logged as an error and no text is returned.
	 */
	ENGINE_API static std::string GetClipboardText();

	/**
	 * Puts text on the clipboard, in the place of what it holds. It must be initialized. See GetClipboardText for
	 * which clipboard that is.
	 *
	 * @param Text The text, which may be empty. What is put there is UTF-8 throughout and has no U+0000, at which the
	 * system would end it: U+FFFD stands in the place of each byte that belongs to no character and of each U+0000
	 * (FUtf8::MakeValidName). If the system does not let the clipboard be changed, that is logged as an error and
	 * the clipboard is left as it was.
	 */
	ENGINE_API static void SetClipboardText(std::string_view Text);
};
