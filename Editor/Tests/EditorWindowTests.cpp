#include "EditorWindow.h"

#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/InputState.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonWriter.h"
#include "Math/Color.h"
#include "Platform/Platform.h"
#include "Platform/ScopedHeadlessPlatform.h"
#include "Platform/Window.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/RenderDeviceDescription.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/TestRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptsState.h"
#include "Scripts/TestScriptBuilds.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/EditorUi.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace
{
	/** The editor's window, in memory, for one test. Rendering is validated. */
	class FEditorWindowTest
	{
	public:
		static constexpr double FrameSeconds = 1.0 / 60.0;

		explicit FEditorWindowTest(int32 Width = 800, int32 Height = 600)
		{
			FEditorWindowDescription Description;
			Description.Width = Width;
			Description.Height = Height;
			Description.bValidateRendering = true;
			std::string Error;
			Window = FEditorWindow::Create(Editor, Description, Error);
			INFO("Error: ", Error);
			REQUIRE(Window != nullptr);
		}

		FEditorWindowTest(const FEditorWindowTest&) = delete;
		FEditorWindowTest& operator=(const FEditorWindowTest&) = delete;

		/** Runs one frame as the editor's executable does: what the window system reports, then the frame. */
		void RunFrame()
		{
			FPlatform::PollEvents();
			DrawFrame();
		}

		/** Draws a frame with the input that the test has given the window since the events were last polled. */
		void DrawFrame()
		{
			std::string Error;
			const bool bDrawn = Window->RunFrame(FrameSeconds, Error);
			INFO("Error: ", Error);
			REQUIRE(bDrawn);
		}

		void RunFrames(int32 Count)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				RunFrame();
			}
		}

	private:
		FScopedEditorTest EditorTest;
		FScopedHeadlessPlatform Platform;

	public:
		FScopedLogCapture Capture;
		FEditor Editor;
		std::unique_ptr<FEditorWindow> Window;
	};
}

