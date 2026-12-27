#pragma once

#include "CoreMinimal.h"

#include "Assets/AssetManager.h"
#include "Audio/Sound.h"
#include "Core/FileHelper.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/LinearColor.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Object/WeakObjectPtr.h"
#include "Plugins/PluginManager.h"
#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"
#include "Rendering/Texture.h"
#include "Scene/Component.h"
#include "Scene/EndPlayReason.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scripting/Script.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/** A component with properties of several kinds, for the tests of the editor's commands. */
WCLASS()
class WEditorTestComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestComponent, WComponent)

public:
	WPROPERTY()
	int32 Health = 100;

	WPROPERTY(Category = "Text")
	std::string Label = "Unnamed";

	WPROPERTY()
	TObjectPtr<WEntity> TargetEntity;

	WPROPERTY()
	std::vector<int32> Scores;

	/** Not saved, so commands neither read nor change it. */
	WPROPERTY(Transient)
	float CachedDistance = 0.0f;
};

/** A component class derived from another one. */
WCLASS()
class WEditorTestDerivedComponent : public WEditorTestComponent
{
	WW_DECLARE_CLASS(WEditorTestDerivedComponent, WEditorTestComponent)

public:
	WPROPERTY()
	double Range = 1.5;
};

/** A gear of a gadget: an enum whose values have names, for the tests of how the editor shows and sets one. */
enum class EEditorTestGear : uint8
{
	/** The first value, which a new element of a list of gears has. */
	Low,

	/** The value that a new gadget has. */
	Middle,

	/** The last value. */
	High,
};

/** The names of the values of EEditorTestGear, which make it a type that properties can have. */
template <>
struct TEnumNames<EEditorTestGear>
{
	static constexpr std::string_view TypeName = "EEditorTestGear";
	static constexpr std::array<TEnumValueName<EEditorTestGear>, 3> Values{{
		{EEditorTestGear::Low, "Low"},
		{EEditorTestGear::Middle, "Middle"},
		{EEditorTestGear::High, "High"},
	}};
};

/** A component with a property of every kind that the Details panel has a widget for. */
WCLASS()
class WEditorTestGadgetComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestGadgetComponent, WComponent)

public:
	WPROPERTY()
	bool bEnabled = true;

	WPROPERTY()
	uint8 Level = 3;

	WPROPERTY(Category = "Motion")
	EEditorTestGear Gear = EEditorTestGear::Middle;

	WPROPERTY(Category = "Motion")
	std::vector<EEditorTestGear> Gears;

	/** No key yet, as a script's key that nothing has chosen holds: a value of an enum whose values have gaps. */
	WPROPERTY(Category = "Motion")
	EKey Key = EKey::Unknown;

	WPROPERTY(Category = "Motion")
	float Speed = 1.5f;

	WPROPERTY(Category = "Motion")
	FVector Offset = FVector(0.0);

	WPROPERTY(Category = "Motion")
	FVector3f Direction = FVector3f(0.0f, 0.0f, -1.0f);

	WPROPERTY(Category = "Motion")
	FQuat Facing = FQuat(1.0f, 0.0f, 0.0f, 0.0f);

	WPROPERTY(Category = "Motion")
	FTransform Anchor;

	WPROPERTY(Category = "Look")
	FLinearColor Tint = FLinearColor(1.0f, 0.5f, 0.25f, 1.0f);

	WPROPERTY(Category = "Look")
	TObjectPtr<WTexture> Picture;

	WPROPERTY(Category = "Links")
	TObjectPtr<WEditorTestComponent> Partner;

	WPROPERTY(Category = "Links")
	TWeakObjectPtr<WEntity> Watched;

	WPROPERTY(Category = "Links")
	std::vector<std::string> Tags;

	WPROPERTY(Category = "World")
	FWorldSector Home;

	WPROPERTY(Category = "World")
	std::vector<FWorldSector> Waypoints;
};

/** A component that refers to a sound, for the tests of the list that a sound is chosen from. */
WCLASS()
class WEditorTestSpeakerComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestSpeakerComponent, WComponent)

public:
	WPROPERTY()
	TObjectPtr<WSound> Sound;
};

/** A script, of a class that derives from WScript: what the editor adds where it does not add WScript itself. */
WCLASS()
class WEditorTestScript : public WScript
{
	WW_DECLARE_CLASS(WEditorTestScript, WScript)

public:
	WPROPERTY()
	int32 Count = 0;
};

/** A component class that cannot be created. */
WCLASS()
class WEditorTestAbstractComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestAbstractComponent, WComponent)

public:
	virtual void DoSomething() = 0;
};

