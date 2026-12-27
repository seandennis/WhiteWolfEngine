#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// The mark of the keyboard is the frame that Dear ImGui draws around what Space and Enter press. While it is shown,
// Space presses what it is on, and is not the key that switches what the gizmo does. The user interface gives some text
// fields the keyboard without a click: the field of a renaming in the outliner, the fields of the windows that have to
// be answered, the search field of the list of component classes and that of the Content Drawer. Each of them leaves
// the mark as it found it, however it is done with, from the frame in which it is: hidden where it was hidden, so that
// Space switches the gizmo again and presses nothing, and shown where the user had shown it, so that Space is still the
// mark's. The drawer is also tested with its own tests.

namespace
{
	/** Returns the name of the row of an entity in the outliner. */
	std::string Row(int64 EntityId)
	{
		return std::format("Outliner/{}", EntityId);
	}

	/** Creates an entity through a command, selects it alone and returns its identifier. */
	int64 CreateSelectedEntity(FEditorUiTest& Test, std::string_view Name)
	{
		const int64 EntityId =
			RunCommand(Test, "Entity.Create", std::format(R"({{"Name": "{}"}})", Name)).FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrames(3);
		return EntityId;
	}

	/** Returns the name of an entity, which the test expects to be there. */
	std::string GetName(const FEditorUiTest& Test, int64 EntityId)
	{
		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(EntityId);
		REQUIRE(Entity != nullptr);
		return Entity->GetName();
	}

	/**
	 * Clicks the picture of the viewport, where the scene has nothing, which hides the mark of the keyboard as every
	 * click on an item does, and makes sure that the gizmo moves things: Space makes it turn them.
	 */
	void HideKeyboardMark(FEditorUiTest& Test)
	{
		Test.Click("Viewport");
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
	}

	/**
	 * Shows the mark of the keyboard, on the Import button of the Content Browser panel, beside the button that is
	 * clicked to take the keyboard there: Space presses Import while the mark is on it.
	 */
	void ShowKeyboardMarkOnImport(FEditorUiTest& Test)
	{
		Test.Click("ContentBrowser/Refresh");
		Test.PressKey(EKey::Left);
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
	}

	/** Presses Space, which the test expects to switch the gizmo to its next mode, with the mark hidden. */
	void CheckSpaceSwitchesGizmo(FEditorUiTest& Test)
	{
		const EGizmoMode Before = Test.Editor.GetGizmoSettings().Mode;
		Test.PressKey(EKey::Space);
		CHECK(Test.Editor.GetGizmoSettings().Mode == FGizmoSettings::GetNextMode(Before));
	}