TEST_SUITE("FEditorWindow")
{
	TEST_CASE("The editor's window opens at the size it is asked for, with the scene in its title")
	{
		FEditorWindowTest Test(800, 600);

		CHECK(Test.Window->GetWindow().GetWidth() == 800);
		CHECK(Test.Window->GetWindow().GetHeight() == 600);
		CHECK(Test.Window->GetWindow().GetTitle() == "Untitled - White Wolf Editor");
		CHECK(Test.Window->HasArea());
		CHECK_FALSE(Test.Window->ShouldClose());
		CHECK(Test.Window->GetPicture() == nullptr);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A frame draws the editor's user interface at the size of the window")
	{
		FEditorWindowTest Test(800, 600);

		Test.RunFrames(3);

		const FRenderTarget* const Picture = Test.Window->GetPicture();
		REQUIRE(Picture != nullptr);
		CHECK(Picture->GetWidth() == 800);
		CHECK(Picture->GetHeight() == 600);

		// The panels are there, laid out for a surface of this size and of no other: the viewport has most of
		// the picture and ends inside it. An item that reached beyond the picture would be found ending at its
		// edge. The picture is of more than one colour.
		const std::optional<FUiRectangle> Viewport = Test.Window->GetUi().FindItem("Viewport");
		REQUIRE(Viewport.has_value());
		CHECK(Viewport->Right > 500.0f);
		CHECK(Viewport->Right < 800.0f);
		CHECK(Viewport->Bottom > 300.0f);
		CHECK(Viewport->Bottom < 600.0f);
		const FImage Image = ReadTestTarget(*Picture);
		const std::vector<FColor>& Pixels = Image.GetPixels();
		CHECK(std::ranges::any_of(Pixels, [&Pixels](const FColor& Pixel) { return Pixel != Pixels.front(); }));
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The picture follows the size of the window")
	{
		FEditorWindowTest Test(800, 600);
		Test.RunFrame();

		Test.Window->GetWindow().SetSize(1024, 500);
		Test.RunFrames(2);

		REQUIRE(Test.Window->GetPicture() != nullptr);
		CHECK(Test.Window->GetPicture()->GetWidth() == 1024);
		CHECK(Test.Window->GetPicture()->GetHeight() == 500);
		// The panels are laid out for the new size: the outliner reaches its right edge, and the Content Browser, which
		// is below the viewport, the status bar at its bottom.
		const std::optional<FUiRectangle> Viewport = Test.Window->GetUi().FindItem("Viewport");
		const std::optional<FUiRectangle> Outliner = Test.Window->GetUi().FindItem("Outliner/Search");
		const std::optional<FUiRectangle> Tiles = Test.Window->GetUi().FindItem("ContentBrowser/Tiles");
		const std::optional<FUiRectangle> StatusBar = Test.Window->GetUi().FindItem("StatusBar");
		REQUIRE(Viewport.has_value());
		REQUIRE(Outliner.has_value());
		REQUIRE(Tiles.has_value());
		REQUIRE(StatusBar.has_value());
		CHECK(Outliner->Right > 1000.0f);
		CHECK(Outliner->Right < 1024.0f);
		CHECK(Viewport->Bottom > 300.0f);
		CHECK(Tiles->Top > Viewport->Bottom);
		// An item that reached beyond the picture would be found ending at its edge.
		CHECK(StatusBar->Bottom == 500.0f);
		CHECK(Tiles->Bottom <= StatusBar->Top);
		CHECK(Tiles->Bottom > StatusBar->Top - 20.0f);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The title follows the name of the scene and of the project")
	{
		FEditorWindowTest Test;
		const FScopedTempDirectory Directory;

		Test.Editor.GetScene().SetName("Level 1");
		Test.RunFrame();
		CHECK(Test.Window->GetWindow().GetTitle() == "Level 1 - White Wolf Editor");

		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Directory", FFileHelper::PathToUtf8(Directory.GetPath()));
		Arguments.SetMember("Name", "Tetris");
		REQUIRE(Test.Editor.ExecuteCommand("Project.New", Arguments).HasSucceeded());
		Test.RunFrame();
		CHECK(Test.Window->GetWindow().GetTitle() == "Untitled - Tetris - White Wolf Editor");
	}

	TEST_CASE("What the mouse of the window does reaches the user interface")
	{
		FEditorWindowTest Test;
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.RunFrames(3);
		const std::optional<FUiRectangle> Row = Test.Window->GetUi().FindItem(std::format("Outliner/{}", Player));
		REQUIRE(Row.has_value());
		FInputState& Input = Test.Window->GetWindow().GetInput();

		// Each step is what the window system would report between two frames.
		FPlatform::PollEvents();
		Input.HandleMouseMove(Row->GetCenter());
		Test.DrawFrame();
		FPlatform::PollEvents();
		Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		FPlatform::PollEvents();
		Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.RunFrames(2);

		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
	}

	TEST_CASE(
		"What is copied in the window is on the clipboard of the platform layer, and what is pasted comes from it")
	{
		FEditorWindowTest Test;
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.Editor.SetSelection({Player});
		Test.RunFrames(3);
		FInputState& Input = Test.Window->GetWindow().GetInput();
		// Each step is what the window system would report between two frames.
		const auto PressWithCtrl = [&Test, &Input](EKey Key)
		{
			FPlatform::PollEvents();
			Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
			Test.DrawFrame();
			FPlatform::PollEvents();
			Input.HandleKeyEvent(Key, EInputEvent::Pressed);
			Test.DrawFrame();
			FPlatform::PollEvents();
			Input.HandleKeyEvent(Key, EInputEvent::Released);
			Test.DrawFrame();
			FPlatform::PollEvents();
			Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);
			Test.DrawFrame();
			Test.RunFrames(2);
		};
		// The platform layer of a test is headless: its clipboard is its own, and nobody's that runs the test.
		REQUIRE(FPlatform::GetClipboardText().empty());

		PressWithCtrl(EKey::C);
		const std::string Copied =
			FJsonWriter::Write(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {Player}));
		CHECK(FPlatform::GetClipboardText() == Copied);

		// What another program put there is pasted as what the editor copied is.
		WEntity* const Crate = Test.Editor.GetScene().CreateEntity("Crate");
		FPlatform::SetClipboardText(
			FJsonWriter::Write(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {Crate->GetId()})));
		Crate->Destroy();
		REQUIRE(Test.Editor.GetScene().GetAllEntities().size() == 1);
		PressWithCtrl(EKey::V);
		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 2);
		CHECK(Test.Editor.GetScene().GetRootEntities()[1]->GetName() == "Crate");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The window takes the mouse while the viewport's camera is steered, and gives it back after")
	{
		FEditorWindowTest Test;
		Test.RunFrames(3);
		const std::optional<FUiRectangle> Viewport = Test.Window->GetUi().FindItem("Viewport");
		REQUIRE(Viewport.has_value());
		FWindow& Window = Test.Window->GetWindow();
		FInputState& Input = Window.GetInput();
		CHECK_FALSE(Window.IsMouseCaptured());

		FPlatform::PollEvents();
		Input.HandleMouseMove(Viewport->GetCenter());
		Test.DrawFrame();
		FPlatform::PollEvents();
		Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrame();
		CHECK(Window.IsMouseCaptured());

		// The mouse that the window has taken turns the camera wherever it goes.
		const float YawBefore = Test.Editor.GetViewportCamera().Yaw;
		FPlatform::PollEvents();
		Input.HandleMouseMove(Viewport->GetCenter() + FVector2D(4000.0, 0.0));
		Test.DrawFrame();
		CHECK(Window.IsMouseCaptured());
		CHECK(Test.Editor.GetViewportCamera().Yaw != YawBefore);

		FPlatform::PollEvents();
		Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		Test.DrawFrame();
		CHECK_FALSE(Window.IsMouseCaptured());
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("Frames are shown in a window in memory only where the graphics driver can show pictures there")
	{
		FEditorWindowTest Test;

		Test.RunFrames(5);

		// Five frames were drawn either way. Where they cannot be shown, none was.
		const int64 ShownFrameCount = Test.Window->GetShownFrameCount();
		const bool bIsEitherAllOrNone = ShownFrameCount == 5 || ShownFrameCount == 0;
		CHECK(bIsEitherAllOrNone);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The user interface has the scale of the display the window is on")
	{
		FEditorWindowTest Test;
		Test.RunFrame();
		// A window in memory is on no display, and its scale is one.
		REQUIRE(Test.Window->GetWindow().GetContentScale() == 1.0f);
		CHECK(Test.Window->GetUi().GetScale() == 1.0f);

		// Whatever scale the user interface was given, a frame gives it the window's.
		Test.Window->GetUi().SetScale(2.0f);
		Test.RunFrame();

		CHECK(Test.Window->GetUi().GetScale() == 1.0f);
	}

	TEST_CASE("The editor's window can open maximised")
	{
		const FScopedEditorTest EditorTest;
		const FScopedHeadlessPlatform Platform;
		FEditor Editor;
		FEditorWindowDescription Description;
		Description.Width = 640;
		Description.Height = 360;
		Description.bMaximized = true;
		std::string Error;

		const std::unique_ptr<FEditorWindow> Window = FEditorWindow::Create(Editor, Description, Error);

		INFO("Error: ", Error);
		REQUIRE(Window != nullptr);
		CHECK(Window->GetWindow().GetWidth() >= 640);
		CHECK(Window->GetWindow().GetHeight() >= 360);
		FPlatform::PollEvents();
		CHECK(Window->RunFrame(1.0 / 60.0, Error));
		REQUIRE(Window->GetPicture() != nullptr);
		CHECK(Window->GetPicture()->GetWidth() == Window->GetWindow().GetWidth());
	}

	TEST_CASE("The window draws with the editor's render device, beside which no other can exist")
	{
		FEditorWindowTest Test;

		CHECK(Test.Editor.GetGraphics().IsOpen());
		std::string Error;
		CHECK(FRenderDevice::Create(FRenderDeviceDescription(), Error) == nullptr);
		CHECK(Error == "a render device already exists, and only one can exist at a time");
		Test.RunFrame();
		CHECK(Test.Window->GetPicture() != nullptr);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The window lets the time of each frame pass for a game that plays, unless it is paused")
	{
		FEditorWindowTest Test;
		Test.Editor.StartPlay();

		Test.RunFrames(3);
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 3);

		// A frame of a second plays the five frames that are played at once, and no more.
		FPlatform::PollEvents();
		std::string Error;
		REQUIRE(Test.Window->RunFrame(1.0, Error));
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 8);

		Test.Editor.PausePlay();
		Test.RunFrames(3);
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 8);
		Test.Editor.StopPlay();
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("Every frame of the window advances a build of the scripts, also while it is minimised")
	{
		const FScriptBuildTest Build;
		FEditorWindowTest Test;
		Build.OpenIn(Test.Editor);
		Build.SetSteps({"Configure Sleep 20000"});
		// A build that may take no time is ended by the first Update, whatever its program does.
		Test.Editor.SetScriptBuildDescription(Build.GetDescriptionFile(), 0.0);
		for (const bool bIsMinimized : {false, true})
		{
			CAPTURE(bIsMinimized);
			if (bIsMinimized)
			{
				Test.Window->GetWindow().Minimize();
			}
			std::string Error;
			const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
			REQUIRE_MESSAGE(bHasStarted, Error);
			REQUIRE(Test.Editor.GetScriptBuild()->IsRunning());
			Test.DrawFrame();
			CHECK((Test.Editor.GetScriptBuild()->GetState() == EScriptBuildState::TimedOut));
		}
	}

	TEST_CASE("A minimised window is drawn nothing, and a game and the imports of dropped files go on")
	{
		FEditorWindowTest Test;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = CreateTestProject(Test.Editor, Directory.GetPath());
		std::vector<std::string> Downloads;
		for (const char* const Name : {"Red.png", "Blue.png"})
		{
			const std::filesystem::path Path = Directory.GetPath() / Name;
			std::string Error;
			REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), Path, Error));
			Downloads.push_back(FFileHelper::PathToUtf8(Path));
		}
		Test.RunFrames(3);
		const std::optional<FUiRectangle> Tiles = Test.Window->GetUi().FindItem("ContentBrowser/Tiles");
		REQUIRE(Tiles.has_value());

		// The files are dropped on the tiles, a game is begun, and the window is minimised to wait.
		FInputState& Input = Test.Window->GetWindow().GetInput();
		FPlatform::PollEvents();
		Input.HandleMouseMove(Tiles->GetCenter());
		Input.HandleFilesDropped(Downloads);
		Test.DrawFrame();
		Test.Editor.StartPlay();
		Test.RunFrame();
		const FImage Shown = ReadTestTarget(*Test.Window->GetPicture());
		Test.Window->GetWindow().Minimize();
		CHECK_FALSE(Test.Window->HasArea());
		const int64 PlayedBefore = Test.Editor.GetScene().GetPlayedFrameCount();

		Test.RunFrames(4);

		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == PlayedBefore + 4);
		CHECK(std::filesystem::is_regular_file(Content / "Red.png"));
		CHECK(std::filesystem::is_regular_file(Content / "Blue.png"));
		CHECK(ReadTestTarget(*Test.Window->GetPicture()).GetPixels() == Shown.GetPixels());

		// Restored, it is drawn again.
		Test.Window->GetWindow().Restore();
		CHECK(Test.Window->HasArea());
		Test.RunFrame();
		CHECK_FALSE(ReadTestTarget(*Test.Window->GetPicture()).GetPixels() == Shown.GetPixels());
		Test.Editor.StopPlay();
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A window that was minimised looks at the scripts and the content again when it is drawn again")
	{
		const FScriptBuildTest Build;
		FEditorWindowTest Test;
		Build.OpenIn(Test.Editor);
		Build.SetSteps({"Build Copy " + FFileHelper::PathToUtf8(Build.StageModule("First"))});
		std::string Error;
		const bool bHasStarted = Test.Editor.StartScriptBuild(Error);
		REQUIRE_MESSAGE(bHasStarted, Error);
		FScriptBuildTest::UpdateUntilEnded(Test.Editor);
		Test.RunFrames(3);
		REQUIRE(Test.Editor.GetGameModule() != nullptr);
		REQUIRE((Test.Editor.GetScriptsState() == FScriptsState{true, false}));
		FInputState& Input = Test.Window->GetWindow().GetInput();
		REQUIRE(Input.HasFocus());

		const std::filesystem::path Project = Build.GetProjectDirectory();
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("#pragma once\n", Project / "Source" / "Gate.h", Error), Error);
		REQUIRE_MESSAGE(FImageFile::SavePng(FImage(2, 2), Project / "Content" / "Red.png", Error), Error);
		Test.RunFrames(3);
		CHECK_FALSE(Test.Editor.GetScriptsState().bIsStale);
		CHECK_FALSE(Test.Window->GetUi().FindItem("ContentBrowser/Tile/Red.png").has_value());

		// Minimised from the front, and restored to it: the keyboard has come back before a frame is drawn.
		Test.Window->GetWindow().Minimize();
		REQUIRE_FALSE(Test.Window->HasArea());
		Test.RunFrame();
		Test.Window->GetWindow().Restore();
		Input.HandleFocusGained();
		Test.RunFrame();
		REQUIRE(Input.HasFocus());

		CHECK(Test.Editor.GetScriptsState().bIsStale);
		CHECK(Test.Window->GetUi().FindItem("ContentBrowser/Tile/Red.png").has_value());
	}

	TEST_CASE("A minimised window lets go of the game that its viewport gave its keys and mouse to")
	{
		FEditorWindowTest Test;
		WEntity* const Eye = Test.Editor.GetScene().CreateEntity("Eye");
		REQUIRE(Eye != nullptr);
		Eye->SetWorldLocation(FVector(0.0, 0.0, 10.0));
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
		WEntity* const Entity = Test.Editor.GetScene().CreateEntity("Reader");
		REQUIRE(Entity != nullptr);
		WEditorTestInputReaderComponent* const Reader = Entity->AddComponent<WEditorTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);
		Reader->Keys = {EKey::A};
		Test.RunFrames(3);
		const std::optional<FUiRectangle> Picture = Test.Window->GetUi().FindItem("Viewport");
		REQUIRE(Picture.has_value());

		// The game plays, the viewport is given the keyboard by a click, and A goes down.
		Test.Editor.StartPlay();
		FInputState& Input = Test.Window->GetWindow().GetInput();
		FPlatform::PollEvents();
		Input.HandleMouseMove(Picture->GetCenter());
		Test.DrawFrame();
		for (const EInputEvent Event : {EInputEvent::Pressed, EInputEvent::Released})
		{
			FPlatform::PollEvents();
			Input.HandleMouseButtonEvent(EMouseButton::Left, Event);
			Test.DrawFrame();
		}
		Test.RunFrames(2);
		FPlatform::PollEvents();
		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.RunFrames(2);
		std::vector<std::string>& Frames = FEditorTestInputRecord::Get().Frames;
		REQUIRE_FALSE(Frames.empty());
		CHECK(Frames.back().starts_with("A down |"));
		CHECK(std::count_if(Frames.begin(),
				  Frames.end(),
				  [](const std::string& Line) { return Line.starts_with("A pressed down |"); }) == 1);

		// Minimised, the window is drawn nothing, and the game, which goes on, sees A come up.
		Frames.clear();
		Test.Window->GetWindow().Minimize();
		Test.RunFrames(3);
		REQUIRE_FALSE(Frames.empty());
		CHECK(std::count_if(Frames.begin(),
				  Frames.end(),
				  [](const std::string& Line) { return Line.starts_with("A released up |"); }) == 1);
		CHECK(Frames.back().starts_with("A up |"));
		Test.Editor.StopPlay();
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A drop that waits, or the input of its frame, holds the imports up while the window is minimised")
	{
		FEditorWindowTest Test;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = CreateTestProject(Test.Editor, Directory.GetPath());
		REQUIRE(
			Test.Editor.ExecuteCommand("Asset.CreateFolder", ParseTestJson(R"({"Path": "Textures"})")).HasSucceeded());
		std::vector<std::filesystem::path> Downloads;
		for (const char* const Name : {"Wood.png", "Oak.png"})
		{
			Downloads.push_back(Directory.GetPath() / Name);
			std::string Error;
			REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), Downloads.back(), Error));
		}
		Test.RunFrames(3);
		const std::optional<FUiRectangle> Tiles = Test.Window->GetUi().FindItem("ContentBrowser/Tiles");
		const std::optional<FUiRectangle> Textures =
			Test.Window->GetUi().FindItem("ContentBrowser/Tree/Content/Textures");
		REQUIRE(Tiles.has_value());
		REQUIRE(Textures.has_value());
		FInputState& Input = Test.Window->GetWindow().GetInput();

		// A picture is dropped beside the tiles, and waits to be imported past the frame that shows it waiting: it
		// would be imported in the next frame that may import. Then another is dropped on the row of a folder, and the
		// window is minimised before a frame that is drawn has taken it, or has taken in the input of its frame, in
		// which the window lost the keyboard.
		FPlatform::PollEvents();
		Input.HandleMouseMove(Tiles->GetCenter());
		Input.HandleFilesDropped({FFileHelper::PathToUtf8(Downloads[0])});
		Test.DrawFrame();
		Test.RunFrame();
		FPlatform::PollEvents();
		SUBCASE("In the frame in which the window loses the keyboard, minimised before the next")
		{
			Input.HandleFocusLost();
			Input.HandleMouseMove(Textures->GetCenter());
			Input.HandleFilesDropped({FFileHelper::PathToUtf8(Downloads[1])});
			Test.DrawFrame();
			Test.Window->GetWindow().Minimize();
		}
		SUBCASE("In the frame in which the window is minimised, which draws nothing")
		{
			Input.HandleMouseMove(Textures->GetCenter());
			Input.HandleFilesDropped({FFileHelper::PathToUtf8(Downloads[1])});
			Test.Window->GetWindow().Minimize();
			Test.DrawFrame();
		}
		Test.RunFrames(4);

		// An import would change what the drop, and the input of its frame, are aimed at.
		CHECK_FALSE(std::filesystem::exists(Content / "Wood.png"));
		CHECK_FALSE(std::filesystem::exists(Content / "Textures" / "Oak.png"));

		Test.Window->GetWindow().Restore();
		Test.RunFrames(6);
		CHECK(std::filesystem::is_regular_file(Content / "Wood.png"));
		CHECK(std::filesystem::is_regular_file(Content / "Textures" / "Oak.png"));
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A window that was asked to close says so")
	{
		FEditorWindowTest Test;
		Test.RunFrame();

		Test.Window->GetWindow().RequestClose();

		CHECK(Test.Window->ShouldClose());
	}

	TEST_CASE("The editor's window cannot be opened while the platform layer is not running")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		std::string Error;

		const std::unique_ptr<FEditorWindow> Window = FEditorWindow::Create(Editor, FEditorWindowDescription(), Error);

		CHECK(Window == nullptr);
		CHECK(Error.find("FPlatform::Initialize") != std::string::npos);
	}

	TEST_CASE("The editor's window cannot be opened with a size of nothing")
	{
		const FScopedEditorTest EditorTest;
		const FScopedHeadlessPlatform Platform;
		FEditor Editor;
		FEditorWindowDescription Description;
		Description.Width = 0;
		std::string Error;

		const std::unique_ptr<FEditorWindow> Window = FEditorWindow::Create(Editor, Description, Error);

		CHECK(Window == nullptr);
		CHECK(Error == "a window cannot be 0 by 900 in size");
	}

	TEST_CASE("The editor's window can be opened again after it was closed")
	{
		{
			FEditorWindowTest First;
			First.RunFrame();
		}

		FEditorWindowTest Second;
		Second.RunFrame();

		CHECK(Second.Window->GetPicture() != nullptr);
		CHECK(CountLoggedErrors(Second.Capture) == 0);
	}
}
