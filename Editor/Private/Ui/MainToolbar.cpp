#include "Ui/MainToolbar.h"

#include "Assets/AssetManager.h"
#include "Editor.h"
#include "Play/PlayState.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiNewEntity.h"
#include "Ui/UiNewEntityPlace.h"
#include "Ui/UiPlayAction.h"
#include "Ui/UiRequests.h"
#include "Ui/UiTheme.h"

#include <array>
#include <format>
#include <string>
#include <string_view>

namespace
{
	/** What Dear ImGui knows the list of things to add by. */
	constexpr const char* AddMenuId = "##AddMenu";

	/** One line of the Add menu: what it says, and the name, the component and the mesh of the entity it makes. */
	struct FAddEntry
	{
		const char* Label;
		std::string_view EntityName;
		std::string_view ComponentClassName;
		std::string_view MeshPath;

		/** How far the new entity is tilted and turned, in degrees. */
		float Pitch = 0.0f;
		float Yaw = 0.0f;

		/** Where the new entity is put. */
		EUiNewEntityPlace Place = EUiNewEntityPlace::FocusPoint;
	};

	/** An entity with nothing on it is called what the outliner calls one. */
	constexpr FAddEntry EmptyEntity{"Empty Entity", "Entity", std::string_view(), std::string_view()};

	constexpr std::array<FAddEntry, 3> Shapes{{
		{"Cube", "Cube", "WStaticMeshComponent", FAssetManager::CubeShape},
		{"Sphere", "Sphere", "WStaticMeshComponent", FAssetManager::SphereShape},
		{"Plane", "Plane", "WStaticMeshComponent", FAssetManager::PlaneShape},
	}};

	// A sun that has just been added shines down at a slant, from over the left shoulder of someone who looks
	// along -Z, so that what it lights has a bright side, a dim side and a shadow to be seen.
	constexpr std::array<FAddEntry, 3> Lights{{
		{"Directional Light", "Directional Light", "WDirectionalLightComponent", std::string_view(), -50.0f, -30.0f},
		{"Point Light", "Point Light", "WPointLightComponent", std::string_view()},
		{"Sky Light", "Sky Light", "WSkyLightComponent", std::string_view()},
	}};

	// A camera is put where the viewport's camera is and turned as it is, so that the game is first seen as the
	// viewport shows the scene when the line is chosen.
	constexpr FAddEntry Camera{
		"Camera", "Camera", "WCameraComponent", std::string_view(), 0.0f, 0.0f, EUiNewEntityPlace::ViewportCamera};

	/** Lays out a line of the Add menu, and makes the entity if the line is chosen. */
	void AddMenuEntry(FUiFrame& Frame, const FAddEntry& Entry)
	{
		const bool bWasChosen = ImGui::MenuItem(Entry.Label);
		Frame.Items.NameLastItem(std::format("Toolbar/Add/{}", Entry.Label));
		if (!bWasChosen)
		{
			return;
		}

		FUiNewEntity NewEntity;
		NewEntity.Name = Entry.EntityName;
		NewEntity.ComponentClassName = Entry.ComponentClassName;
		NewEntity.MeshPath = Entry.MeshPath;
		NewEntity.Rotation.Pitch = Entry.Pitch;
		NewEntity.Rotation.Yaw = Entry.Yaw;
		NewEntity.Place = Entry.Place;
		FUiCommands::AddEntity(Frame.Editor, NewEntity);
	}