/** How often movers (WEditorTestMoverComponent) began and ended play: what a test reads after their copy is gone. */
struct FEditorTestMoverEvents
{
	int32 BeginPlayCount = 0;
	int32 EndPlayCount = 0;

	/** The content directory that assets came from when a mover last ended play. */
	std::filesystem::path EndPlayContentDirectory;

	/** Returns the counts that every mover adds to. FScopedEditorTest sets them to zero. */
	static FEditorTestMoverEvents& Get()
	{
		static FEditorTestMoverEvents Events;
		return Events;
	}
};

/**
 * A component that moves its entity in every frame of a game, by Velocity times the length of a frame: one metre
 * along X in a frame of a sixtieth of a second, exactly, because sixty times the sixtieth that a double holds rounds
 * to exactly one. So the place of a mover after a number of frames can be compared exactly.
 */
WCLASS()
class WEditorTestMoverComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestMoverComponent, WComponent)

public:
	WEditorTestMoverComponent()
	{
		bCanEverTick = true;
	}

	/** How far the entity moves in a second of the game, in metres. */
	WPROPERTY()
	FVector Velocity = FVector(60.0, 0.0, 0.0);

	/** The frames that the mover ticked in. Saved, so that a command reads it. */
	WPROPERTY()
	int32 FrameCount = 0;

protected:
	void BeginPlay() override
	{
		Super::BeginPlay();
		++FEditorTestMoverEvents::Get().BeginPlayCount;
	}

	void Tick(double DeltaSeconds) override
	{
		Super::Tick(DeltaSeconds);
		++FrameCount;
		WEntity* const Entity = GetOwner();
		FTransform Transform = Entity->GetRelativeTransform();
		Transform.Location += Velocity * DeltaSeconds;
		Entity->SetRelativeTransform(Transform);
	}

	void EndPlay(EEndPlayReason Reason) override
	{
		FEditorTestMoverEvents& Events = FEditorTestMoverEvents::Get();
		++Events.EndPlayCount;
		Events.EndPlayContentDirectory = FAssetManager::GetContentDirectory();
		Super::EndPlay(Reason);
	}
};

/**
 * A component that asks its scene for another world origin from its tick in one frame of a game (D-130): the scene
 * keeps the request and is measured from Origin at the end of that frame, as a script would have it.
 */
WCLASS()
class WEditorTestRebaserComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestRebaserComponent, WComponent)

public:
	WEditorTestRebaserComponent()
	{
		bCanEverTick = true;
	}

	/** The world origin that the component asks for. */
	WPROPERTY()
	FWorldSector Origin;

	/** The frame of the game, counted from one, in whose tick the component asks. */
	WPROPERTY()
	int32 Frame = 1;

	/** The frames that the component ticked in, which Frame is counted against. */
	WPROPERTY()
	int32 FrameCount = 0;

protected:
	void Tick(double DeltaSeconds) override
	{
		Super::Tick(DeltaSeconds);
		++FrameCount;
		if (FrameCount == Frame)
		{
			const bool bIsTaken = GetOwner()->GetScene()->SetWorldOrigin(Origin);
			CHECK(bIsTaken);
		}
	}
};

/** What the input readers (WEditorTestInputReaderComponent) of a test read, a line for each frame they ticked in. */
struct FEditorTestInputRecord
{
	std::vector<std::string> Frames;

	/** Returns the record that every reader writes to. FScopedEditorTest empties it. */
	static FEditorTestInputRecord& Get()
	{
		static FEditorTestInputRecord Record;
		return Record;
	}
};

/**
 * A component that writes down in every frame of a game what its scene says of the game's input (D-132), as a script
 * reads it: for each of its keys and buttons whether the frame saw it pressed, released, and down or up after, and the
 * movement of the mouse and the turn of the wheel, as one line of FEditorTestInputRecord, as
 * "Space pressed down, A up | Left up | Move (3, -4) | Scroll 0".
 */
WCLASS()
class WEditorTestInputReaderComponent : public WComponent
{
	WW_DECLARE_CLASS(WEditorTestInputReaderComponent, WComponent)

public:
	WEditorTestInputReaderComponent()
	{
		bCanEverTick = true;
	}

	/** The keys that the reader writes down, in this order. */
	WPROPERTY()
	std::vector<EKey> Keys = {EKey::Space};

