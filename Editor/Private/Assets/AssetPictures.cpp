#include "Assets/AssetPictures.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/AssetPath.h"
#include "Audio/Sound.h"
#include "Core/FileHelper.h"
#include "EditorGraphics.h"
#include "Math/Box.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Srgb.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Rendering/CameraView.h"
#include "Rendering/DirectionalLightComponent.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/GltfImporter.h"
#include "Rendering/HdrImage.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/Material.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/StaticMeshVertex.h"
#include "Rendering/Texture.h"
#include "Rendering/TextureColorSpace.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Viewport/EntityMeshBounds.h"
#include "Viewport/ViewportCamera.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace
{
	/**
	 * The angle between the top and the bottom of a picture of the stage, in degrees: narrow, as a lens for a portrait
	 * is, so that the near side of what is shown is not much larger than the far side.
	 */
	constexpr float StageFieldOfView = 30.0f;

	/** By how much the ball around what is shown is made larger, for the room around it in the picture. */
	constexpr double StageMargin = 1.1;

	/** The smallest radius that what is shown is taken to have, in metres: a mesh of a single point is still seen. */
	constexpr double MinSubjectRadius = 1.0e-6;

	/** Where the near plane is, as a part of the distance from the camera to the middle of what is shown. */
	constexpr double NearPlaneFraction = 0.1;

	/**
	 * Where the light of the stage comes from, in degrees: from above, and from the left of the camera, which the yaw
	 * is counted from.
	 */
	constexpr float SunPitch = -50.0f;
	constexpr float SunYawFromCamera = -40.0f;

	// The sky of the stage, which lights what is shown from all around and is behind it: a grey, lighter above than
	// below, as an amount of light, and how many pixels its picture has. Its light changes only upwards, so that the
	// sky is the same on the left and on the right of a picture.

	constexpr float SkyZenith = 0.28f;
	constexpr float SkyHorizon = 0.13f;
	constexpr float SkyNadir = 0.04f;
	constexpr int32 SkyWidth = 64;
	constexpr int32 SkyHeight = 32;

	/** The grey that a mesh is shown in, as an amount of light that a surface throws back. */
	constexpr float MeshGrey = 0.5f;

	/** The colours of the waveform of a sound: a light line on a dark ground, as sRGB-encoded bytes. */
	constexpr FColor WaveformBackground(32, 32, 32);
	constexpr FColor WaveformColor(224, 224, 224);

	/** The largest byte of a channel of a picture, and what it is as a number. */
	constexpr uint8 MaxByte = 255;
	constexpr double MaxByteValue = 255.0;

	/** The four channels of a pixel, red, green, blue and alpha, as amounts that are averaged. */
	using FChannels = std::array<double, 4>;

	/** Makes the picture of the stage's sky. Its top row is straight up and its bottom row straight down. */
	FHdrImage MakeSkyImage()
	{
		FHdrImage Sky(SkyWidth, SkyHeight);
		for (int32 Y = 0; Y < SkyHeight; ++Y)
		{
			// How far up the row looks, from -1 straight down to 1 straight up.
			const float Up = 1.0f - 2.0f * (static_cast<float>(Y) + 0.5f) / static_cast<float>(SkyHeight);
			const float Light =
				Up >= 0.0f ? SkyHorizon + (SkyZenith - SkyHorizon) * Up : SkyHorizon + (SkyHorizon - SkyNadir) * Up;
			for (int32 X = 0; X < SkyWidth; ++X)
			{
				Sky.SetPixel(X, Y, FLinearColor(Light, Light, Light));
			}
		}
		return Sky;
	}

	/**
	 * Returns how far from a point, in the world, the farthest corner is of the meshes that an entity, or one below it,
	 * shows. The ball of that radius around the point holds all of them, more closely than the ball around their box.
	 */
	double FindReach(const WEntity& Entity, const FVector& Center)
	{
		double Reach = 0.0;
		const FTransform WorldTransform = Entity.GetWorldTransform();
		for (const TObjectPtr<WComponent>& Component : Entity.GetComponents())
		{
			const WStaticMeshComponent* const Shown = Cast<WStaticMeshComponent>(Component.Get());
			const WStaticMesh* const Mesh = Shown != nullptr ? Shown->Mesh.Get() : nullptr;
			if (Mesh == nullptr)
			{
				continue;
			}
			for (const FStaticMeshVertex& Vertex : Mesh->GetVertices())
			{
				const FVector Offset = WorldTransform.TransformPosition(FVector(Vertex.Position)) - Center;
				Reach = std::max(Reach, std::sqrt(Offset.x * Offset.x + Offset.y * Offset.y + Offset.z * Offset.z));
			}
		}
		for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
		{
			Reach = std::max(Reach, FindReach(*Child, Center));
		}
		return Reach;
	}

	/**
	 * Returns the view of the stage from which a ball fills the picture: from the angle that the viewport's camera has
	 * in a new scene (FViewportCamera), from in front, to the side and above, at the distance at which the ball, made
	 * larger by StageMargin, touches the top and the bottom of the picture.
	 */
	FCameraView MakeStageView(const FVector& Center, double Radius)
	{
		const double FramedRadius = std::max(Radius, MinSubjectRadius) * StageMargin;
		const double HalfAngle = static_cast<double>(StageFieldOfView) * 0.5 * std::numbers::pi / 180.0;
		const double Distance = FramedRadius / std::sin(HalfAngle);
		const FViewportCamera NewSceneCamera;

		FCameraView View;
		View.Rotation = NewSceneCamera.GetRotation();
		const FVector3f Forward = NewSceneCamera.GetForward();
		View.Location = Center - FVector(Forward) * Distance;
		View.VerticalFieldOfView = StageFieldOfView;
		View.NearPlane = static_cast<float>(Distance * NearPlaneFraction);
		return View;
	}

	/** Returns a byte for an amount from 0 to 1; what is outside is taken as the end it is beyond. */
	uint8 MakeByte(double Amount)
	{
		return static_cast<uint8>(std::lround(std::clamp(Amount, 0.0, 1.0) * MaxByteValue));
	}

	/**
	 * Returns a picture of an image no larger than a square of the given size, with the image's proportions; an image
	 * that fits keeps its size. Each pixel is made of the average of the pixels of the image that it covers.
	 *
	 * @param ReadPixel Returns the pixel of the image at a column and a row, as the amounts that are averaged.
	 * @param MakePixel Returns a pixel of the picture from the average of those amounts.
	 */
	template <typename ReadPixelType, typename MakePixelType>
	FImage Shrink(int32 SourceWidth,
		int32 SourceHeight,
		int32 Size,
		const ReadPixelType& ReadPixel,
		const MakePixelType& MakePixel)
	{
		WW_CHECKF(SourceWidth > 0 && SourceHeight > 0, "An empty image has no picture");
		const double Scale = std::min(1.0, static_cast<double>(Size) / std::max(SourceWidth, SourceHeight));
		const int32 Width = std::max(1, static_cast<int32>(std::lround(SourceWidth * Scale)));
		const int32 Height = std::max(1, static_cast<int32>(std::lround(SourceHeight * Scale)));

		FImage Picture(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			// The rows and columns of the image that the pixel covers: at least one of each.
			const int64 Top = int64{Y} * SourceHeight / Height;
			const int64 Bottom = std::max(Top + 1, (int64{Y} + 1) * SourceHeight / Height);
			for (int32 X = 0; X < Width; ++X)
			{
				const int64 Left = int64{X} * SourceWidth / Width;
				const int64 Right = std::max(Left + 1, (int64{X} + 1) * SourceWidth / Width);
				FChannels Sum{};
				for (int64 SourceY = Top; SourceY < Bottom; ++SourceY)
				{
					for (int64 SourceX = Left; SourceX < Right; ++SourceX)
					{
						const FChannels Channels = ReadPixel(static_cast<int32>(SourceX), static_cast<int32>(SourceY));
						for (std::size_t Channel = 0; Channel < Sum.size(); ++Channel)
						{
							Sum[Channel] += Channels[Channel];
						}
					}
				}
				const double Count = static_cast<double>((Bottom - Top) * (Right - Left));
				for (double& Channel : Sum)
				{
					Channel /= Count;
				}
				Picture.SetPixel(X, Y, MakePixel(Sum));
			}
		}
		return Picture;
	}

	/**
	 * Returns a picture of a texture's image no larger than a square of the given size. An image that fits is returned
	 * as it is; a larger one is averaged as its colour space says: colours as amounts of light, data as it is stored.
	 */
	FImage FitPicture(const FImage& Image, ETextureColorSpace ColorSpace, int32 Size)
	{
		if (Image.GetWidth() <= Size && Image.GetHeight() <= Size)
		{
			return Image;
		}
		const bool bIsColor = ColorSpace == ETextureColorSpace::Srgb;
		return Shrink(
			Image.GetWidth(),
			Image.GetHeight(),
			Size,
			[&Image, bIsColor](int32 X, int32 Y)
			{
				const FColor& Pixel = Image.GetPixel(X, Y);
				const auto Decode = [bIsColor](uint8 Byte)
				{
					const double Stored = Byte / MaxByteValue;
					return bIsColor ? static_cast<double>(FSrgb::Decode(static_cast<float>(Stored))) : Stored;
				};
				return FChannels{Decode(Pixel.R), Decode(Pixel.G), Decode(Pixel.B), Pixel.A / MaxByteValue};
			},
			[bIsColor](const FChannels& Average)
			{
				const auto Encode = [bIsColor](double Amount)
				{
					return MakeByte(bIsColor ? static_cast<double>(FSrgb::Encode(static_cast<float>(Amount))) : Amount);
				};
				return FColor(Encode(Average[0]), Encode(Average[1]), Encode(Average[2]), MakeByte(Average[3]));
			});
	}

	/** Returns an amount of light as an environment takes it: what is negative or not finite is no light. */
	double AsLight(float Value)
	{
		return std::isfinite(Value) && Value > 0.0f ? static_cast<double>(Value) : 0.0;
	}

	/** Returns the byte that an amount of light comes out as on a display, which shows none brighter than one. */
	uint8 EncodeLight(double Light)
	{
		return MakeByte(static_cast<double>(FSrgb::Encode(static_cast<float>(Light))));
	}

	/**
	 * Returns a picture of an environment no larger than a square of the given size, with its proportions: each pixel
	 * the average of the light of those it covers, as much of it as a display shows.
	 */
	FImage FitEnvironment(const FHdrImage& Image, int32 Size)
	{
		return Shrink(
			Image.GetWidth(),
			Image.GetHeight(),
			Size,
			[&Image](int32 X, int32 Y)
			{
				const FLinearColor& Light = Image.GetPixel(X, Y);
				return FChannels{AsLight(Light.R), AsLight(Light.G), AsLight(Light.B), 1.0};
			},
			[](const FChannels& Average)
			{ return FColor(EncodeLight(Average[0]), EncodeLight(Average[1]), EncodeLight(Average[2]), MaxByte); });
	}

	/** Returns the row of a waveform of the given height that a sample is drawn in: 1 at the top, -1 at the bottom. */
	int32 FindWaveformRow(float Sample, int32 Height)
	{
		const double Down = (1.0 - std::clamp(static_cast<double>(Sample), -1.0, 1.0)) * 0.5 * Height;
		return std::clamp(static_cast<int32>(std::floor(Down)), 0, Height - 1);
	}

	/** Returns the picture of a sound, its waveform, as FAssetPictures describes it. */
	FImage DrawWaveform(const WSound& Sound, int32 Size)
	{
		const int32 Width = Size;
		const int32 Height = std::max(1, Size / 2);
		FImage Picture(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				Picture.SetPixel(X, Y, WaveformBackground);
			}
		}

		const std::span<const float> Samples = Sound.GetSamples();
		const int64 FrameCount = Sound.GetFrameCount();
		const int64 ChannelCount = Sound.GetChannelCount();
		for (int32 X = 0; X < Width; ++X)
		{
			// The frames that the column stands for: at least one, while the sound has any.
			float Lowest = 0.0f;
			float Highest = 0.0f;
			if (FrameCount > 0)
			{
				const int64 First = int64{X} * FrameCount / Width;
				const int64 End = std::max(First + 1, (int64{X} + 1) * FrameCount / Width);
				const std::span<const float> Column = Samples.subspan(static_cast<std::size_t>(First * ChannelCount),
					static_cast<std::size_t>((End - First) * ChannelCount));
				const std::ranges::minmax_result<float> Extremes = std::ranges::minmax(Column);
				Lowest = Extremes.min;
				Highest = Extremes.max;
			}
			const int32 Bottom = FindWaveformRow(Lowest, Height);
			for (int32 Y = FindWaveformRow(Highest, Height); Y <= Bottom; ++Y)
			{
				Picture.SetPixel(X, Y, WaveformColor);
			}
		}
		return Picture;
	}

	/** Returns the reason that an asset could not be loaded, as a whole sentence. */
	std::string DescribeLoadFailure(std::string_view Reason)
	{
		return std::format("The asset could not be loaded: {}.", Reason);
	}

	/**
	 * Reads a picture or an environment that is a file of its own, and is not loaded, from its file: the picture is not
	 * loaded only to be shown. Anything else is left to the asset manager.
	 *
	 * @return The picture; nothing if the asset is no such file, with OutError untouched, or if the file cannot be
	 * read, with the reason in OutError.
	 */
	std::optional<FImage> ReadPictureFile(const FAssetPath& Path, int32 Size, std::string& OutError)
	{
		const bool bIsPicture = FAssetManager::IsOneAsset(Path.File) &&
			FAssetManager::CanHoldAssetsOfClass(Path.File, *WTexture::StaticClass());
		const bool bIsEnvironment = FAssetManager::IsOneAsset(Path.File) &&
			FAssetManager::CanHoldAssetsOfClass(Path.File, *WEnvironmentMap::StaticClass());
		const bool bIsLinear = Path.Key == FAssetManager::LinearTextureKey;
		const bool bIsReadAsIs =
			(bIsPicture && (Path.Key.empty() || bIsLinear)) || (bIsEnvironment && Path.Key.empty());
		if (!bIsReadAsIs || FAssetManager::GetContentDirectory().empty())
		{
			return std::nullopt;
		}

		std::string Error;
		const std::filesystem::path File = FAssetManager::GetPathOfAssetFile(Path.File);
		if (bIsEnvironment)
		{
			FHdrImage Environment;
			if (!FImageFile::LoadHdr(File, Environment, Error))
			{
				OutError = DescribeLoadFailure(Error);
				return std::nullopt;
			}
			return FitEnvironment(Environment, Size);
		}
		FImage Picture;
		if (!FImageFile::Load(File, Picture, Error))
		{
			OutError = DescribeLoadFailure(Error);
			return std::nullopt;
		}
		return FitPicture(Picture, bIsLinear ? ETextureColorSpace::Linear : ETextureColorSpace::Srgb, Size);
	}

	/**
	 * Returns the texture that the package of a picture file holds while a key of it is not loaded: that of its other
	 * key, of whose pixels loading this key makes its texture (FAssetManager::Load). Null for any other asset, and
	 * while the package holds no texture.
	 */
	const WTexture* FindTextureOfOtherKey(const FAssetPath& Path)
	{
		const bool bIsKeyOfPicture = FAssetManager::IsOneAsset(Path.File) &&
			FAssetManager::CanHoldAssetsOfClass(Path.File, *WTexture::StaticClass()) &&
			(Path.Key.empty() || Path.Key == FAssetManager::LinearTextureKey);
		const WAssetPackage* const Package = bIsKeyOfPicture ? FAssetManager::FindLoadedPackage(Path.File) : nullptr;
		if (Package == nullptr || Package->GetAssets().empty())
		{
			return nullptr;
		}
		return Cast<WTexture>(Package->GetAssets().front().Get());
	}
}

