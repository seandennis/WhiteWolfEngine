#pragma once

#include "CoreMinimal.h"

#include "Assets/AssetPictureResult.h"
#include "Object/WeakObjectPtr.h"

#include <string>
#include <string_view>

class FEditorGraphics;
class FImage;
class WAssetPackage;
class WEntity;
class WMaterial;
class WPrefab;
class WScene;
class WStaticMesh;

/**
 * Draws the pictures of assets, which show what an asset is without putting it into the scene: Asset.Capture returns
 * them to an agent.
 *
 * A picture, or a texture of a model, and an environment are drawn from their pixels, without the graphics card: a
 * picture as it is stored if it fits, and otherwise shrunk to fit with its proportions, each pixel the average of the
 * pixels that it covers, colours as amounts of light and data textures as they are stored; an environment the same way,
 * averaged as light and fitted to what a display shows. Neither is enlarged. A material is shown on a ball, a mesh in a
 * grey of the picture's own, a whole model as it would be placed and a copy of a prefab at the identity, its root with
 * the rotation and the scale that the prefab saved (D-135), each on a stage of their own, lit by a light from
 * above and a grey sky, which is also behind them. The stage is seen from in front, to the side and above, as the
 * viewport first sees a scene, from where what is shown fills the picture, and drawn square with the editor's render
 * device (FEditorGraphics). A sound is drawn as its waveform, on the processor too (D-128): as wide as the picture's
 * size and half as high, each column a line from the lowest to the highest of the samples, of all channels, of the
 * frames that the column stands for, with 1 at the top edge and -1 at the bottom edge, so that silence is a line a
 * pixel high across the middle. Every column stands for one frame at least, so a sound of fewer frames than the
 * picture has columns is drawn whole too, each of its frames as wide as the columns that it is given.
 *
 * An asset whose file is not loaded is loaded for its picture and let go after: a collection is asked for
 * (FGarbageCollector::RequestCollection), as it is after every picture on the stage. A picture or an environment that
 * is a file of its own and is not loaded is read from its file and not loaded at all, but for a key of a picture
 * whose other key is loaded, which is drawn of the pixels read for that (FindPackageDrawnFrom). The stage is a scene
 * of its own, never edited or played, made for the first picture that needs it and kept in the root set until this is
 * destroyed.
 */
class FAssetPictures
{
public:
	/** The largest picture there is, in pixels either way. */
	static constexpr int32 MaxSize = 1024;

	EDITOR_API FAssetPictures();
	EDITOR_API ~FAssetPictures();

	FAssetPictures(const FAssetPictures&) = delete;
	FAssetPictures& operator=(const FAssetPictures&) = delete;

	/**
	 * Draws the picture of an asset.
	 *
	 * @param Graphics The render device that a material, a mesh, a model or a copy of a prefab is drawn with; opened if
	 * it is not.
	 * @param AssetPath The asset, as Asset.List and Asset.Import name the assets of a file, or the file of a whole
	 * model.
	 * @param Size How large the picture is at most either way, from 1 to MaxSize pixels; another size is a fatal
	 * error. A material, a mesh, a model and a copy of a prefab are drawn this size, square; a picture and an
	 * environment keep their proportions; a sound is this wide and half as high, a pixel at least.
	 * @param OutPicture Receives the picture, its pixels sRGB-encoded. Unchanged where none is drawn.
	 * @param OutError Receives, where no picture is drawn, a whole sentence that says why: the asset shows nothing, as
	 * a prefab of a light alone, or it cannot be loaded, it is a file of several assets that is no model, it is of a
	 * class that has no picture, or it could not be drawn, as on a machine without Vulkan 1.3 or beside another render
	 * device.
	 * @return Drawn if the picture was drawn; ShowsNothing if nothing of what was put on the stage for the asset has a
	 * mesh, which is no fault of the asset; Failed otherwise.
	 */
	EDITOR_API EAssetPictureResult Draw(
		FEditorGraphics& Graphics, std::string_view AssetPath, int32 Size, FImage& OutPicture, std::string& OutError);

	/**
	 * Returns the package that the picture of an asset is drawn from while it is loaded, or null while the picture is
	 * drawn from the file as the file is now. That is the asset's own package while the asset is loaded; the model's
	 * for the whole file of a model, which is placed from what is loaded of it; and for a key of a picture that is not
	 * loaded, the picture's while it holds the texture of the other key, of whose pixels loading this key makes its
	 * texture (FAssetManager::Load). A picture drawn from a package shows the file as the package has it, whatever
	 * another program has written to the file since.
	 */
	static const WAssetPackage* FindPackageDrawnFrom(std::string_view AssetPath);

private:
	/** Returns the stage, made the first time it is asked for. */
	WScene& GetStage();

	/** Draws a material on a ball, or a mesh in grey, on the stage. */
	EAssetPictureResult DrawOnStage(FEditorGraphics& Graphics,
		std::string_view AssetPath,
		WStaticMesh& Mesh,
		WMaterial* Material,
		int32 Size,
		FImage& OutPicture,
		std::string& OutError);

	/** Draws a whole model on the stage, placed as Asset.Place places it. */
	EAssetPictureResult DrawModel(
		FEditorGraphics& Graphics, const std::string& File, int32 Size, FImage& OutPicture, std::string& OutError);

	/** Draws a copy of a prefab on the stage, spawned at the identity, which is destroyed after the picture. */
	EAssetPictureResult DrawPrefab(FEditorGraphics& Graphics,
		std::string_view AssetPath,
		const WPrefab& ShownPrefab,
		int32 Size,
		FImage& OutPicture,
		std::string& OutError);

	/**
	 * Draws what an entity of the stage shows, with what is below it, and destroys the entity: ShowsNothing where none
	 * of them has a mesh.
	 */
	EAssetPictureResult DrawSubject(FEditorGraphics& Graphics,
		std::string_view AssetPath,
		WEntity& Subject,
		int32 Size,
		FImage& OutPicture,
		std::string& OutError);

	/** The stage, from the first picture that needs it; in the root set, which is what keeps it. */
	TWeakObjectPtr<WScene> Stage;
};