	/** The mouse buttons that the reader writes down, in this order. */
	WPROPERTY()
	std::vector<EMouseButton> Buttons = {EMouseButton::Left};

protected:
	void Tick(double DeltaSeconds) override
	{
		Super::Tick(DeltaSeconds);
		const WScene& Scene = *GetOwner()->GetScene();
		std::string Line;
		for (const EKey Key : Keys)
		{
			Line += std::format("{}{} {}",
				Line.empty() ? "" : ", ",
				NameOf(Key),
				DescribeState(Scene.WasKeyPressed(Key), Scene.WasKeyReleased(Key), Scene.IsKeyDown(Key)));
		}
		Line += " |";
		for (std::size_t Index = 0; Index < Buttons.size(); ++Index)
		{
			const EMouseButton Button = Buttons[Index];
			Line += std::format("{} {} {}",
				Index == 0 ? "" : ",",
				NameOf(Button),
				DescribeState(Scene.WasMouseButtonPressed(Button),
					Scene.WasMouseButtonReleased(Button),
					Scene.IsMouseButtonDown(Button)));
		}
		double MovementX = 0.0;
		double MovementY = 0.0;
		Scene.GetMouseMovement(MovementX, MovementY);
		Line += std::format(" | Move ({}, {}) | Scroll {}", MovementX, MovementY, Scene.GetScroll());
		FEditorTestInputRecord::Get().Frames.push_back(std::move(Line));
	}

private:
	/** Returns the name of a key or a button, or "(no name)" for one that has none. */
	template <typename EnumType>
	static std::string_view NameOf(EnumType Value)
	{
		for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
		{
			if (Entry.Value == Value)
			{
				return Entry.Name;
			}
		}
		return "(no name)";
	}

	/** Returns "pressed released down" with each word that holds, the last "down" or "up". */
	static std::string DescribeState(bool bWasPressed, bool bWasReleased, bool bIsDown)
	{
		return std::format(
			"{}{}{}", bWasPressed ? "pressed " : "", bWasReleased ? "released " : "", bIsDown ? "down" : "up");
	}
};

/**
 * Isolates a test that creates an editor: collects garbage before and after it, and sets the counts of the movers
 * to zero and empties the record of the input readers. Declare it before the editor.
 */
class FScopedEditorTest
{
public:
	FScopedEditorTest()
	{
		CollectGarbage();
		FEditorTestMoverEvents::Get() = FEditorTestMoverEvents();
		FEditorTestInputRecord::Get() = FEditorTestInputRecord();
	}

	~FScopedEditorTest()
	{
		CollectGarbage();
	}

	FScopedEditorTest(const FScopedEditorTest&) = delete;
	FScopedEditorTest& operator=(const FScopedEditorTest&) = delete;
};

/** Returns the JSON value that Text is, which a test expects to be valid JSON. */
inline FJsonValue ParseTestJson(std::string_view Text)
{
	FJsonValue Value;
	std::string Error;
	const bool bParsed = FJsonReader::Parse(Text, Value, Error);
	INFO("JSON error: ", Error);
	REQUIRE(bParsed);
	return Value;
}

/** Returns a JSON value as text without whitespace, which a failed comparison can print. */
inline std::string WriteTestJson(const FJsonValue& Value)
{
	return FJsonWriter::Write(Value, EJsonFormat::Compact);
}

/**
 * Lets the collector run the collection that something asked for, as the frames of the editor's window do, with
 * ticks of no time: they start no collection of their own. A test that expects something to be collected because the
 * code under test asked for a collection uses this, and not CollectGarbage, which collects whoever asked or did not.
 */
inline void RunRequestedCollection()
{
	constexpr int32 MaxTickCount = 1000;
	FGarbageCollector::Tick(0.0);
	for (int32 Tick = 0; Tick < MaxTickCount && FGarbageCollector::IsCollectionInProgress(); ++Tick)
	{
		FGarbageCollector::Tick(0.0);
	}
	REQUIRE_FALSE(FGarbageCollector::IsCollectionInProgress());
}

/**
 * Writes the descriptor of a plugin into a directory of descriptors, and a file of text where its library belongs,
 * in the directory above, which the system cannot load.
 *
 * @param Dependencies The JSON text of the descriptor's "Dependencies".
 * @param Classes The JSON text of its "Classes", as the build adds them, or nothing for a descriptor without them.
 */
inline void WriteUnloadablePlugin(const std::filesystem::path& Directory,
	std::string_view Name,
	std::string_view Dependencies = "[]",
	std::string_view Classes = "")
{
	const std::string Descriptor = std::format(R"({{"Format": "WhiteWolfPlugin", "Version": 1, "Name": "{}", )"
											   R"("PluginVersion": "1.0.0", "Dependencies": {}{}}})",
		Name,
		Dependencies,
		Classes.empty() ? std::string() : std::format(R"(, "Classes": {})", Classes));
	std::string Error;
	REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(
						Descriptor, Directory / FFileHelper::PathFromUtf8(std::format("{}.wwplugin", Name)), Error),
		Error);
	const std::filesystem::path Library =
		Directory.parent_path() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(Name));
	REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("This is no library.\n", Library, Error), Error);
}