FAssetPictures::FAssetPictures() = default;

FAssetPictures::~FAssetPictures()
{
	// Destroy takes the stage out of the root set, with everything on it.
	if (WScene* const Existing = Stage.Get())
	{
		Existing->Destroy();
	}
}

EAssetPictureResult FAssetPictures::Draw(
	FEditorGraphics& Graphics, std::string_view AssetPath, int32 Size, FImage& OutPicture, std::string& OutError)
{
	WW_CHECKF(Size >= 1 && Size <= MaxSize, "A picture of an asset is from 1 to {} pixels, not {}", MaxSize, Size);
	std::string Error;
	const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
	if (!Path.has_value())
	{
		OutError = DescribeLoadFailure(Error);
		return EAssetPictureResult::Failed;
	}
	if (Path->Key.empty() && FGltfImporter::IsGltfFile(FFileHelper::PathFromUtf8(Path->File)))
	{
		return DrawModel(Graphics, Path->File, Size, OutPicture, OutError);
	}

	WAsset* Asset = FAssetManager::FindLoaded(AssetPath);
	const bool bWasLoaded = Asset != nullptr;
	if (Asset == nullptr)
	{
		// The key of a picture whose package holds the other is what loading it would give: the pixels read for that.
		if (const WTexture* const Other = FindTextureOfOtherKey(*Path))
		{
			const bool bIsLinear = Path->Key == FAssetManager::LinearTextureKey;
			OutPicture =
				FitPicture(Other->GetImage(), bIsLinear ? ETextureColorSpace::Linear : ETextureColorSpace::Srgb, Size);
			return EAssetPictureResult::Drawn;
		}
		std::string ReadError;
		std::optional<FImage> Read = ReadPictureFile(*Path, Size, ReadError);
		if (Read.has_value())
		{
			OutPicture = std::move(*Read);
			return EAssetPictureResult::Drawn;
		}
		if (!ReadError.empty())
		{
			OutError = std::move(ReadError);
			return EAssetPictureResult::Failed;
		}
		if (Path->Key.empty() && FAssetManager::IsBuiltInFile(Path->File))
		{
			OutError = std::format("\"{}\" holds several assets, and a picture is of one of them, as \"{}\".",
				Path->File,
				FAssetManager::CubeShape);
			return EAssetPictureResult::Failed;
		}
		Asset = FAssetManager::Load(AssetPath, Error);
		if (Asset == nullptr)
		{
			OutError = DescribeLoadFailure(Error);
			return EAssetPictureResult::Failed;
		}
	}

	EAssetPictureResult Result = EAssetPictureResult::Failed;
	if (const WTexture* const Texture = Cast<WTexture>(Asset))
	{
		OutPicture = FitPicture(Texture->GetImage(), Texture->GetColorSpace(), Size);
		Result = EAssetPictureResult::Drawn;
	}
	else if (const WEnvironmentMap* const Environment = Cast<WEnvironmentMap>(Asset))
	{
		OutPicture = FitEnvironment(Environment->GetImage(), Size);
		Result = EAssetPictureResult::Drawn;
	}
	else if (const WSound* const Sound = Cast<WSound>(Asset))
	{
		OutPicture = DrawWaveform(*Sound, Size);
		Result = EAssetPictureResult::Drawn;
	}
	else if (WMaterial* const Material = Cast<WMaterial>(Asset))
	{
		WStaticMesh* const Ball = FAssetManager::Load<WStaticMesh>(FAssetManager::SphereShape, Error);
		WW_CHECKF(Ball != nullptr, "The engine's sphere could not be loaded: {}", Error);
		Result = DrawOnStage(Graphics, AssetPath, *Ball, Material, Size, OutPicture, OutError);
	}
	else if (WStaticMesh* const Mesh = Cast<WStaticMesh>(Asset))
	{
		WMaterial* const Grey = NewObject<WMaterial>();
		Grey->BaseColor = FLinearColor(MeshGrey, MeshGrey, MeshGrey);
		Result = DrawOnStage(Graphics, AssetPath, *Mesh, Grey, Size, OutPicture, OutError);
	}
	else if (const WPrefab* const LoadedPrefab = Cast<WPrefab>(Asset))
	{
		Result = DrawPrefab(Graphics, AssetPath, *LoadedPrefab, Size, OutPicture, OutError);
	}
	else
	{
		OutError = std::format("\"{}\" is a {}, which has no picture.", AssetPath, Asset->GetClass()->GetName());
	}

	// What was loaded only for the picture is let go of soon.
	if (!bWasLoaded)
	{
		FGarbageCollector::RequestCollection();
	}
	return Result;
}