	/**
	 * Lays out a button of the toolbar that plays the game, and asks for an action if it is pressed.
	 *
	 * @param bIsEnabled Whether the state of the game lets the button be used.
	 * @param bIsChosen Whether the button shows what is in force, in the accent.
	 */
	void PlayButton(FUiFrame& Frame,
		const char* Label,
		const char* ItemName,
		const char* Tooltip,
		bool bIsEnabled,
		bool bIsChosen,
		EUiPlayAction Action)
	{
		ImGui::SameLine();
		if (bIsChosen)
		{
			FUiTheme::PushChosenButtonColors();
		}
		ImGui::BeginDisabled(!bIsEnabled);
		if (ImGui::Button(Label))
		{
			Frame.Requests.PlayAction = Action;
		}
		ImGui::EndDisabled();
		if (bIsChosen)
		{
			FUiTheme::PopChosenButtonColors();
		}
		ImGui::SetItemTooltip("%s", Tooltip);
		Frame.Items.NameLastItem(ItemName);
	}
}

void FMainToolbar::Draw(FUiFrame& Frame)
{
	// As high as a row of buttons with the room of a window around it, and as wide as the main window.
	const float Height = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 2.0f;
	constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
	// The bar shows no title. The name is what the list of windows calls it that Ctrl+Tab goes through.
	if (ImGui::BeginViewportSideBar("Toolbar###MainToolbar", ImGui::GetMainViewport(), ImGuiDir_Up, Height, Flags))
	{
		// While a game plays, what is shown is its copy, and the scene being edited waits unsaved.
		ImGui::BeginDisabled(Frame.Editor.IsPlaying());
		if (ImGui::Button("Save"))
		{
			Frame.Requests.bSave = true;
		}
		ImGui::EndDisabled();
		ImGui::SetItemTooltip("Save the scene and the materials that were changed (Ctrl+S)");
		Frame.Items.NameLastItem("Toolbar/Save");

		ImGui::SameLine();
		if (ImGui::Button("Add"))
		{
			ImGui::OpenPopup(AddMenuId);
		}
		Frame.Items.NameLastItem("Toolbar/Add");
		DrawAddMenu(Frame);

		// What plays the game stands apart from what edits the scene.
		ImGui::SameLine();
		ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
		DrawPlayButtons(Frame);
	}
	ImGui::End();
}

void FMainToolbar::DrawPlayButtons(FUiFrame& Frame)
{
	const EPlayState State = Frame.Editor.GetPlayState();
	const bool bIsStopped = State == EPlayState::Stopped;
	const bool bIsPaused = State == EPlayState::Paused;

	// Play is in the accent while a game exists; it lets a paused game go on.
	PlayButton(Frame,
		"Play",
		"Toolbar/Play",
		bIsPaused ? "Let the game go on (Alt+P)" : "Play the game in the viewport (Alt+P)",
		State != EPlayState::Playing,
		!bIsStopped,
		bIsPaused ? EUiPlayAction::Resume : EUiPlayAction::Start);
	PlayButton(Frame,
		"Pause",
		"Toolbar/Pause",
		"Pause the game",
		!bIsStopped,
		bIsPaused,
		bIsPaused ? EUiPlayAction::Resume : EUiPlayAction::Pause);
	PlayButton(Frame,
		"Stop",
		"Toolbar/Stop",
		"Stop the game and put the scene back as it was (Esc)",
		!bIsStopped,
		false,
		EUiPlayAction::Stop);
	PlayButton(Frame,
		"Step Frame",
		"Toolbar/StepFrame",
		"Play one frame of the paused game",
		bIsPaused,
		false,
		EUiPlayAction::StepFrame);
}

void FMainToolbar::DrawAddMenu(FUiFrame& Frame)
{
	if (!ImGui::BeginPopup(AddMenuId))
	{
		return;
	}

	AddMenuEntry(Frame, EmptyEntity);

	ImGui::SeparatorText("Shapes");
	for (const FAddEntry& Shape : Shapes)
	{
		AddMenuEntry(Frame, Shape);
	}

	ImGui::SeparatorText("Lights");
	for (const FAddEntry& Light : Lights)
	{
		AddMenuEntry(Frame, Light);
	}

	ImGui::SeparatorText("Cameras");
	AddMenuEntry(Frame, Camera);
	ImGui::EndPopup();
}
