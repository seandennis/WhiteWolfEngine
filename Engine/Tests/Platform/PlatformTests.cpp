#include "Platform/Platform.h"

#include "Platform/ScopedHeadlessPlatform.h"
#include "Platform/Window.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <string_view>

TEST_SUITE("FPlatform")
{
	TEST_CASE("The platform layer is not initialized until asked")
	{
		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("Headless mode starts without a display and stops again")
	{
		std::string Error;

		REQUIRE(FPlatform::Initialize(EPlatformMode::Headless, Error));
		CHECK(FPlatform::IsInitialized());
		CHECK(FPlatform::GetMode() == EPlatformMode::Headless);
		CHECK(Error.empty());

		FPlatform::Shutdown();
		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("The platform layer can be started again after a shutdown")
	{
		for (int32 Round = 0; Round < 3; ++Round)
		{
			const FScopedHeadlessPlatform Platform;

			CHECK(FPlatform::IsInitialized());
		}

		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("Shutting down a platform layer that is not running does nothing")
	{
		FPlatform::Shutdown();
		FPlatform::Shutdown();

		CHECK_FALSE(FPlatform::IsInitialized());
	}

	TEST_CASE("PollEvents can be called every frame with and without windows")
	{
		const FScopedHeadlessPlatform Platform;
		std::string Error;

		FPlatform::PollEvents();
		const std::unique_ptr<FWindow> Window = FWindow::Create(FWindowDescription(), Error);
		REQUIRE(Window != nullptr);
		FPlatform::PollEvents();
		FPlatform::PollEvents();

		CHECK_FALSE(Window->ShouldClose());
	}

	TEST_CASE("PollEvents starts a new input frame for every window")
	{
		const FScopedHeadlessPlatform Platform;
		std::string Error;
		const std::unique_ptr<FWindow> First = FWindow::Create(FWindowDescription(), Error);
		const std::unique_ptr<FWindow> Second = FWindow::Create(FWindowDescription(), Error);
		REQUIRE(First != nullptr);
		REQUIRE(Second != nullptr);
		First->GetInput().HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Second->GetInput().HandleScroll(FVector2D(0.0, 3.0));

		FPlatform::PollEvents();

		// The key is still held, but it is no longer newly pressed, and the scroll movement is over.
		CHECK(First->GetInput().IsKeyDown(EKey::W));
		CHECK_FALSE(First->GetInput().WasKeyPressed(EKey::W));
		CHECK(Second->GetInput().GetScrollDelta() == FVector2D(0.0));
	}

	TEST_CASE("The clipboard of a headless platform layer holds no text when it starts")
	{
		const FScopedHeadlessPlatform Platform;
		const FScopedLogCapture Capture;

		CHECK(FPlatform::GetClipboardText().empty());

		// A clipboard without text is nothing to tell anybody of.
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("Text put on the clipboard is what it holds, in any letters, until other text is put there")
	{
		const FScopedHeadlessPlatform Platform;
		const FScopedLogCapture Capture;
		const std::string Greeting = "Gr\xC3\xBC\xC3\x9F"
									 "e, \xE4\xB8\x96\xE7\x95\x8C \xF0\x9F\x90\xBA\r\n\tand a second line";

		FPlatform::SetClipboardText(Greeting);

		CHECK(FPlatform::GetClipboardText() == Greeting);
		// Reading takes nothing off it.
		CHECK(FPlatform::GetClipboardText() == Greeting);

		FPlatform::SetClipboardText("other text");
		CHECK(FPlatform::GetClipboardText() == "other text");

		FPlatform::SetClipboardText("");
		CHECK(FPlatform::GetClipboardText().empty());
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("The clipboard takes part of a longer text, without what comes after it")
	{
		const FScopedHeadlessPlatform Platform;
		const std::string Text = "one two three";

		// What is given is not a text that ends at a zero byte.
		FPlatform::SetClipboardText(std::string_view(Text).substr(4, 3));

		CHECK(FPlatform::GetClipboardText() == "two");
	}

	TEST_CASE("What is put on the clipboard is text: no byte that is no character, and nothing that ends it early")
	{
		const FScopedHeadlessPlatform Platform;
		const std::string Replacement = "\xEF\xBF\xBD";

		FPlatform::SetClipboardText("Caf\xE9!");
		CHECK(FPlatform::GetClipboardText() == "Caf" + Replacement + "!");

		FPlatform::SetClipboardText(std::string_view("before\0after", 12));
		CHECK(FPlatform::GetClipboardText() == "before" + Replacement + "after");
	}

	TEST_CASE("A headless clipboard is gone with its platform layer, and so reaches nothing outside the program")
	{
		{
			const FScopedHeadlessPlatform Platform;
			FPlatform::SetClipboardText("left behind");
			REQUIRE(FPlatform::GetClipboardText() == "left behind");
		}

		const FScopedHeadlessPlatform Platform;

		CHECK(FPlatform::GetClipboardText().empty());
	}

	TEST_CASE("Using the platform layer in the wrong state is a fatal error")
	{
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_THROWS_AS(FPlatform::GetMode(), FFatalErrorException);
		CHECK_THROWS_AS(FPlatform::PollEvents(), FFatalErrorException);
		CHECK_THROWS_AS(FPlatform::GetClipboardText(), FFatalErrorException);
		CHECK_THROWS_AS(FPlatform::SetClipboardText("text"), FFatalErrorException);

		{
			const FScopedHeadlessPlatform Platform;
			CHECK_THROWS_AS(FPlatform::Initialize(EPlatformMode::Headless, Error), FFatalErrorException);

			const std::unique_ptr<FWindow> Window = FWindow::Create(FWindowDescription(), Error);
			REQUIRE(Window != nullptr);
			CHECK_THROWS_AS(FPlatform::Shutdown(), FFatalErrorException);
			CHECK(FPlatform::IsInitialized());
		}

		CHECK_FALSE(FPlatform::IsInitialized());
	}
}