const WAssetPackage* FAssetPictures::FindPackageDrawnFrom(std::string_view AssetPath)
{
	if (const WAsset* const Loaded = FAssetManager::FindLoaded(AssetPath))
	{
		return Loaded->GetPackage();
	}
	std::string Error;
	const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
	if (!Path.has_value())
	{
		return nullptr;
	}
	const bool bIsModel = Path->Key.empty() && FGltfImporter::IsGltfFile(FFileHelper::PathFromUtf8(Path->File));
	if (bIsModel || FindTextureOfOtherKey(*Path) != nullptr)
	{
		return FAssetManager::FindLoadedPackage(Path->File);
	}
	return nullptr;
}

WScene& FAssetPictures::GetStage()
{
	if (WScene* const Existing = Stage.Get())
	{
		return *Existing;
	}

	WScene* const NewStage = NewObject<WScene>();
	NewStage->AddToRoot();

	WEntity* const Sun = NewStage->CreateEntity("Sun");
	FTransform SunTransform;
	SunTransform.Rotation = FRotator{SunPitch, FViewportCamera().Yaw + SunYawFromCamera, 0.0f}.ToQuat();
	Sun->SetRelativeTransform(SunTransform);
	WDirectionalLightComponent* const SunLight = Sun->AddComponent<WDirectionalLightComponent>();
	SunLight->bCastShadows = false;

	WEnvironmentMap* const SkyEnvironment = NewObject<WEnvironmentMap>();
	std::string Error;
	const bool bHasSky = SkyEnvironment->SetImage(MakeSkyImage(), Error);
	WW_CHECKF(bHasSky, "The stage's sky was refused: {}", Error);
	WSkyLightComponent* const SkyLight = NewStage->CreateEntity("Sky")->AddComponent<WSkyLightComponent>();
	SkyLight->Environment = SkyEnvironment;

	Stage = NewStage;
	return *NewStage;
}