	/**
	 * Presses a key, lets go of it in the next frame and presses Space in the frame after that, which the test expects
	 * to switch the gizmo to its next mode. The menu bar asks for Space in a frame that begins with the mark hidden,
	 * and the library gives a key to whoever asked for it in the frame before: so the mark has to be hidden in the
	 * frame in which the key went down, as whatever the key ends releases the keyboard in that frame.
	 */
	void PressKeyThenSpace(FEditorUiTest& Test, EKey Key)
	{
		Test.Input.HandleKeyEvent(Key, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(Key, EInputEvent::Released);
		Test.DrawFrame();
		const EGizmoMode Before = Test.Editor.GetGizmoSettings().Mode;
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrames(3);
		CHECK(Test.Editor.GetGizmoSettings().Mode == FGizmoSettings::GetNextMode(Before));
	}

	/** Presses Space, which the test expects to be the mark's: the gizmo does what it did. */
	void CheckSpaceIsMarks(FEditorUiTest& Test)
	{
		const EGizmoMode Before = Test.Editor.GetGizmoSettings().Mode;
		Test.PressKey(EKey::Space);
		CHECK(Test.Editor.GetGizmoSettings().Mode == Before);
	}

	/** Begins to rename the entity that is selected, with F2, and types a name. */
	void BeginRenaming(FEditorUiTest& Test, std::string_view Name)
	{
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type(Name);
	}

	/** A window that has to be answered and whose field has the keyboard when it opens. */
	struct FWindowCase
	{
		/** What the window is called. */
		const char* Title;

		/** The window's field that has the keyboard, which is an item while the window is open. */
		const char* Field;

		/** Opens the window, with what it needs to be answered. */
		void (*Open)(FContentBrowserTest& Test);

		/** Types into the field what Enter then confirms, after which the window closes. */
		void (*Answer)(FContentBrowserTest& Test);
	};

	const std::vector<FWindowCase> WindowCases = {
		{"Save Scene As",
			"SaveScene/Path",
			[](FContentBrowserTest& Test) { Test.PressKey(EKey::S, {EKey::LeftControl, EKey::LeftShift}); },
			[](FContentBrowserTest& Test)
			{
				Test.Type("Town");
			}},
		{"Open Scene",
			"OpenScene/Path",
			[](FContentBrowserTest& Test)
			{
				RunCommand(Test, "Scene.Save", R"({"Path": "Town.wwscene"})");
				RunCommand(Test, "Scene.New");
				Test.PressKey(EKey::O, {EKey::LeftControl});
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type("Town.wwscene");
			}},
		{"New Project",
			"NewProject/Name",
			[](FContentBrowserTest& Test)
			{
				Test.Click("Menu/File");
				Test.Click("Menu/File/New Project...");
			},
			// The window suggests the directory of the test's own project, in its temporary directory.
			[](FContentBrowserTest& Test)
			{
				Test.Type("Tetris");
			}},
		{"Open Project",
			"OpenProject/Path",
			[](FContentBrowserTest& Test)
			{
				Test.Click("Menu/File");
				Test.Click("Menu/File/Open Project...");
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type(FFileHelper::PathToUtf8(Test.Content.parent_path()));
			}},
		{"New Material",
			"NewMaterial/Path",
			[](FContentBrowserTest& Test)
			{
				Test.Click("Menu/File");
				Test.Click("Menu/File/New Material...");
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type("Brick");
			}},
		{"Create Prefab",
			"CreatePrefab/Path",
			[](FContentBrowserTest& Test)
			{
				// The entity shows a cube, a way from where the viewport looks, so that the picture of its prefab is
		        // drawn without a word once the Content Browser selects its file.
				const int64 Crate = AddShape(Test, "Crate", FAssetManager::CubeShape, FVector(0.0, -50.0, 0.0));
				Test.DrawFrames(3);
				Test.Click(Row(Crate), EMouseButton::Right);
				Test.Click("Outliner/Menu/Create Prefab...");
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type("Barrel");
			}},
		{"New Folder",
			"NewFolder/Path",
			[](FContentBrowserTest& Test)
			{
				Test.Click("ContentBrowser/Tree/Content", EMouseButton::Right);
				Test.Click("ContentBrowser/Menu/New Folder...");
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type("Props");
			}},
		{"New Script",
			"NewScript/Name",
			[](FContentBrowserTest& Test)
			{
				Test.Click("Menu/Tools");
				Test.Click("Menu/Tools/New Script...");
			},
			[](FContentBrowserTest& Test)
			{
				Test.Type("Mover");
			}},
		{"Import",
			"Import/Source",
			[](FContentBrowserTest& Test) { Test.Click("ContentBrowser/Import"); },
			[](FContentBrowserTest& Test)
			{
				Test.Type(FFileHelper::PathToUtf8(Test.WriteDownload("Oak.png")));
			}},
	};
}

TEST_SUITE("FUiKeyboardFocus")
{
	TEST_CASE("However a renaming ends, it leaves the keyboard's mark hidden as it was: Space is the gizmo's after")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		// The row of the name has the row of another entity below it.
		const int64 Player = CreateSelectedEntity(Test, "Player");
		RunCommand(Test, "Entity.Create", R"({"Name": "Enemy"})");
		Test.Editor.SetSelection({Player});
		Test.DrawFrames(3);
		BeginRenaming(Test, "Hero");

		SUBCASE("Enter gives the name, and the keyboard is released in its frame")
		{
			PressKeyThenSpace(Test, EKey::Enter);
			CHECK(GetName(Test, Player) == "Hero");
		}
		SUBCASE("Escape keeps the name, and the keyboard is released in its frame")
		{
			PressKeyThenSpace(Test, EKey::Escape);
			CHECK(GetName(Test, Player) == "Player");
		}
		SUBCASE("Tab gives the name, and takes the keyboard to the row below, where it shows the mark")
		{
			// The library moves the keyboard on in the frame after the one in which Tab went down, and the field is
			// left and the keyboard released then, a frame later than with Enter.
			Test.PressKey(EKey::Tab);
			CHECK(GetName(Test, Player) == "Hero");
			CheckSpaceSwitchesGizmo(Test);
		}

		// Space renamed nothing again, and pressed no row: the selection is as it was.
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A press on the bar that the outliner is scrolled with gives the name, and leaves Space the gizmo's key")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		// More entities than the outliner has room for, the first of them selected.
		WScene& Scene = Test.Editor.GetScene();
		const int64 First = Scene.CreateEntity("First")->GetId();
		constexpr int32 FurtherRowCount = 60;
		for (int32 Index = 0; Index < FurtherRowCount; ++Index)
		{
			Scene.CreateEntity("Thing");
		}
		Test.Editor.SetSelection({First});
		// The bar to scroll with comes a frame after the rows.
		Test.DrawFrames(3);
		const FUiRectangle FirstRow = Test.RequireItem(Row(First));
		const double EyeRight = Test.RequireItem(Row(First) + "/Eye").Right;
		BeginRenaming(Test, "Hero");

		// The bar is the last of the outliner, between the eyes of its rows and the edge of the window, and reaches
		// down to the Details panel. Unlike a click on an item, a press on it does not hide the mark of the keyboard,
		// which the field showed: it takes the keyboard from the field and leaves the mark as it is.
		const double WindowRight = Test.RequireItem("StatusBar").Right;
		const double PanelBottom = Test.RequireItem("Tab/Details").Top;
		const FVector2D LowOnBar(
			WindowRight - (WindowRight - EyeRight) / 4.0, FirstRow.Top + (PanelBottom - FirstRow.Top) * 0.75);
		Test.ClickAt(LowOnBar);

		REQUIRE_FALSE(Test.HasItem(Row(First)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(GetName(Test, First) == "Hero");
		CheckSpaceSwitchesGizmo(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming whose row goes out of sight leaves the keyboard's mark hidden as it was")
	{
		FEditorUiTest Test;
		HideKeyboardMark(Test);
		const int64 Folder = CreateSelectedEntity(Test, "Folder");
		const int64 Player = CreateSelectedEntity(Test, "Player");
		RunCommand(Test, "Entity.Create", std::format(R"({{"Name": "Inside", "Parent": {}}})", Folder));
		Test.DrawFrames(3);
		// The row of the folder is closed, and its arrow is clicked before the renaming, which hides the mark as well.
		const FUiRectangle FolderRow = Test.RequireItem(Row(Folder));
		Test.ClickAt(FVector2D(FolderRow.Left + 8.0, FolderRow.GetCenter().y));
		REQUIRE(Test.HasItem(Row(Player)));
		BeginRenaming(Test, "Hero");

		// What an agent does while the name is typed takes the row of the name out of sight, which ends the renaming:
		// the field is not laid out, and says nothing.
		SUBCASE("Moved below the row that is closed")
		{
			RunCommand(Test, "Entity.SetParent", std::format(R"({{"Entity": {}, "Parent": {}}})", Player, Folder));
			Test.DrawFrames(3);
			CHECK(GetName(Test, Player) == "Hero");
		}
		SUBCASE("Deleted")
		{
			RunCommand(Test, "Entity.Delete", std::format(R"({{"Entity": {}}})", Player));
			Test.DrawFrames(3);
		}

		REQUIRE_FALSE(Test.HasItem(Row(Player)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CheckSpaceSwitchesGizmo(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming that Ctrl+Tab ends gives the name, and the outliner holds the keyboard no longer")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		const int64 Player = CreateSelectedEntity(Test, "Player");

		SUBCASE("To the picture of the viewport, which had the keyboard before the outliner")
		{
			// Ctrl+Tab shows the mark as it takes the keyboard to the window, in the frame in which Ctrl is let go,
			// which ends the renaming in that frame: the mark is hidden again with the field's.
			BeginRenaming(Test, "Hero");
			Test.PressKey(EKey::Tab, {EKey::LeftControl});
			REQUIRE(Test.HasItem("Outliner/Search"));
			CHECK(GetName(Test, Player) == "Hero");
			CheckSpaceSwitchesGizmo(Test);
		}
		SUBCASE("To the Details panel, which shares the outliner's place, with the outliner going behind it")
		{
			DockOutlinerWithDetails(Test);
			// The Details panel had the keyboard before the outliner: Ctrl+Tab goes back to it, and brings it in front.
			Test.Click("Tab/Details");
			Test.Click("Tab/Outliner");
			BeginRenaming(Test, "Hero");

			// Ctrl+Tab shows the tab that it would go to while Ctrl is held: the outliner is out of sight from the
			// press of Tab on, and the renaming ends then. The mark that Ctrl+Tab shows when Ctrl is let go comes
			// after, and is Ctrl+Tab's own, as without a renaming. A click hides it.
			Test.PressKey(EKey::Tab, {EKey::LeftControl});
			REQUIRE_FALSE(Test.HasItem("Outliner/Search"));
			CHECK(GetName(Test, Player) == "Hero");
			Test.Click("Viewport");

			// The outliner that went out of sight holds the keyboard no longer: the next window is the first to ask,
			// and finds the mark hidden.
			Test.PressKey(EKey::O, {EKey::LeftControl});
			REQUIRE(Test.HasItem("OpenScene/Path"));
			Test.PressKey(EKey::Escape);
			REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));
			CheckSpaceSwitchesGizmo(Test);
		}

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming that is given up for a window leaves the keyboard's mark hidden once the window is answered")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		const int64 Player = CreateSelectedEntity(Test, "Player");

		// F2 and Ctrl+O in two frames that follow each other: the window has the keyboard, and the renaming is given up
		// before its field shows anything.
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("OpenScene/Path"));
		REQUIRE_FALSE(Test.HasItem("Outliner/Rename"));

		PressKeyThenSpace(Test, EKey::Escape);
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(GetName(Test, Player) == "Player");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window that opens over a renaming leaves the keyboard's mark as it was before the renaming")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		BeginRenaming(Test, "Hero");

		// The window takes the keyboard from the field of the name, which has shown the mark, and the name is given.
		// The mark is as it was before the renaming once the window is answered, not as the window found it.
		Test.PressKey(EKey::O, {EKey::LeftControl});
		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(GetName(Test, Player) == "Hero");

		PressKeyThenSpace(Test, EKey::Escape);
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming leaves the keyboard's mark shown where the user showed it: Space is still the mark's")
	{
		FContentBrowserTest Test;
		ShowKeyboardMarkOnImport(Test);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		// F2 is the menu bar's key on a button of the Content Browser.
		BeginRenaming(Test, "Hero");

		Test.PressKey(EKey::Enter);

		CHECK(GetName(Test, Player) == "Hero");
		CheckSpaceIsMarks(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window that has to be answered leaves the keyboard's mark hidden as it was, confirmed or given up")
	{
		for (const FWindowCase& Case : WindowCases)
		{
			for (const EKey Answer : {EKey::Enter, EKey::Escape})
			{
				const std::string AnswerName = Answer == EKey::Enter ? "Enter" : "Escape";
				INFO("Window: ", std::string(Case.Title), ", answered with ", AnswerName);
				FContentBrowserTest Test;
				HideKeyboardMark(Test);
				Case.Open(Test);
				REQUIRE(Test.HasItem(Case.Field));
				if (Answer == EKey::Enter)
				{
					Case.Answer(Test);
				}

				// The window closes, and releases the keyboard, in the frame of the key.
				PressKeyThenSpace(Test, Answer);
				// Space opened nothing again.
				CHECK_FALSE(Test.HasItem(Case.Field));

				// The window holds the keyboard no longer, also where what it made took the keyboard to a view of the
				// content, which has nothing that the mark could be on: the next window that asks for it is the first,
				// and finds the mark hidden once more, after a click that took the keyboard to the picture.
				Test.Click("Viewport");
				Test.PressKey(EKey::O, {EKey::LeftControl});
				REQUIRE(Test.HasItem("OpenScene/Path"));
				Test.PressKey(EKey::Escape);
				REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));
				CheckSpaceSwitchesGizmo(Test);
				CHECK(CountLoggedProblems(Test.Capture) == 0);
			}
		}
	}

	TEST_CASE("A window that opens another in its place leaves the keyboard's mark hidden once that one is answered")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		Test.Click("Menu/File");
		Test.Click("Menu/File/Open Project...");
		REQUIRE(Test.HasItem("OpenProject/Path"));

		// Tab takes the keyboard from the empty field to New Project..., past Open, which cannot be pressed while the
		// field is empty, and shows the mark on it. Space presses it: the window closes, and the next opens.
		Test.PressKey(EKey::Tab);
		Test.PressKey(EKey::Space);
		REQUIRE_FALSE(Test.HasItem("OpenProject/Path"));
		REQUIRE(Test.HasItem("NewProject/Name"));

		PressKeyThenSpace(Test, EKey::Escape);
		CHECK_FALSE(Test.HasItem("NewProject/Name"));
		CHECK_FALSE(Test.HasItem("OpenProject/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window that the library closes for another opened in the same frame holds the keyboard no longer")
	{
		FEditorUiTest Test;
		HideKeyboardMark(Test);

		// Ctrl+S, for a scene without a file, and Ctrl+O within one frame. The window that saves the scene is laid out
		// first, and asks for the keyboard; the window that opens a scene is laid out after it, in its place, which
		// closes the first.
		Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::S, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::S, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("OpenScene/Path"));
		REQUIRE_FALSE(Test.HasItem("SaveScene/Path"));

		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));

		// Neither window holds the keyboard: the mark is hidden, as it was before them.
		CheckSpaceSwitchesGizmo(Test);
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window leaves the keyboard's mark shown where the user showed it: Space presses what it is on")
	{
		FContentBrowserTest Test;
		ShowKeyboardMarkOnImport(Test);
		Test.PressKey(EKey::O, {EKey::LeftControl});
		REQUIRE(Test.HasItem("OpenScene/Path"));

		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));

		// The keyboard is back on the button, with its mark.
		CheckSpaceIsMarks(Test);
		CHECK(Test.HasItem("Import/Source"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A mark that Escape took off the button it was on is hidden after a window as it was before")
	{
		FContentBrowserTest Test;
		ShowKeyboardMarkOnImport(Test);
		// Escape over the panel takes the keyboard from the button: the mark is on nothing, and cannot be seen.
		Test.PressKey(EKey::Escape);
		Test.PressKey(EKey::O, {EKey::LeftControl});
		REQUIRE(Test.HasItem("OpenScene/Path"));

		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));

		// The keyboard is back on the button, without its mark: Space does not press it.
		CheckSpaceSwitchesGizmo(Test);
		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The list of component classes leaves the keyboard's mark hidden, chosen from with the keyboard or not")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		const int64 Lamp = CreateSelectedEntity(Test, "Lamp");
		Test.Click("Details/AddComponent");
		REQUIRE(Test.HasItem("Details/AddComponent/Search"));
		const WEntity* Entity = Test.Editor.GetScene().FindEntityById(Lamp);
		REQUIRE(Entity->GetComponents().empty());

		// The key that closes the list releases the keyboard in its frame. The keyboard is then on the button that
		// opened the list, without the mark: Space does not open the list again.
		SUBCASE("Down to the class that was searched for, which shows the mark there, and Enter")
		{
			Test.Type("point");
			Test.PressKey(EKey::Down);
			PressKeyThenSpace(Test, EKey::Enter);
			Entity = Test.Editor.GetScene().FindEntityById(Lamp);
			REQUIRE(Entity->GetComponents().size() == 1);
			CHECK(Entity->GetComponents().front()->GetClass()->GetName() == "WPointLightComponent");
		}
		SUBCASE("Escape, which ends the typing, and Escape again, which closes the list")
		{
			Test.PressKey(EKey::Escape);
			REQUIRE(Test.HasItem("Details/AddComponent/Search"));
			PressKeyThenSpace(Test, EKey::Escape);
			CHECK(Test.Editor.GetScene().FindEntityById(Lamp)->GetComponents().empty());
		}

		CHECK_FALSE(Test.HasItem("Details/AddComponent/Search"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The list of component classes holds the keyboard no longer once its panel goes behind another tab")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		CreateSelectedEntity(Test, "Lamp");
		DockOutlinerWithDetails(Test);
		Test.Click("Tab/Details");
		Test.Click("Details/AddComponent");
		REQUIRE(Test.HasItem("Details/AddComponent/Search"));

		// Ctrl and Tab twice go back past the Details panel to the outliner, which had the keyboard before it. Ctrl+Tab
		// shows the tab that it would go to while Ctrl is held, so the Details panel is out of sight from the second
		// press of Tab, with the list in it. The library then closes the list, whose window has the keyboard and was
		// not laid out, and gives the keyboard back to the panel, which is in sight for that frame and sees the list
		// closed. Letting go of Ctrl shows Ctrl+Tab's own mark, which a click hides.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.PressKey(EKey::Tab);
		Test.PressKey(EKey::Tab);
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("Outliner/Search"));
		REQUIRE_FALSE(Test.HasItem("Details/AddComponent"));
		Test.Click("Viewport");

		// The list holds the keyboard no longer: the next window is the first to ask, and finds the mark hidden.
		Test.PressKey(EKey::O, {EKey::LeftControl});
		REQUIRE(Test.HasItem("OpenScene/Path"));
		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));
		CheckSpaceSwitchesGizmo(Test);
		CHECK_FALSE(Test.HasItem("Details/AddComponent/Search"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The list of component classes leaves the keyboard's mark shown where the user showed it")
	{
		FEditorUiTest Test;
		CreateSelectedEntity(Test, "Lamp");
		// A click into the field that the Details panel is searched with takes the keyboard there, Escape ends the
		// typing, and the arrow to the left takes the keyboard to the button that opens the list, and shows the mark.
		Test.Click("Details/Search");
		Test.PressKey(EKey::Escape);
		Test.PressKey(EKey::Left);
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);

		// Space presses the button, and the list opens with the keyboard in its field. Escape ends the typing, and
		// Escape again closes the list.
		Test.PressKey(EKey::Space);
		REQUIRE(Test.HasItem("Details/AddComponent/Search"));
		Test.PressKey(EKey::Escape);
		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("Details/AddComponent/Search"));

		// The keyboard is back on the button, with the mark: Space presses it, and the list opens again.
		CheckSpaceIsMarks(Test);
		CHECK(Test.HasItem("Details/AddComponent/Search"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window over the open drawer leaves the keyboard's mark as the drawer has it, until the drawer closes")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		Test.PressKey(EKey::Space, {EKey::LeftControl});
		REQUIRE(Test.HasItem("ContentDrawer"));
		Test.PressKey(EKey::O, {EKey::LeftControl});
		REQUIRE(Test.HasItem("OpenScene/Path"));

		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));
		REQUIRE(Test.HasItem("ContentDrawer"));

		// The keyboard is back in the drawer, on its search field, with the mark that the field showed when the drawer
		// opened: Space presses the field.
		CheckSpaceIsMarks(Test);
		REQUIRE(Test.HasItem("ContentDrawer"));

		// The drawer that closes hides the mark, as it was before the drawer opened.
		Test.PressKey(EKey::Space, {EKey::LeftControl});
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));
		CheckSpaceSwitchesGizmo(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A drawer that loses the keyboard hides the keyboard's mark again in that frame: Space is soon the gizmo's")
	{
		FContentBrowserTest Test;
		// More entities than the outliner has room for. The first is clicked, so that the keyboard is on its row
		// whenever the outliner has it, and the picture after it, which hides the mark of the keyboard.
		WScene& Scene = Test.Editor.GetScene();
		const int64 First = Scene.CreateEntity("First")->GetId();
		constexpr int32 FurtherRowCount = 60;
		for (int32 Index = 0; Index < FurtherRowCount; ++Index)
		{
			Scene.CreateEntity("Thing");
		}
		// The bar to scroll with comes a frame after the rows.
		Test.DrawFrames(3);
		Test.Click(Row(First));
		HideKeyboardMark(Test);
		Test.PressKey(EKey::Space, {EKey::LeftControl});
		REQUIRE(Test.HasItem("ContentDrawer"));

		// A press low on the bar that the outliner is scrolled with takes the keyboard from the drawer and leaves the
		// mark that the drawer's field showed, which a click on an item would hide. The drawer is laid out in the frame
		// of the press and closes at its end.
		const FUiRectangle FirstRow = Test.RequireItem(Row(First));
		const double EyeRight = Test.RequireItem(Row(First) + "/Eye").Right;
		const double WindowRight = Test.RequireItem("StatusBar").Right;
		const double PanelBottom = Test.RequireItem("Tab/Details").Top;
		const FVector2D LowOnBar(
			WindowRight - (WindowRight - EyeRight) / 4.0, FirstRow.Top + (PanelBottom - FirstRow.Top) * 0.75);
		REQUIRE(LowOnBar.y < Test.RequireItem("ContentDrawer").Top);
		Test.MoveMouse(LowOnBar);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(Test.HasItem("ContentDrawer"));

		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));

		// The menu bar asks for Space in a frame that begins with the mark hidden, and the library gives a key to
		// whoever asked for it in the frame before: with the mark hidden in the frame of the press, Space is the
		// gizmo's two frames later, as it is taken in here.
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrames(3);

		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The drawer that opens in the frame in which a renaming ends finds the keyboard's mark that it hid")
	{
		FContentBrowserTest Test;
		HideKeyboardMark(Test);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		BeginRenaming(Test, "Hero");

		// Ctrl+Enter, which ends the typing of a name as Enter does, and Space within the same frame: the renaming ends
		// and hides the mark that its field showed, and then the drawer opens.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("ContentDrawer"));
		CHECK(GetName(Test, Player) == "Hero");

		Test.PressKey(EKey::Space, {EKey::LeftControl});
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));

		CheckSpaceSwitchesGizmo(Test);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
