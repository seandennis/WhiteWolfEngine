#include "Commands/ViewportCommands.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandPicture.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandTargets.h"
#include "Commands/CommandVectors.h"
#include "Commands/CommandWhilePlaying.h"
#include "Editor.h"
#include "EditorGraphics.h"
#include "Json/JsonValue.h"
#include "Math/Box.h"
#include "Object/ObjectPtr.h"
#include "Reflection/PropertyValueTraits.h"
#include "Rendering/CameraView.h"
#include "Rendering/Image.h"
#include "Rendering/SceneViewMode.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Viewport/EntityMeshBounds.h"
#include "Viewport/ViewportCamera.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/** A way of shading the scene, and what commands call it. */
	struct FViewModeName
	{
		ESceneViewMode Mode;
		std::string_view Name;
	};

	/**
	 * The radius of the smallest ball that the camera is brought to look at, in metres: an entity that shows
	 * nothing, or something tiny, is looked at from about an arm's length and not from inside it.
	 */
	constexpr double MinFocusRadius = 0.5;

	/**
	 * The largest picture that Viewport.Capture takes either way, in pixels: a surface of that size takes hundreds of
	 * megabytes.
	 */
	constexpr int64 MaxCaptureSize = 4096;

	/** The size of a picture that Viewport.Capture is not given a size for. */
	constexpr int64 DefaultCaptureWidth = 960;
	constexpr int64 DefaultCaptureHeight = 540;

	constexpr std::array<FViewModeName, 5> ViewModeNames{{
		{ESceneViewMode::Lit, "Lit"},
		{ESceneViewMode::Unlit, "Unlit"},
		{ESceneViewMode::Wireframe, "Wireframe"},
		{ESceneViewMode::AmbientOcclusion, "AmbientOcclusion"},
		{ESceneViewMode::ShadowCascades, "ShadowCascades"},
	}};

	std::string_view GetViewModeName(ESceneViewMode Mode)
	{
		for (const FViewModeName& Entry : ViewModeNames)
		{
			if (Entry.Mode == Mode)
			{
				return Entry.Name;
			}
		}
		WW_CHECKF(false, "A view mode has no name for commands");
		return std::string_view();
	}

	std::optional<ESceneViewMode> FindViewMode(std::string_view Name)
	{
		for (const FViewModeName& Entry : ViewModeNames)
		{
			if (Entry.Name == Name)
			{
				return Entry.Mode;
			}
		}
		return std::nullopt;
	}

	/**
	 * Reads an argument that is an angle or an amount, as a float.
	 *
	 * @return False, with the reason in OutError, if the argument is not a finite number that a float can hold.
	 */
	bool ReadNumber(const FCommandArguments& Arguments, std::string_view Name, float& OutNumber, std::string& OutError)
	{
		std::string Reason;
		if (!TPropertyValueTraits<float>::FromJson(Arguments.GetJson(Name), OutNumber, Reason) ||
			!std::isfinite(OutNumber))
		{
			OutError = std::format("{} must be a finite number.", Name);
			return false;
		}
		return true;
	}

	/**
	 * Reads one of the sizes of a picture, which may be left out.
	 *
	 * @return False, with the reason in OutError, if the size is not from 1 to MaxCaptureSize pixels.
	 */
	bool ReadCaptureSize(const FCommandArguments& Arguments,
		std::string_view Name,
		int64 DefaultSize,
		int32& OutSize,
		std::string& OutError)
	{
		const int64 Size = Arguments.Has(Name) ? Arguments.GetInteger(Name) : DefaultSize;
		if (Size < 1 || Size > MaxCaptureSize)
		{
			OutError = std::format("{} must be from 1 to {} pixels, and {} was given.", Name, MaxCaptureSize, Size);
			return false;
		}
		OutSize = static_cast<int32>(Size);
		return true;
	}

	FCommandResult Capture(FEditor& Editor, const FCommandArguments& Arguments)
	{
		int32 Width = 0;
		int32 Height = 0;
		std::string Error;
		if (!ReadCaptureSize(Arguments, "Width", DefaultCaptureWidth, Width, Error) ||
			!ReadCaptureSize(Arguments, "Height", DefaultCaptureHeight, Height, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}
		std::filesystem::path File;
		if (!FCommandPicture::ReadPath(Arguments, File, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		FImage Picture;
		if (!Editor.GetGraphics().DrawPicture(Editor.GetScene(),
				Editor.GetPictureView(),
				Editor.GetViewMode(),
				Editor.GetHiddenEntities(),
				Width,
				Height,
				Picture,
				Error))
		{
			return FCommandResult::Failure(std::format("No picture could be drawn: {}.", Error));
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Width", Width);
		Value.SetMember("Height", Height);
		Value.SetMember("Playing", Editor.IsPlaying());
		// Whose eyes the picture is seen through: the game's camera while a game shows it, the editor's otherwise.
		Value.SetMember("View", Editor.IsGameCameraShown() ? "Game" : "Editor");
		if (Editor.IsPlaying())
		{
			// Which moment of the game the picture shows.
			Value.SetMember("Frame", Editor.GetScene().GetPlayedFrameCount());
		}
		return FCommandPicture::Finish(Editor, Picture, File, std::move(Value));
	}

	FCommandResult GetCamera(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const FViewportCamera& Camera = Editor.GetViewportCamera();

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Location", TPropertyValueTraits<FVector>::ToJson(Camera.Location));
		Value.SetMember("Yaw", Camera.Yaw);
		Value.SetMember("Pitch", Camera.Pitch);
		Value.SetMember("FieldOfView", Camera.VerticalFieldOfView);
		Value.SetMember("Exposure", Camera.Exposure);
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult SetCamera(FEditor& Editor, const FCommandArguments& Arguments)
	{
		FViewportCamera Camera = Editor.GetViewportCamera();
		std::string Error;

		if (Arguments.Has("Location") && !FCommandVectors::ReadPosition(Arguments, "Location", Camera.Location, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		if (Arguments.Has("Yaw") && !ReadNumber(Arguments, "Yaw", Camera.Yaw, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		if (Arguments.Has("Pitch"))
		{
			if (!ReadNumber(Arguments, "Pitch", Camera.Pitch, Error))
			{
				return FCommandResult::Failure(std::move(Error));
			}
			if (std::abs(Camera.Pitch) > FViewportCamera::MaxPitch)
			{
				return FCommandResult::Failure(
					std::format("Pitch must be between -{0} and {0} degrees, and {1} was given.",
						FViewportCamera::MaxPitch,
						Camera.Pitch));
			}
		}

		if (Arguments.Has("LookAt"))
		{
			if (Arguments.Has("Yaw") || Arguments.Has("Pitch"))
			{
				return FCommandResult::Failure(
					"LookAt says which way the camera faces, so Yaw and Pitch cannot be given with it.");
			}

			FVector Target(0.0);
			if (!FCommandVectors::ReadPosition(Arguments, "LookAt", Target, Error))
			{
				return FCommandResult::Failure(std::move(Error));
			}
			if (!Camera.LookAt(Target))
			{
				return FCommandResult::Failure("The camera cannot look at the point it is at.");
			}
		}

		if (Arguments.Has("FieldOfView"))
		{
			if (!ReadNumber(Arguments, "FieldOfView", Camera.VerticalFieldOfView, Error))
			{
				return FCommandResult::Failure(std::move(Error));
			}
			const bool bIsInRange = Camera.VerticalFieldOfView >= FCameraView::MinFieldOfView &&
				Camera.VerticalFieldOfView <= FCameraView::MaxFieldOfView;
			if (!bIsInRange)
			{
				return FCommandResult::Failure(
					std::format("FieldOfView must be between {} and {} degrees, and {} was given.",
						FCameraView::MinFieldOfView,
						FCameraView::MaxFieldOfView,
						Camera.VerticalFieldOfView));
			}
		}

		if (Arguments.Has("Exposure"))
		{
			if (!ReadNumber(Arguments, "Exposure", Camera.Exposure, Error))
			{
				return FCommandResult::Failure(std::move(Error));
			}
			if (Camera.Exposure <= 0.0f)
			{
				return FCommandResult::Failure(
					std::format("Exposure must be greater than zero, and {} was given.", Camera.Exposure));
			}
		}

		Editor.SetViewportCamera(Camera);
		return FCommandResult::Success();
	}

	FCommandResult GetViewMode(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Mode", std::string(GetViewModeName(Editor.GetViewMode())));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult SetViewMode(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const std::string& Name = Arguments.GetString("Mode");
		const std::optional<ESceneViewMode> Mode = FindViewMode(Name);
		if (!Mode.has_value())
		{
			return FCommandResult::Failure(std::format("There is no view mode called '{}'. The view modes are Lit, "
													   "Unlit, Wireframe, AmbientOcclusion and ShadowCascades.",
				Name));
		}

		Editor.SetViewMode(*Mode);
		return FCommandResult::Success();
	}

	FCommandResult SetHidden(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::vector<int64> EntityIds;
		std::string Error;
		if (!FCommandTargets::ReadEntityIds(Editor, Arguments.GetJson("Entities"), EntityIds, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		Editor.SetHiddenEntities(EntityIds);
		return FCommandResult::Success();
	}

	FCommandResult GetHidden(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		FJsonValue Entities = FJsonValue::MakeArray();
		for (const int64 EntityId : Editor.GetHiddenEntities())
		{
			Entities.AddElement(EntityId);
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Entities", std::move(Entities));
		return FCommandResult::Success(std::move(Value));
	}

	/** Adds the place of an entity, and of everything below it in the tree, to a box. */
	void AddLocations(const WEntity& Entity, FBox& Bounds)
	{
		Bounds.Add(Entity.GetWorldLocation());
		for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
		{
			AddLocations(*Child, Bounds);
		}
	}

	FCommandResult Focus(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const bool bAreEntitiesGiven = Arguments.Has("Entities");
		std::vector<int64> EntityIds = Editor.GetSelection();
		std::string Error;
		if (bAreEntitiesGiven &&
			!FCommandTargets::ReadEntityIds(Editor, Arguments.GetJson("Entities"), EntityIds, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}
		if (EntityIds.empty())
		{
			return FCommandResult::Failure(bAreEntitiesGiven
					? "Entities is empty: there is nothing to look at."
					: "No entity is selected and none was given: there is nothing to look at.");
		}

		// What is looked at is what can be seen of the entities: their meshes. Entities that show nothing, such as
		// a lamp or an empty one that others are attached to, are looked at where they are.
		const WScene& Scene = Editor.GetScene();
		FBox Bounds;
		for (const int64 EntityId : EntityIds)
		{
			FEntityMeshBounds::Add(*Scene.FindEntityById(EntityId), Bounds);
		}
		if (Bounds.bIsEmpty)
		{
			for (const int64 EntityId : EntityIds)
			{
				AddLocations(*Scene.FindEntityById(EntityId), Bounds);
			}
		}

		FViewportCamera Camera = Editor.GetViewportCamera();
		if (!Camera.Frame(Bounds.GetCenter(), std::max(Bounds.GetRadius(), MinFocusRadius)))
		{
			return FCommandResult::Failure(
				"The entities are not at places that a camera can look at: their positions are not finite numbers.");
		}
		Editor.SetViewportCamera(Camera);
		return FCommandResult::Success();
	}
}

void FViewportCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Viewport.GetCamera",
			"Returns the point of view of the editor's own camera, from which the viewport shows the scene unless the "
			"camera of a game shows it: its Location, as [x, y, z] in metres; its Yaw, the degrees it is turned around "
			"the up axis, counter-clockwise seen from above, where 0 looks along -Z; its Pitch, the degrees it looks "
			"up from the horizon; its FieldOfView in degrees, from the top to the bottom of the picture; and its "
			"Exposure, by which the light of the scene is multiplied.",
			{},
			ECommandEffect::LeavesScene},
		GetCamera);

	Registry.Register(
		{"Viewport.SetCamera",
			"Moves the editor's own camera, from which the viewport shows the scene unless the camera of a game shows "
			"it. What is left out stays as it is. The camera is the user's eye and not part of the scene: moving it "
			"cannot be undone and is not saved.",
			{FCommandParameter::Optional(
				 "Location", ECommandArgumentType::Json, "Where the camera is, as [x, y, z] in metres."),
				FCommandParameter::Optional("Yaw",
					ECommandArgumentType::Number,
					"The degrees the camera is turned around the up axis, counter-clockwise seen from above. At 0 it "
					"looks along -Z, at 90 along -X."),
				FCommandParameter::Optional("Pitch",
					ECommandArgumentType::Number,
					"The degrees the camera looks up from the horizon, negative for down. Between -89 and 89."),
				FCommandParameter::Optional("LookAt",
					ECommandArgumentType::Json,
					"A point, as [x, y, z], that the camera turns to face from where it is, or from Location if that "
					"is given. Takes the place of Yaw and Pitch."),
				FCommandParameter::Optional("FieldOfView",
					ECommandArgumentType::Number,
					"The angle between the top and the bottom of the picture, in degrees. Between 1 and 179."),
				FCommandParameter::Optional("Exposure",
					ECommandArgumentType::Number,
					"How bright the picture is: the light of the scene is multiplied by this. Greater than zero. A "
					"scene lit with real amounts of light, such as 100000 lux of sunlight, needs a small number.")},
			ECommandEffect::LeavesScene},
		SetCamera);

	Registry.Register(
		{"Viewport.Focus",
			"Moves the editor's own camera, without turning it, to where it sees entities whole: their meshes and "
			"those of everything below them in the tree, or the places of the entities if they show no mesh. It is "
			"how to look at something.",
			{FCommandParameter::Optional("Entities",
				ECommandArgumentType::Json,
				"An array of the identifiers of the entities to look at. The selected entities if left out.")},
			ECommandEffect::LeavesScene},
		Focus);

	Registry.Register({"Viewport.GetViewMode",
						  "Returns how the viewport shades the scene: Lit, Unlit, Wireframe, AmbientOcclusion or "
						  "ShadowCascades.",
						  {},
						  ECommandEffect::LeavesScene},
		GetViewMode);

	Registry.Register(
		{"Viewport.SetViewMode",
			"Makes the viewport shade the scene in another way.",
			{FCommandParameter::Required("Mode",
				ECommandArgumentType::String,
				"Lit for the scene as its lights light it, which is the usual picture; Unlit for every surface in "
				"exactly its base colour; Wireframe for the edges of the triangles of every mesh, in its base "
				"colour, with nothing hidden behind anything; AmbientOcclusion for the ambient occlusion by itself, "
				"in shades of grey; ShadowCascades for the shadow map of the first directional light that casts "
				"shadows which reaches each surface, red, green, blue and yellow from the nearest to the farthest, "
				"white where none does, and down to half as bright the less of that light falls on the surface.")},
			ECommandEffect::LeavesScene},
		SetViewMode);

	Registry.Register(
		{"Viewport.SetHidden",
			"Hides entities in the viewport, with everything below them, and shows every other entity of the scene, "
			"as the eyes of the outliner do: the viewport's picture, Viewport.Capture and a click or a drop on the "
			"picture leave them out, as if they were not there. It is a way of looking at the scene: nothing in the "
			"scene changes, a game shows everything, and hiding cannot be undone and is not saved. A hidden entity "
			"that is deleted is hidden again when an undo brings it back. One that an undo takes back to before it "
			"was made is shown when a redo makes it again.",
			{FCommandParameter::Required("Entities",
				ECommandArgumentType::Json,
				"An array of the identifiers of the entities to hide. An empty array shows everything.")},
			ECommandEffect::LeavesScene,
			ECommandWhilePlaying::Refused},
		SetHidden);

	Registry.Register({"Viewport.GetHidden",
						  "Returns the identifiers of the entities that the viewport hides, in the order they were "
						  "hidden, one that an undo brought back before those that Viewport.SetHidden named while "
						  "it was gone: none while a game plays.",
						  {},
						  ECommandEffect::LeavesScene},
		GetHidden);

	Registry.Register(
		{"Viewport.Capture",
			"Takes a screenshot: draws the scene as the viewport shows it, in the viewport's view mode, without the "
			"editor's marks (the line around what is selected, the gizmo, the toolbar), and returns it as a PNG image, "
			"or writes it to Path instead. It is seen through the editor's own camera (set it with Viewport.SetCamera "
			"or Viewport.Focus), and while a game exists, playing or paused, and has a camera that has begun play, "
			"through the game's camera; the result says which (\"View\": \"Game\" or \"Editor\"). While a game exists "
			"it is the game's scene, and the result says at which frame (\"Frame\"). Needs Vulkan 1.3, on a "
			"graphics card or in software; the first picture opens it, which takes a moment.",
			{FCommandParameter::Optional("Width",
				 ECommandArgumentType::Integer,
				 "The width of the picture in pixels, from 1 to 4096. 960 if left out."),
				FCommandParameter::Optional("Height",
					ECommandArgumentType::Integer,
					"The height of the picture in pixels, from 1 to 4096. 540 if left out."),
				FCommandParameter::Optional(
					"Path", ECommandArgumentType::String, std::string(FCommandPicture::PathDescription))},
			ECommandEffect::LeavesScene},
		Capture);
}