EAssetPictureResult FAssetPictures::DrawOnStage(FEditorGraphics& Graphics,
	std::string_view AssetPath,
	WStaticMesh& Mesh,
	WMaterial* Material,
	int32 Size,
	FImage& OutPicture,
	std::string& OutError)
{
	WEntity* const Subject = GetStage().CreateEntity("Subject");
	WStaticMeshComponent* const Shown = Subject->AddComponent<WStaticMeshComponent>();
	Shown->Mesh = &Mesh;
	Shown->Material = Material;
	return DrawSubject(Graphics, AssetPath, *Subject, Size, OutPicture, OutError);
}

EAssetPictureResult FAssetPictures::DrawModel(
	FEditorGraphics& Graphics, const std::string& File, int32 Size, FImage& OutPicture, std::string& OutError)
{
	if (FAssetManager::GetContentDirectory().empty())
	{
		OutError = DescribeLoadFailure("there is no content directory");
		return EAssetPictureResult::Failed;
	}
	std::string Error;
	WEntity* const Model = FGltfImporter::Import(FAssetManager::GetPathOfAssetFile(File), GetStage(), Error);
	if (Model == nullptr)
	{
		OutError = std::format("The model was not shown: {}.", Error);
		return EAssetPictureResult::Failed;
	}
	return DrawSubject(Graphics, File, *Model, Size, OutPicture, OutError);
}

EAssetPictureResult FAssetPictures::DrawPrefab(FEditorGraphics& Graphics,
	std::string_view AssetPath,
	const WPrefab& ShownPrefab,
	int32 Size,
	FImage& OutPicture,
	std::string& OutError)
{
	// At the identity the root has the rotation and the scale that the prefab saved, as Asset.Place puts it before it
	// moves it; where it is does not matter, as the stage is seen from where what is shown fills the picture.
	std::string Error;
	WEntity* const Root = FSceneSerializer::SpawnPrefab(ShownPrefab, GetStage(), FTransform(), nullptr, Error);
	if (Root == nullptr)
	{
		OutError = std::format("The prefab was not shown: {}.", Error);
		return EAssetPictureResult::Failed;
	}
	return DrawSubject(Graphics, AssetPath, *Root, Size, OutPicture, OutError);
}

EAssetPictureResult FAssetPictures::DrawSubject(FEditorGraphics& Graphics,
	std::string_view AssetPath,
	WEntity& Subject,
	int32 Size,
	FImage& OutPicture,
	std::string& OutError)
{
	FBox Bounds;
	FEntityMeshBounds::Add(Subject, Bounds);
	EAssetPictureResult Result = EAssetPictureResult::Failed;
	if (Bounds.bIsEmpty)
	{
		// Nothing of it has a mesh, which is no fault of the asset, as of a prefab of a light alone.
		OutError = std::format("\"{}\" shows nothing: it has no triangles.", AssetPath);
		Result = EAssetPictureResult::ShowsNothing;
	}
	else
	{
		const FVector Center = Bounds.GetCenter();
		std::string Error;
		// The stage hides nothing: it is never edited, so nothing is in the way on it.
		const bool bIsDrawn = Graphics.DrawPicture(GetStage(),
			MakeStageView(Center, FindReach(Subject, Center)),
			ESceneViewMode::Lit,
			{},
			Size,
			Size,
			OutPicture,
			Error);
		if (bIsDrawn)
		{
			Result = EAssetPictureResult::Drawn;
		}
		else
		{
			OutError = std::format("No picture could be drawn: {}.", Error);
		}
	}
	// Each picture shows its own subject and nothing else, and what the subject was made of is let go of soon.
	Subject.Destroy();
	FGarbageCollector::RequestCollection();
	return Result;
}
