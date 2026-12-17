#include "Rendering/SceneRenderer.h"

#include "Object/ObjectGlobals.h"
#include "Rendering/CameraView.h"
#include "Rendering/DirectionalLightComponent.h"
#include "Rendering/DrawData.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/Material.h"
#include "Rendering/MaterialTextureSlot.h"
#include "Rendering/PointLightComponent.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/RenderTargetImplementation.h"
#include "Rendering/SceneRendererImplementation.h"
#include "Rendering/ShaderLibrary.h"
#include "Rendering/ShadowCascades.h"
#include "Rendering/ShadowMaps.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/SphericalHarmonics.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/StaticMeshVertex.h"
#include "Rendering/Texture.h"
#include "Rendering/ViewConstants.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec4.hpp>
#include <nvrhi/nvrhi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

// Vertices are copied to the graphics card as they are, and the pipelines read them at these offsets.
static_assert(sizeof(FStaticMeshVertex) == 32,
	"FStaticMeshVertex must be a position, a normal and a texture coordinate without padding");

namespace
{
	/** With reversed depth the farthest possible value is zero, and a surface hides another if its depth is greater. */
	constexpr float FarthestDepth = 0.0f;

	/**
	 * The most light the buffer a scene is lit in can hold: just under the largest 16-bit floating-point number.
	 * Anything brighter is this bright. The same as MaxSceneLight in Engine/Shaders/SceneData.glsl.
	 */
	constexpr float MaxSceneLight = 65000.0f;

	/** The fewest meshes the buffer of per-mesh data has room for. It doubles whenever a scene needs more. */
	constexpr int32 MinDrawBufferCapacity = 64;

	/** How a component without a material is drawn: as a new WMaterial would look. A test holds the two together. */
	constexpr FLinearColor DefaultBaseColor(1.0f, 1.0f, 1.0f, 1.0f);
	constexpr FLinearColor DefaultEmissiveColor(0.0f, 0.0f, 0.0f, 1.0f);
	constexpr float DefaultMetallic = 0.0f;
	constexpr float DefaultRoughness = 0.5f;

	/** The way every object faces in its own space: along -Z. A light shines this way. */
	const FVector3f ForwardDirection(0.0f, 0.0f, -1.0f);

	/** Everything of a scene that one picture needs, collected in one walk over its entities. */
	struct FSceneContents
	{
		/**
		 * The meshes to draw. Materials holds the material of each, null where a component has none, and DrawData
		 * its per-mesh data, at the same index.
		 */
		std::vector<WStaticMesh*> Meshes;
		std::vector<WMaterial*> Materials;
		std::vector<FDrawData> DrawData;

		/** For each mesh, whether it casts a shadow. */
		std::vector<bool> CastsShadows;

		/** For each mesh, whether its entity mirrors it, which turns the corners of its triangles around. */
		std::vector<bool> IsMirrored;

		/** For each mesh, whether it gets a line around it, and how many do. */
		std::vector<bool> IsOutlined;
		int32 OutlinedMeshCount = 0;

		/** For each directional light in ViewConstants, whether it casts shadows, and its rotation. */
		std::array<bool, FSceneRenderer::MaxDirectionalLights> bLightCastsShadows{};
		std::array<FQuat, FSceneRenderer::MaxDirectionalLights> LightRotations{};

		/** The lights, as the shaders receive them. */
		FViewConstants ViewConstants;

		/** How many lights were left out because the scene has more than the renderer supports. */
		int32 IgnoredLightCount = 0;

		/** The environment of the scene's sky light, with its intensity and the sky light's rotation; null if none. */
		WEnvironmentMap* SkyEnvironment = nullptr;
		float SkyIntensity = 0.0f;
		FQuat SkyRotation = FQuat(1.0f, 0.0f, 0.0f, 0.0f);
	};

	/** A mesh whose geometry has to be copied to the graphics card before it can be drawn. */
	struct FMeshUpload
	{
		WStaticMesh* Mesh = nullptr;
		FStaticMeshBuffers Buffers;
	};

	/** The edges of a mesh's triangles on their way to the graphics card, for a mesh that is drawn as lines. */
	struct FEdgeUpload
	{
		WStaticMesh* Mesh = nullptr;
		nvrhi::BufferHandle Buffer;
		std::vector<uint32> Indices;
	};

	/** Which lights of a scene a picture needs. */
	enum class ECollectedLights : uint8
	{
		/** None, for a picture without lighting. */
		None,

		/** The directional lights and no others, for a picture that shows the shadow maps of one. */
		Directional,

		/** Every light, for a lit picture. */
		All,
	};

	/** What of a mesh a pass draws. */
	enum class EMeshPrimitives : uint8
	{
		/** Its triangles, filled in. */
		Triangles,

		/** The edges of its triangles, as lines. */
		Edges,
	};

	glm::vec4 ToVector(const FLinearColor& Color, float Scale)
	{
		return glm::vec4(Color.R * Scale, Color.G * Scale, Color.B * Scale, 0.0f);
	}

	/**
	 * Returns the matrix that takes a normal from an object's own space to world axes. Where positions are scaled,
	 * normals are scaled by the inverse, which keeps them perpendicular to a surface that is stretched.
	 */
	FMatrix4f MakeNormalMatrix(const FTransform& WorldTransform)
	{
		const FVector3f& Scale = WorldTransform.Scale;
		const FVector3f InverseScale(Scale.x != 0.0f ? 1.0f / Scale.x : 0.0f,
			Scale.y != 0.0f ? 1.0f / Scale.y : 0.0f,
			Scale.z != 0.0f ? 1.0f / Scale.z : 0.0f);

		FMatrix4f Matrix = glm::mat4_cast(WorldTransform.Rotation);
		Matrix[0] *= InverseScale.x;
		Matrix[1] *= InverseScale.y;
		Matrix[2] *= InverseScale.z;
		return Matrix;
	}

	/**
	 * Returns true if a scale turns a shape into its mirror image: it is below zero along one axis or along all
	 * three. Below zero along two axes, it is a half turn and no mirror. A mesh collider turns its triangles by the
	 * same rule (IsMirroring in MeshColliderComponent.cpp, D-122), and the two have to stay the same.
	 */
	bool IsMirroring(const FVector3f& Scale)
	{
		const bool bMirrorsX = Scale.x < 0.0f;
		const bool bMirrorsY = Scale.y < 0.0f;
		const bool bMirrorsZ = Scale.z < 0.0f;
		return (bMirrorsX != bMirrorsY) != bMirrorsZ;
	}

	/**
	 * Adds the draw of a mesh component to Contents, if the component shows anything.
	 *
	 * @param bIsOutlined True if the mesh gets a line around it.
	 */
	void CollectMesh(const WStaticMeshComponent& Component,
		const FTransform& WorldTransform,
		const FCameraView& View,
		const FMatrix4f& RelativeToClip,
		bool bIsOutlined,
		FSceneContents& Contents)
	{
		WStaticMesh* const Mesh = Component.Mesh.Get();
		const bool bIsShown = Component.bVisible && IsValid(Mesh) && Mesh->HasGeometry();
		if (!bIsShown)
		{
			return;
		}

		FDrawData Data;
		Data.LocalToRelative = View.GetCameraRelativeMatrix(WorldTransform);
		Data.LocalToClip = RelativeToClip * Data.LocalToRelative;
		Data.NormalToRelative = MakeNormalMatrix(WorldTransform);

		WMaterial* const Material = IsValid(Component.Material.Get()) ? Component.Material.Get() : nullptr;
		if (Material != nullptr)
		{
			const WTexture* const NormalTexture = Material->NormalTexture.Get();
			const bool bHasNormalTexture = IsValid(NormalTexture) && NormalTexture->HasImage();
			Data.BaseColor = Material->BaseColor;
			Data.EmissiveColor = Material->EmissiveColor;
			Data.MetallicRoughness = glm::vec4(Material->Metallic, Material->Roughness, 0.0f, 0.0f);
			Data.NormalScale =
				glm::vec4(Material->NormalScale, bHasNormalTexture ? 1.0f : 0.0f, Material->OcclusionStrength, 0.0f);
		}
		else
		{
			Data.BaseColor = DefaultBaseColor;
			Data.EmissiveColor = DefaultEmissiveColor;
			Data.MetallicRoughness = glm::vec4(DefaultMetallic, DefaultRoughness, 0.0f, 0.0f);
		}

		Contents.Meshes.push_back(Mesh);
		Contents.Materials.push_back(Material);
		Contents.DrawData.push_back(Data);
		Contents.CastsShadows.push_back(Component.bCastShadows);
		Contents.IsMirrored.push_back(IsMirroring(WorldTransform.Scale));
		Contents.IsOutlined.push_back(bIsOutlined);
		Contents.OutlinedMeshCount += bIsOutlined ? 1 : 0;
	}

	/** Adds a directional light to Contents, if it shines and there is room for it. */
	void CollectDirectionalLight(
		const WDirectionalLightComponent& Light, const FTransform& WorldTransform, FSceneContents& Contents)
	{
		const bool bShines = Light.bVisible && std::isfinite(Light.Intensity) && Light.Intensity > 0.0f;
		if (!bShines)
		{
			return;
		}

		const int32 Index = Contents.ViewConstants.LightCounts.x;
		if (Index == FSceneRenderer::MaxDirectionalLights)
		{
			++Contents.IgnoredLightCount;
			return;
		}

		const FVector3f Direction = glm::normalize(WorldTransform.Rotation * ForwardDirection);
		FDirectionalLightData& Data = Contents.ViewConstants.DirectionalLights[static_cast<std::size_t>(Index)];
		// Which shadow maps the light gets, if any, is decided when the picture is drawn.
		Data.DirectionToLight = glm::vec4(-Direction, -1.0f);
		Data.Illuminance = ToVector(Light.Color, Light.Intensity);
		Contents.bLightCastsShadows[static_cast<std::size_t>(Index)] = Light.bCastShadows;
		Contents.LightRotations[static_cast<std::size_t>(Index)] = glm::normalize(WorldTransform.Rotation);
		Contents.ViewConstants.LightCounts.x = Index + 1;
	}

	/** Adds a point light to Contents, if it shines and there is room for it. */
	void CollectPointLight(const WPointLightComponent& Light,
		const FTransform& WorldTransform,
		const FCameraView& View,
		FSceneContents& Contents)
	{
		const bool bShines = Light.bVisible && std::isfinite(Light.Intensity) && Light.Intensity > 0.0f;
		if (!bShines)
		{
			return;
		}

		const int32 Index = Contents.ViewConstants.LightCounts.y;
		if (Index == FSceneRenderer::MaxPointLights)
		{
			++Contents.IgnoredLightCount;
			return;
		}

		// Like every position, the light's is taken relative to the camera in double precision.
		const FVector3f RelativeLocation = FVector3f(WorldTransform.Location - View.Location);
		const float Range = std::isfinite(Light.Range) ? std::max(Light.Range, 0.0f) : 0.0f;
		FPointLightData& Data = Contents.ViewConstants.PointLights[static_cast<std::size_t>(Index)];
		Data.LocationAndRange = glm::vec4(RelativeLocation, Range);
		Data.Intensity = ToVector(Light.Color, Light.Intensity);
		Contents.ViewConstants.LightCounts.y = Index + 1;
	}

	/** Makes a sky light the scene's sky light, if it shines and the scene has none yet. */
	void CollectSkyLight(const WSkyLightComponent& Light, const FTransform& WorldTransform, FSceneContents& Contents)
	{
		WEnvironmentMap* const Environment = Light.Environment.Get();
		const bool bShines = Light.bVisible && std::isfinite(Light.Intensity) && Light.Intensity > 0.0f &&
			IsValid(Environment) && Environment->HasImage();
		if (!bShines || Contents.SkyEnvironment != nullptr)
		{
			return;
		}

		Contents.SkyEnvironment = Environment;
		Contents.SkyIntensity = Light.Intensity;
		Contents.SkyRotation = glm::normalize(WorldTransform.Rotation);
	}

	/**
	 * Walks the entities of a scene once and collects what a picture of it needs.
	 *
	 * @param CollectedLights Which lights the picture needs: the others are left out.
	 * @param HiddenEntities The identifiers of the entities that are left out, with the entities below them.
	 * @param OutlinedEntities The identifiers of the entities that get a line around what they and the entities
	 * below them show.
	 */
	FSceneContents CollectScene(const WScene& Scene,
		const FCameraView& View,
		float AspectRatio,
		ECollectedLights CollectedLights,
		std::span<const int64> HiddenEntities,
		std::span<const int64> OutlinedEntities)
	{
		const FMatrix4f RelativeToClip = View.GetProjectionMatrix(AspectRatio) * View.GetViewMatrix();

		/** An entity that is still to be visited, with what it has from its parent. */
		struct FPendingEntity
		{
			const WEntity* Entity = nullptr;

			/** The world transform of its parent. */
			FTransform ParentTransform;

			/** True if an entity above it is outlined, which outlines it too. */
			bool bIsBelowOutlined = false;
		};

		// Entities wait on a stack. They are pushed in reverse, so that they are visited in the order of the scene:
		// "the first light" is then the first in the scene.
		std::vector<FPendingEntity> Pending;
		const std::vector<TObjectPtr<WEntity>>& Roots = Scene.GetRootEntities();
		for (std::size_t Index = Roots.size(); Index > 0; --Index)
		{
			Pending.push_back({Roots[Index - 1].Get(), FTransform(), false});
		}

		FSceneContents Contents;
		while (!Pending.empty())
		{
			const FPendingEntity Current = Pending.back();
			Pending.pop_back();
			// A hidden entity is left out with everything below it, whose children are then never visited.
			if (!IsValid(Current.Entity) ||
				std::ranges::find(HiddenEntities, Current.Entity->GetId()) != HiddenEntities.end())
			{
				continue;
			}

			const FTransform WorldTransform =
				FTransform::Combine(Current.ParentTransform, Current.Entity->GetRelativeTransform());
			const bool bIsOutlined = Current.bIsBelowOutlined ||
				std::ranges::find(OutlinedEntities, Current.Entity->GetId()) != OutlinedEntities.end();
			const std::vector<TObjectPtr<WEntity>>& Children = Current.Entity->GetChildren();
			for (std::size_t Index = Children.size(); Index > 0; --Index)
			{
				Pending.push_back({Children[Index - 1].Get(), WorldTransform, bIsOutlined});
			}

			for (const TObjectPtr<WComponent>& Component : Current.Entity->GetComponents())
			{
				if (!IsValid(Component.Get()))
				{
					continue;
				}

				if (const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Component.Get()))
				{
					CollectMesh(*Mesh, WorldTransform, View, RelativeToClip, bIsOutlined, Contents);
				}
				else if (CollectedLights == ECollectedLights::None)
				{
					continue;
				}
				else if (const WDirectionalLightComponent* const Sun =
							 Cast<WDirectionalLightComponent>(Component.Get()))
				{
					CollectDirectionalLight(*Sun, WorldTransform, Contents);
				}
				else if (CollectedLights == ECollectedLights::Directional)
				{
					continue;
				}
				else if (const WPointLightComponent* const Lamp = Cast<WPointLightComponent>(Component.Get()))
				{
					CollectPointLight(*Lamp, WorldTransform, View, Contents);
				}
				else if (const WSkyLightComponent* const Sky = Cast<WSkyLightComponent>(Component.Get()))
				{
					CollectSkyLight(*Sky, WorldTransform, Contents);
				}
			}
		}

		return Contents;
	}

	/** Creates the buffers for a mesh's geometry on the graphics card. Their content is written separately. */
	bool CreateMeshBuffers(nvrhi::IDevice& Device, WStaticMesh& Mesh, FStaticMeshBuffers& OutBuffers)
	{
		nvrhi::BufferDesc VertexDescription;
		VertexDescription.byteSize = Mesh.GetVertices().size() * sizeof(FStaticMeshVertex);
		VertexDescription.isVertexBuffer = true;
		VertexDescription.debugName = "StaticMeshVertices";
		VertexDescription.initialState = nvrhi::ResourceStates::VertexBuffer;
		VertexDescription.keepInitialState = true;

		nvrhi::BufferDesc IndexDescription;
		IndexDescription.byteSize = Mesh.GetIndices().size() * sizeof(uint32);
		IndexDescription.isIndexBuffer = true;
		IndexDescription.debugName = "StaticMeshIndices";
		IndexDescription.initialState = nvrhi::ResourceStates::IndexBuffer;
		IndexDescription.keepInitialState = true;

		OutBuffers.Mesh = &Mesh;
		OutBuffers.GeometryVersion = Mesh.GetGeometryVersion();
		OutBuffers.IndexCount = static_cast<uint32>(Mesh.GetIndices().size());
		OutBuffers.VertexBuffer = Device.createBuffer(VertexDescription);
		OutBuffers.IndexBuffer = Device.createBuffer(IndexDescription);
		return OutBuffers.VertexBuffer != nullptr && OutBuffers.IndexBuffer != nullptr;
	}

	/**
	 * Returns the corners of the edges of a mesh's triangles: two for each edge and three edges for each triangle,
	 * which is what the wireframe view mode draws lines between. An edge that two triangles share is there twice.
	 */
	std::vector<uint32> MakeEdgeIndices(const std::vector<uint32>& TriangleIndices)
	{
		constexpr std::size_t CornersPerTriangle = 3;
		constexpr std::size_t CornersPerEdge = 2;
		std::vector<uint32> EdgeIndices;
		EdgeIndices.reserve(TriangleIndices.size() * CornersPerEdge);
		for (std::size_t First = 0; First + CornersPerTriangle <= TriangleIndices.size(); First += CornersPerTriangle)
		{
			for (std::size_t Corner = 0; Corner < CornersPerTriangle; ++Corner)
			{
				EdgeIndices.push_back(TriangleIndices[First + Corner]);
				EdgeIndices.push_back(TriangleIndices[First + (Corner + 1) % CornersPerTriangle]);
			}
		}
		return EdgeIndices;
	}

	/** Creates the buffer for the edges of a mesh's triangles on the graphics card. Its content is written separately.
	 */
	nvrhi::BufferHandle CreateEdgeBuffer(nvrhi::IDevice& Device, std::size_t EdgeIndexCount)
	{
		nvrhi::BufferDesc Description;
		Description.byteSize = EdgeIndexCount * sizeof(uint32);
		Description.isIndexBuffer = true;
		Description.debugName = "StaticMeshEdges";
		Description.initialState = nvrhi::ResourceStates::IndexBuffer;
		Description.keepInitialState = true;
		return Device.createBuffer(Description);
	}

	/**
	 * Creates the pipelines that draw static meshes with the given fragment shader, with depth testing and without
	 * the backs of triangles: one for meshes as they are made and one for mirrored meshes.
	 *
	 * @param BindingLayouts The layouts of what the shaders read, in the order of their descriptor sets: the
	 * scene's data, then the material's textures, then what belongs to the render target.
	 * @param ColorFormat The format of the surface the pipelines draw on.
	 * @param DepthFormat The format of the depth buffer that goes with it.
	 */
	FMeshPipelines CreateMeshPipelines(nvrhi::IDevice& Device,
		nvrhi::IInputLayout* InputLayout,
		nvrhi::IShader* VertexShader,
		nvrhi::IShader* FragmentShader,
		std::span<nvrhi::IBindingLayout* const> BindingLayouts,
		nvrhi::Format ColorFormat,
		nvrhi::Format DepthFormat)
	{
		nvrhi::GraphicsPipelineDesc Description;
		Description.primType = nvrhi::PrimitiveType::TriangleList;
		Description.inputLayout = InputLayout;
		Description.VS = VertexShader;
		Description.PS = FragmentShader;
		for (nvrhi::IBindingLayout* const BindingLayout : BindingLayouts)
		{
			Description.bindingLayouts.push_back(BindingLayout);
		}
		Description.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;
		Description.renderState.rasterState.depthClipEnable = true;
		Description.renderState.depthStencilState.depthTestEnable = true;
		Description.renderState.depthStencilState.depthWriteEnable = true;
		Description.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::GreaterOrEqual;

		nvrhi::FramebufferInfo TargetFormats;
		TargetFormats.addColorFormat(ColorFormat);
		TargetFormats.setDepthFormat(DepthFormat);

		// Triangles face the viewer when their corners run counter-clockwise, and the backs are not drawn. A
		// mirror turns the corners around, so for a mirrored mesh the front is the side that has them clockwise.
		FMeshPipelines Pipelines;
		Description.renderState.rasterState.frontCounterClockwise = true;
		Pipelines.AsMade = Device.createGraphicsPipeline(Description, TargetFormats);
		Description.renderState.rasterState.frontCounterClockwise = false;
		Pipelines.Mirrored = Device.createGraphicsPipeline(Description, TargetFormats);
		return Pipelines;
	}

	/**
	 * Creates the pipeline that draws the edges of the triangles of static meshes, as lines a pixel wide, with depth
	 * testing, so that of two lines that cross the nearer is seen. It is given the corners of the edges in place of
	 * those of the triangles (MakeEdgeIndices). A line has no back: the edges of triangles that face away are drawn
	 * like the others, and a mirrored mesh needs no pipeline of its own.
	 *
	 * @param BindingLayouts The layouts of what the shaders read, in the order of their descriptor sets.
	 * @param ColorFormat The format of the surface the pipeline draws on.
	 * @param DepthFormat The format of the depth buffer that goes with it.
	 */
	nvrhi::GraphicsPipelineHandle CreateWireframePipeline(nvrhi::IDevice& Device,
		nvrhi::IInputLayout* InputLayout,
		nvrhi::IShader* VertexShader,
		nvrhi::IShader* FragmentShader,
		std::span<nvrhi::IBindingLayout* const> BindingLayouts,
		nvrhi::Format ColorFormat,
		nvrhi::Format DepthFormat)
	{
		nvrhi::GraphicsPipelineDesc Description;
		Description.primType = nvrhi::PrimitiveType::LineList;
		Description.inputLayout = InputLayout;
		Description.VS = VertexShader;
		Description.PS = FragmentShader;
		for (nvrhi::IBindingLayout* const BindingLayout : BindingLayouts)
		{
			Description.bindingLayouts.push_back(BindingLayout);
		}
		Description.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		Description.renderState.rasterState.depthClipEnable = true;
		Description.renderState.depthStencilState.depthTestEnable = true;
		Description.renderState.depthStencilState.depthWriteEnable = true;
		Description.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::GreaterOrEqual;

		nvrhi::FramebufferInfo TargetFormats;
		TargetFormats.addColorFormat(ColorFormat);
		TargetFormats.setDepthFormat(DepthFormat);
		return Device.createGraphicsPipeline(Description, TargetFormats);
	}

	/**
	 * Creates the pipeline that draws the sky: one triangle over the whole surface at the farthest depth, which
	 * passes the depth test only where nothing has been drawn.
	 */
	nvrhi::GraphicsPipelineHandle CreateSkyPipeline(nvrhi::IDevice& Device,
		nvrhi::IBindingLayout* SceneBindingLayout,
		nvrhi::Format ColorFormat,
		nvrhi::Format DepthFormat)
	{
		const nvrhi::ShaderHandle VertexShader =
			FShaderLibrary::CreateShader(Device, "Sky.vert", nvrhi::ShaderType::Vertex);
		const nvrhi::ShaderHandle FragmentShader =
			FShaderLibrary::CreateShader(Device, "Sky.frag", nvrhi::ShaderType::Pixel);
		if (VertexShader == nullptr || FragmentShader == nullptr)
		{
			return nullptr;
		}

		nvrhi::GraphicsPipelineDesc Description;
		Description.primType = nvrhi::PrimitiveType::TriangleList;
		Description.VS = VertexShader;
		Description.PS = FragmentShader;
		Description.bindingLayouts.push_back(SceneBindingLayout);
		Description.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		Description.renderState.depthStencilState.depthTestEnable = true;
		Description.renderState.depthStencilState.depthWriteEnable = false;
		Description.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::GreaterOrEqual;

		nvrhi::FramebufferInfo TargetFormats;
		TargetFormats.addColorFormat(ColorFormat);
		TargetFormats.setDepthFormat(DepthFormat);
		return Device.createGraphicsPipeline(Description, TargetFormats);
	}

	/**
	 * Creates the pipeline that fits the lit scene to the display: one triangle over the whole surface.
	 *
	 * @param OutputFormat The format of the surface the pipeline draws on.
	 */
	nvrhi::GraphicsPipelineHandle CreateTonemapPipeline(
		nvrhi::IDevice& Device, nvrhi::IBindingLayout* BindingLayout, nvrhi::Format OutputFormat)
	{
		const nvrhi::ShaderHandle VertexShader =
			FShaderLibrary::CreateShader(Device, "FullScreen.vert", nvrhi::ShaderType::Vertex);
		const nvrhi::ShaderHandle FragmentShader =
			FShaderLibrary::CreateShader(Device, "Tonemap.frag", nvrhi::ShaderType::Pixel);
		if (VertexShader == nullptr || FragmentShader == nullptr)
		{
			return nullptr;
		}

		nvrhi::GraphicsPipelineDesc Description;
		Description.primType = nvrhi::PrimitiveType::TriangleList;
		Description.VS = VertexShader;
		Description.PS = FragmentShader;
		Description.bindingLayouts.push_back(BindingLayout);
		Description.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
		Description.renderState.depthStencilState.depthTestEnable = false;
		Description.renderState.depthStencilState.depthWriteEnable = false;

		nvrhi::FramebufferInfo TargetFormats;
		TargetFormats.addColorFormat(OutputFormat);
		return Device.createGraphicsPipeline(Description, TargetFormats);
	}
}

std::unique_ptr<FSceneRenderer> FSceneRenderer::Create(FRenderDevice& Device, std::string& OutError)
{
	std::unique_ptr<FImplementation> NewImplementation = std::make_unique<FImplementation>();
	NewImplementation->Context = Device.Context;
	nvrhi::IDevice& RenderInterface = *NewImplementation->Context->GetDevice();

	const nvrhi::ShaderHandle VertexShader =
		FShaderLibrary::CreateShader(RenderInterface, "StaticMesh.vert", nvrhi::ShaderType::Vertex);
	const nvrhi::ShaderHandle LitShader =
		FShaderLibrary::CreateShader(RenderInterface, "Lit.frag", nvrhi::ShaderType::Pixel);
	const nvrhi::ShaderHandle UnlitShader =
		FShaderLibrary::CreateShader(RenderInterface, "Unlit.frag", nvrhi::ShaderType::Pixel);
	const nvrhi::ShaderHandle CascadeShader =
		FShaderLibrary::CreateShader(RenderInterface, "ShadowCascades.frag", nvrhi::ShaderType::Pixel);
	if (VertexShader == nullptr || LitShader == nullptr || UnlitShader == nullptr || CascadeShader == nullptr)
	{
		OutError = "the graphics card did not accept the engine's shaders";
		return nullptr;
	}

	// The attributes are numbered in this order, which is the order of the inputs of StaticMesh.vert.
	std::array<nvrhi::VertexAttributeDesc, 3> Attributes;
	Attributes[0].name = "Position";
	Attributes[0].format = nvrhi::Format::RGB32_FLOAT;
	Attributes[0].offset = static_cast<uint32>(offsetof(FStaticMeshVertex, Position));
	Attributes[1].name = "Normal";
	Attributes[1].format = nvrhi::Format::RGB32_FLOAT;
	Attributes[1].offset = static_cast<uint32>(offsetof(FStaticMeshVertex, Normal));
	Attributes[2].name = "TextureCoordinate";
	Attributes[2].format = nvrhi::Format::RG32_FLOAT;
	Attributes[2].offset = static_cast<uint32>(offsetof(FStaticMeshVertex, TextureCoordinate));
	for (nvrhi::VertexAttributeDesc& Attribute : Attributes)
	{
		Attribute.elementStride = static_cast<uint32>(sizeof(FStaticMeshVertex));
	}
	const nvrhi::InputLayoutHandle InputLayout =
		RenderInterface.createInputLayout(Attributes.data(), static_cast<uint32>(Attributes.size()), VertexShader);

	// Slot 0 of the buffers is the array of FDrawData and slot 0 of the constant buffers the FViewConstants;
	// see SceneData.glsl for how the shaders name them. The data of the scene is descriptor set 0 in the shaders and
	// the textures of a material are set 1; each layout says which set it is, because both number their slots
	// from zero.
	NewImplementation->SceneBindingLayout =
		RenderInterface.createBindingLayout(nvrhi::BindingLayoutDesc()
												.setVisibility(nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel)
												.setRegisterSpaceAndDescriptorSet(0)
												.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0))
												.addItem(nvrhi::BindingLayoutItem::ConstantBuffer(0))
												.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1))
												.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2))
												.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3))
												.addItem(nvrhi::BindingLayoutItem::Sampler(0))
												.addItem(nvrhi::BindingLayoutItem::Sampler(1))
												.addItem(nvrhi::BindingLayoutItem::Sampler(2)));
	NewImplementation->TonemapBindingLayout =
		RenderInterface.createBindingLayout(nvrhi::BindingLayoutDesc()
												.setVisibility(nvrhi::ShaderType::Pixel)
												.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
												.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(float))));

	// One texture and one sampler for each EMaterialTextureSlot; see MaterialTextures.glsl.
	nvrhi::BindingLayoutDesc MaterialLayoutDescription;
	MaterialLayoutDescription.setVisibility(nvrhi::ShaderType::Pixel);
	MaterialLayoutDescription.setRegisterSpaceAndDescriptorSet(1);
	for (uint32 Slot = 0; Slot < MaterialTextureSlotCount; ++Slot)
	{
		MaterialLayoutDescription.addItem(nvrhi::BindingLayoutItem::Texture_SRV(Slot));
		MaterialLayoutDescription.addItem(nvrhi::BindingLayoutItem::Sampler(Slot));
	}
	NewImplementation->MaterialBindingLayout = RenderInterface.createBindingLayout(MaterialLayoutDescription);

	if (InputLayout == nullptr || NewImplementation->SceneBindingLayout == nullptr ||
		NewImplementation->TonemapBindingLayout == nullptr || NewImplementation->MaterialBindingLayout == nullptr)
	{
		OutError = "the graphics card could not create the layouts of the renderer's vertices and shader data";
		return nullptr;
	}

	nvrhi::BufferDesc ViewBufferDescription;
	ViewBufferDescription.byteSize = sizeof(FViewConstants);
	ViewBufferDescription.isConstantBuffer = true;
	ViewBufferDescription.debugName = "ViewConstants";
	ViewBufferDescription.initialState = nvrhi::ResourceStates::ConstantBuffer;
	ViewBufferDescription.keepInitialState = true;
	NewImplementation->ViewBuffer = RenderInterface.createBuffer(ViewBufferDescription);
	if (NewImplementation->ViewBuffer == nullptr)
	{
		OutError = "the graphics card could not create the buffer for the lights of a scene";
		return nullptr;
	}

	if (!NewImplementation->Shadows.Initialize(NewImplementation->Context))
	{
		OutError = "the graphics card could not create what shadows need";
		return nullptr;
	}

	if (!NewImplementation->Environments.Initialize(NewImplementation->Context))
	{
		OutError = "the graphics card could not create what lighting from an environment needs";
		return nullptr;
	}

	if (!NewImplementation->Textures.Initialize(NewImplementation->Context))
	{
		OutError = "the graphics card could not create the samplers and the default texture of materials";
		return nullptr;
	}

	// What belongs to the render target, as the lit pass reads it: descriptor set 2, see TargetData.glsl.
	NewImplementation->TargetBindingLayout =
		RenderInterface.createBindingLayout(nvrhi::BindingLayoutDesc()
												.setVisibility(nvrhi::ShaderType::Pixel)
												.setRegisterSpaceAndDescriptorSet(2)
												.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
												.addItem(nvrhi::BindingLayoutItem::Sampler(0)));
	const nvrhi::ShaderHandle PrepassShader =
		FShaderLibrary::CreateShader(RenderInterface, "Prepass.frag", nvrhi::ShaderType::Pixel);
	const bool bHasOcclusionPasses = NewImplementation->Occlusion.Initialize(NewImplementation->Context,
		FRenderTarget::FImplementation::OcclusionFormat,
		FRenderTarget::FImplementation::ColorFormat);
	if (NewImplementation->TargetBindingLayout == nullptr || PrepassShader == nullptr || !bHasOcclusionPasses)
	{
		OutError = "the graphics card could not create what ambient occlusion needs";
		return nullptr;
	}

	// The layouts of what each pipeline reads, in the order of the descriptor sets.
	nvrhi::IBindingLayout* const SceneLayout = NewImplementation->SceneBindingLayout;
	nvrhi::IBindingLayout* const MaterialLayout = NewImplementation->MaterialBindingLayout;
	nvrhi::IBindingLayout* const TargetLayout = NewImplementation->TargetBindingLayout;
	const std::array<nvrhi::IBindingLayout*, 3> LitLayouts{SceneLayout, MaterialLayout, TargetLayout};
	const std::array<nvrhi::IBindingLayout*, 2> UnlitLayouts{SceneLayout, MaterialLayout};
	const std::array<nvrhi::IBindingLayout*, 1> PrepassLayouts{SceneLayout};
	const std::array<nvrhi::IBindingLayout*, 1> CascadeLayouts{SceneLayout};

	NewImplementation->LitPipelines = CreateMeshPipelines(RenderInterface,
		InputLayout,
		VertexShader,
		LitShader,
		LitLayouts,
		FRenderTarget::FImplementation::SceneColorFormat,
		FRenderTarget::FImplementation::DepthFormat);
	NewImplementation->UnlitPipelines = CreateMeshPipelines(RenderInterface,
		InputLayout,
		VertexShader,
		UnlitShader,
		UnlitLayouts,
		FRenderTarget::FImplementation::ColorFormat,
		FRenderTarget::FImplementation::DepthFormat);
	NewImplementation->PrepassPipelines = CreateMeshPipelines(RenderInterface,
		InputLayout,
		VertexShader,
		PrepassShader,
		PrepassLayouts,
		FRenderTarget::FImplementation::NormalFormat,
		FRenderTarget::FImplementation::DepthFormat);
	NewImplementation->WireframePipeline = CreateWireframePipeline(RenderInterface,
		InputLayout,
		VertexShader,
		UnlitShader,
		UnlitLayouts,
		FRenderTarget::FImplementation::ColorFormat,
		FRenderTarget::FImplementation::DepthFormat);
	NewImplementation->CascadePipelines = CreateMeshPipelines(RenderInterface,
		InputLayout,
		VertexShader,
		CascadeShader,
		CascadeLayouts,
		FRenderTarget::FImplementation::ColorFormat,
		FRenderTarget::FImplementation::DepthFormat);
	NewImplementation->TonemapPipeline = CreateTonemapPipeline(
		RenderInterface, NewImplementation->TonemapBindingLayout, FRenderTarget::FImplementation::ColorFormat);
	NewImplementation->SkyPipeline = CreateSkyPipeline(RenderInterface,
		NewImplementation->SceneBindingLayout,
		FRenderTarget::FImplementation::SceneColorFormat,
		FRenderTarget::FImplementation::DepthFormat);
	if (!NewImplementation->Outlines.Initialize(NewImplementation->Context,
			InputLayout,
			VertexShader,
			NewImplementation->SceneBindingLayout,
			FRenderTarget::FImplementation::OutlineMaskFormat,
			FRenderTarget::FImplementation::ColorFormat))
	{
		OutError = "the graphics card could not create what the lines around outlined meshes need";
		return nullptr;
	}

	const bool bHasMeshPipelines = NewImplementation->LitPipelines.IsComplete() &&
		NewImplementation->UnlitPipelines.IsComplete() && NewImplementation->PrepassPipelines.IsComplete() &&
		NewImplementation->CascadePipelines.IsComplete() && NewImplementation->WireframePipeline != nullptr;
	if (!bHasMeshPipelines || NewImplementation->TonemapPipeline == nullptr ||
		NewImplementation->SkyPipeline == nullptr)
	{
		OutError = "the graphics card could not create the pipelines that draw and light meshes";
		return nullptr;
	}

	return std::make_unique<FSceneRenderer>(std::move(NewImplementation));
}

FSceneRenderer::FSceneRenderer(std::unique_ptr<FImplementation> InImplementation)
	: Implementation(std::move(InImplementation))
{
}

FSceneRenderer::~FSceneRenderer() = default;

bool FSceneRenderer::Render(const WScene& Scene, const FCameraView& View, FRenderTarget& Target, std::string& OutError)
{
	if (!View.IsValid())
	{
		OutError = "the camera view is not valid: its location and rotation must be finite, its rotation a unit "
				   "quaternion, its field of view between 1 and 179 degrees, and its near plane and exposure "
				   "greater than zero";
		return false;
	}
	if (!IsValid(&Scene))
	{
		OutError = "the scene has been destroyed";
		return false;
	}

	FRenderTarget::FImplementation& TargetData = *Target.Implementation;
	WW_CHECKF(TargetData.Context == Implementation->Context,
		"A render target can only be drawn to by a renderer of the render device that created it");

	// The copy of a mesh or texture on the graphics card is released once the mesh or texture itself is gone, and
	// so are the bindings of a material. The bindings for components without a material, under the null key, stay.
	std::erase_if(Implementation->MeshBuffers,
		[](const std::pair<const WStaticMesh* const, FStaticMeshBuffers>& Entry)
		{ return Entry.second.Mesh.Get() == nullptr; });
	Implementation->Textures.ReleaseUnused();
	Implementation->Environments.ReleaseUnused();
	std::erase_if(Implementation->Materials,
		[](const std::pair<const WMaterial* const, FMaterialBindings>& Entry)
		{ return Entry.first != nullptr && Entry.second.Material.Get() == nullptr; });

	const bool bIsLit = ViewMode == ESceneViewMode::Lit;
	const bool bShowsOcclusion = ViewMode == ESceneViewMode::AmbientOcclusion;
	const bool bIsWireframe = ViewMode == ESceneViewMode::Wireframe;
	const bool bShowsCascades = ViewMode == ESceneViewMode::ShadowCascades;
	// A lit picture reads every light of the scene. One of the shadow cascades reads the directional lights, for the
	// shadow maps of the first that casts shadows, and no picture but those two reads any light.
	const bool bReadsLights = bIsLit || bShowsCascades;
	const ECollectedLights CollectedLights =
		bIsLit ? ECollectedLights::All : (bShowsCascades ? ECollectedLights::Directional : ECollectedLights::None);
	const bool bOcclusionIsSwitchedOn = std::isfinite(AmbientOcclusionRadius) && AmbientOcclusionRadius > 0.0f &&
		std::isfinite(AmbientOcclusionIntensity) && AmbientOcclusionIntensity > 0.0f;
	const bool bHasOcclusion = (bIsLit || bShowsOcclusion) && bOcclusionIsSwitchedOn;
	const float AspectRatio = static_cast<float>(TargetData.Width) / static_cast<float>(TargetData.Height);
	const FSceneContents Contents =
		CollectScene(Scene, View, AspectRatio, CollectedLights, HiddenEntities, OutlinedEntities);
	const int32 DrawCount = static_cast<int32>(Contents.Meshes.size());

	// A line is drawn if there is something to draw it around and it has a width. A width that is no number is
	// none.
	const float OutlineLineWidth = std::isfinite(OutlineWidth) ? std::min(OutlineWidth, MaxOutlineWidth) : 0.0f;
	const bool bHasOutlines = Contents.OutlinedMeshCount > 0 && OutlineLineWidth > 0.0f;

	// Everything that can fail happens before the first command is recorded, so that a failure leaves the target
	// as it was.
	nvrhi::IDevice& Device = *Implementation->Context->GetDevice();
	std::vector<FMeshUpload> Uploads;
	for (WStaticMesh* const Mesh : Contents.Meshes)
	{
		const auto Existing = Implementation->MeshBuffers.find(Mesh);
		const bool bIsCurrent = Existing != Implementation->MeshBuffers.end() &&
			Existing->second.GeometryVersion == Mesh->GetGeometryVersion();
		const bool bIsPending =
			std::ranges::any_of(Uploads, [Mesh](const FMeshUpload& Upload) { return Upload.Mesh == Mesh; });
		if (bIsCurrent || bIsPending)
		{
			continue;
		}

		FMeshUpload Upload;
		Upload.Mesh = Mesh;
		if (!CreateMeshBuffers(Device, *Mesh, Upload.Buffers))
		{
			OutError = std::format("the graphics card has no room for a mesh of {} vertices and {} triangles",
				Mesh->GetVertices().size(),
				Mesh->GetTriangleCount());
			return false;
		}
		Uploads.push_back(std::move(Upload));
	}

	// A picture of edges needs the corners of the edges of each mesh, which are made from those of its triangles
	// the first time the mesh is drawn like that, and again when it has other geometry. No other picture needs them.
	std::vector<FEdgeUpload> EdgeUploads;
	if (bIsWireframe)
	{
		for (WStaticMesh* const Mesh : Contents.Meshes)
		{
			const auto Existing = Implementation->MeshBuffers.find(Mesh);
			const bool bHasEdges = Existing != Implementation->MeshBuffers.end() &&
				Existing->second.GeometryVersion == Mesh->GetGeometryVersion() &&
				Existing->second.EdgeIndexBuffer != nullptr;
			const bool bIsPending =
				std::ranges::any_of(EdgeUploads, [Mesh](const FEdgeUpload& Upload) { return Upload.Mesh == Mesh; });
			if (bHasEdges || bIsPending)
			{
				continue;
			}

			FEdgeUpload Upload;
			Upload.Mesh = Mesh;
			Upload.Indices = MakeEdgeIndices(Mesh->GetIndices());
			Upload.Buffer = CreateEdgeBuffer(Device, Upload.Indices.size());
			if (Upload.Buffer == nullptr)
			{
				OutError = std::format(
					"the graphics card has no room for the edges of a mesh of {} triangles", Mesh->GetTriangleCount());
				return false;
			}
			EdgeUploads.push_back(std::move(Upload));
		}
	}

	std::vector<nvrhi::IBindingSet*> MaterialBindingSets;
	MaterialBindingSets.reserve(Contents.Materials.size());
	for (WMaterial* const Material : Contents.Materials)
	{
		nvrhi::IBindingSet* const BindingSet = Implementation->FindOrCreateMaterialBindings(Material);
		if (BindingSet == nullptr)
		{
			OutError = "the graphics card has no room for the textures of the scene's materials";
			return false;
		}
		MaterialBindingSets.push_back(BindingSet);
	}

	// Each directional light that casts shadows gets one shadow map for each cascade. There are none in a picture
	// that reads no lights, without a usable shadow distance, or in which nothing casts a shadow.
	const bool bAnyMeshCastsShadows = std::ranges::find(Contents.CastsShadows, true) != Contents.CastsShadows.end();
	const bool bShadowsArePossible =
		bReadsLights && bAnyMeshCastsShadows && std::isfinite(ShadowDistance) && ShadowDistance > 0.0f;
	std::vector<int32> ShadowLights;
	for (int32 LightIndex = 0; bShadowsArePossible && LightIndex < Contents.ViewConstants.LightCounts.x; ++LightIndex)
	{
		if (Contents.bLightCastsShadows[static_cast<std::size_t>(LightIndex)])
		{
			ShadowLights.push_back(LightIndex);
		}
	}
	// A picture of the shadow cascades shows the shadow maps of one light, the first that has any, and of no other.
	const std::size_t ShownShadowLightCount = 1;
	if (bShowsCascades && ShadowLights.size() > ShownShadowLightCount)
	{
		ShadowLights.resize(ShownShadowLightCount);
	}
	const int32 ShadowMapCount = static_cast<int32>(ShadowLights.size()) * FShadowCascades::CascadeCount;
	const int32 ClampedShadowMapSize = std::clamp(ShadowMapSize, MinShadowMapSize, MaxShadowMapSize);
	if (ShadowMapCount > 0 && !Implementation->Shadows.Prepare(ShadowMapCount, ClampedShadowMapSize))
	{
		OutError = std::format("the graphics card has no room for {} shadow maps of {} pixels a side",
			ShadowMapCount,
			ClampedShadowMapSize);
		return false;
	}

	// The environment of the scene's sky light, or the black one if it has none.
	const FEnvironmentResource* const Environment = Contents.SkyEnvironment != nullptr
		? Implementation->Environments.FindOrCreate(Contents.SkyEnvironment)
		: &Implementation->Environments.GetBlack();
	if (Environment == nullptr)
	{
		OutError = "the graphics card has no room for the environment of the scene's sky light";
		return false;
	}

	// The buffer of per-mesh data grows by doubling, and exists even for a scene without meshes, because the sky
	// is drawn with the same bindings.
	nvrhi::BufferHandle DrawBuffer = Implementation->DrawBuffer;
	int32 DrawBufferCapacity = Implementation->DrawBufferCapacity;
	if (DrawBuffer == nullptr || DrawCount > DrawBufferCapacity)
	{
		DrawBufferCapacity = std::max(DrawBufferCapacity, MinDrawBufferCapacity);
		while (DrawBufferCapacity < DrawCount)
		{
			DrawBufferCapacity *= 2;
		}

		nvrhi::BufferDesc DrawBufferDescription;
		DrawBufferDescription.byteSize = static_cast<uint64>(DrawBufferCapacity) * sizeof(FDrawData);
		DrawBufferDescription.structStride = static_cast<uint32>(sizeof(FDrawData));
		DrawBufferDescription.debugName = "DrawData";
		DrawBufferDescription.initialState = nvrhi::ResourceStates::ShaderResource;
		DrawBufferDescription.keepInitialState = true;
		DrawBuffer = Device.createBuffer(DrawBufferDescription);
		if (DrawBuffer == nullptr)
		{
			OutError = std::format("the graphics card has no room for the data of {} meshes", DrawCount);
			return false;
		}
	}

	// The bindings name the buffer and the environment's textures, so they are made again when any of them is
	// another than before.
	const bool bBindingsAreCurrent = Implementation->SceneBindingSet != nullptr &&
		DrawBuffer == Implementation->DrawBuffer &&
		Implementation->BoundShadowMaps == Implementation->Shadows.GetTexture() &&
		Implementation->BoundReflections == Environment->Reflections.Get() &&
		Implementation->BoundPicture == Environment->Picture.Get();
	if (!bBindingsAreCurrent)
	{
		nvrhi::BindingSetHandle NewBindingSet = Device.createBindingSet(
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, DrawBuffer))
				.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, Implementation->ViewBuffer))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(1, Environment->Reflections))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(2, Environment->Picture))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(3, Implementation->Shadows.GetTexture()))
				.addItem(nvrhi::BindingSetItem::Sampler(0, Implementation->Environments.GetReflectionsSampler()))
				.addItem(nvrhi::BindingSetItem::Sampler(1, Implementation->Environments.GetPictureSampler()))
				.addItem(nvrhi::BindingSetItem::Sampler(2, Implementation->Shadows.GetSampler())),
			Implementation->SceneBindingLayout);
		if (NewBindingSet == nullptr)
		{
			OutError = "the graphics card could not bind the data of the scene";
			return false;
		}

		Implementation->SceneBindingSet = std::move(NewBindingSet);
		Implementation->BoundReflections = Environment->Reflections.Get();
		Implementation->BoundPicture = Environment->Picture.Get();
		Implementation->BoundShadowMaps = Implementation->Shadows.GetTexture();
	}
	Implementation->DrawBuffer = std::move(DrawBuffer);
	Implementation->DrawBufferCapacity = DrawBufferCapacity;

	if (ShadowMapCount > 0 &&
		!Implementation->Shadows.BindSceneData(Implementation->DrawBuffer, Implementation->ViewBuffer))
	{
		OutError = "the graphics card could not bind the data of the scene for drawing shadows";
		return false;
	}

	// The lights of the picture, with what the sky light and the shadows add to them.
	FViewConstants ViewConstants = Contents.ViewConstants;
	ViewConstants.ScreenParameters = glm::vec4(
		1.0f / static_cast<float>(TargetData.Width), 1.0f / static_cast<float>(TargetData.Height), 0.0f, 0.0f);
	for (std::size_t ShadowIndex = 0; ShadowIndex < ShadowLights.size(); ++ShadowIndex)
	{
		const std::size_t LightIndex = static_cast<std::size_t>(ShadowLights[ShadowIndex]);
		const std::size_t FirstLayer = ShadowIndex * FShadowCascades::CascadeCount;
		const FShadowCascades Cascades = FShadowCascades::Compute(
			View, AspectRatio, Contents.LightRotations[LightIndex], ShadowDistance, ClampedShadowMapSize);

		ViewConstants.DirectionalLights[LightIndex].DirectionToLight.w = static_cast<float>(FirstLayer);
		for (std::size_t Cascade = 0; Cascade < Cascades.Cascades.size(); ++Cascade)
		{
			// How the view is cut into cascades, and how large their pixels are, is the same for every light.
			const FShadowCascade& Source = Cascades.Cascades[Cascade];
			ViewConstants.ShadowMatrices[FirstLayer + Cascade] = Source.RelativeToShadow;
			ViewConstants.ShadowCascadeFarDistances[static_cast<glm::length_t>(Cascade)] = Source.FarDistance;
			ViewConstants.ShadowCascadeScales[Cascade] =
				glm::vec4(Source.TexelSize, Source.TexelSize / Source.DepthRange, 0.0f, 0.0f);
		}
	}
	if (ShadowMapCount > 0)
	{
		ViewConstants.CameraForward = glm::vec4(View.Rotation * ForwardDirection, ShadowDistance);
		ViewConstants.ShadowParameters = glm::vec4(1.0f / static_cast<float>(ClampedShadowMapSize), 0.0f, 0.0f, 0.0f);
	}
	const bool bHasSky = bIsLit && Environment != &Implementation->Environments.GetBlack();
	if (bHasSky)
	{
		const FSphericalHarmonics& Irradiance = Contents.SkyEnvironment->GetIrradiance();
		for (std::size_t Index = 0; Index < ViewConstants.SkyIrradiance.size(); ++Index)
		{
			ViewConstants.SkyIrradiance[Index] =
				glm::vec4(Irradiance.Coefficients[Index] * Contents.SkyIntensity, 0.0f);
		}
		ViewConstants.RelativeToEnvironment = glm::mat4_cast(glm::conjugate(Contents.SkyRotation));

		// The sky is read at the level of detail at which one pixel of the environment's picture covers about one
		// pixel of the screen, so that a large picture does not flicker on a small screen.
		const float HalfHeight = std::tan(glm::radians(View.VerticalFieldOfView) * 0.5f);
		const float ScreenPixelAngle = 2.0f * HalfHeight / static_cast<float>(TargetData.Height);
		const float PicturePixelAngle = std::numbers::pi_v<float> / static_cast<float>(Environment->PictureHeight);
		const float SkyLevel = std::max(std::log2(ScreenPixelAngle / PicturePixelAngle), 0.0f);
		const float LastReflectionLevel = static_cast<float>(FEnvironmentCache::ReflectionLevelCount - 1);
		ViewConstants.SkyParameters = glm::vec4(Contents.SkyIntensity, LastReflectionLevel, 0.0f, SkyLevel);

		// A place on the screen, from -1 to 1 each way, is this far to the side and up in front of the camera;
		// the camera's rotation turns that into a direction along the world's axes.
		const FMatrix4f CameraRotation = glm::mat4_cast(View.Rotation);
		ViewConstants.ClipToDirection = FMatrix4f(CameraRotation[0] * (HalfHeight * AspectRatio),
			CameraRotation[1] * HalfHeight,
			-CameraRotation[2],
			glm::vec4(0.0f));
	}
	if (bIsLit && TargetData.TonemapBindingLayout != Implementation->TonemapBindingLayout)
	{
		nvrhi::BindingSetHandle NewBindingSet =
			Device.createBindingSet(nvrhi::BindingSetDesc()
										.addItem(nvrhi::BindingSetItem::Texture_SRV(0, TargetData.SceneColorTexture))
										.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(float))),
				Implementation->TonemapBindingLayout);
		if (NewBindingSet == nullptr)
		{
			OutError = "the graphics card could not bind the lit scene for tone mapping";
			return false;
		}

		TargetData.TonemapBindingSet = std::move(NewBindingSet);
		TargetData.TonemapBindingLayout = Implementation->TonemapBindingLayout;
	}

	// Ambient occlusion reads this target's depth and normals and writes its occlusion textures; the lit pass
	// then reads the first of those, or a white texture if there is no ambient occlusion.
	const bool bOcclusionIsPrepared = !bHasOcclusion ||
		Implementation->Occlusion.PrepareTarget(TargetData.OcclusionBindings,
			TargetData.DepthTexture,
			TargetData.NormalTexture,
			TargetData.OcclusionTextures[0],
			TargetData.OcclusionTextures[1]);
	nvrhi::ITexture* const OcclusionSource =
		bHasOcclusion ? TargetData.OcclusionTextures[0].Get() : Implementation->Textures.GetWhiteTexture();
	const bool bLitBindingsAreCurrent = TargetData.LitBindingLayout == Implementation->TargetBindingLayout &&
		TargetData.LitBoundOcclusion == OcclusionSource;
	if (bOcclusionIsPrepared && bIsLit && !bLitBindingsAreCurrent)
	{
		nvrhi::BindingSetHandle NewBindingSet = Device.createBindingSet(
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, OcclusionSource))
				.addItem(nvrhi::BindingSetItem::Sampler(
					0, Implementation->Textures.GetSampler(ETextureWrap::ClampToEdge, ETextureWrap::ClampToEdge))),
			Implementation->TargetBindingLayout);
		if (NewBindingSet != nullptr)
		{
			TargetData.LitBindingSet = std::move(NewBindingSet);
			TargetData.LitBindingLayout = Implementation->TargetBindingLayout;
			TargetData.LitBoundOcclusion = OcclusionSource;
		}
	}
	const bool bLitBindingsExist = !bIsLit ||
		(TargetData.LitBindingLayout == Implementation->TargetBindingLayout &&
			TargetData.LitBoundOcclusion == OcclusionSource);
	if (!bOcclusionIsPrepared || !bLitBindingsExist)
	{
		OutError = "the graphics card could not bind the render target's ambient occlusion";
		return false;
	}

	if (bHasOutlines &&
		!Implementation->Outlines.PrepareTarget(TargetData.OutlineBindings, TargetData.OutlineMaskTexture))
	{
		OutError = "the graphics card could not bind the render target's mask for outlines";
		return false;
	}

	FAmbientOcclusion::FConstants OcclusionConstants;
	{
		const float HalfHeight = std::tan(glm::radians(View.VerticalFieldOfView) * 0.5f);
		const float PixelsPerMetre = static_cast<float>(TargetData.Height) / (2.0f * HalfHeight);
		OcclusionConstants.RelativeToView = View.GetViewMatrix();
		OcclusionConstants.Projection = glm::vec4(HalfHeight * AspectRatio, HalfHeight, View.NearPlane, PixelsPerMetre);
		OcclusionConstants.Settings = glm::vec4(AmbientOcclusionRadius,
			AmbientOcclusionIntensity,
			static_cast<float>(TargetData.Width),
			static_cast<float>(TargetData.Height));
	}

	if (Contents.IgnoredLightCount > 0 && !Implementation->bWarnedAboutLightLimit)
	{
		Implementation->bWarnedAboutLightLimit = true;
		WW_LOG(LogRendering,
			Warning,
			"Scene '{}' has more lights than one picture can be lit by ({} directional and {} point lights); {} "
			"are ignored. This is reported once per renderer",
			Scene.GetName(),
			MaxDirectionalLights,
			MaxPointLights,
			Contents.IgnoredLightCount);
	}

	nvrhi::ICommandList& CommandList = *Implementation->Context->GetImmediateCommandList();
	CommandList.open();

	for (FMeshUpload& Upload : Uploads)
	{
		const std::vector<FStaticMeshVertex>& Vertices = Upload.Mesh->GetVertices();
		const std::vector<uint32>& Indices = Upload.Mesh->GetIndices();
		CommandList.writeBuffer(
			Upload.Buffers.VertexBuffer, Vertices.data(), Vertices.size() * sizeof(FStaticMeshVertex));
		CommandList.writeBuffer(Upload.Buffers.IndexBuffer, Indices.data(), Indices.size() * sizeof(uint32));
		Implementation->MeshBuffers.insert_or_assign(Upload.Mesh, std::move(Upload.Buffers));
	}

	// Every mesh of the picture has its copy on the graphics card by now, which the edges are kept with.
	for (FEdgeUpload& Upload : EdgeUploads)
	{
		CommandList.writeBuffer(Upload.Buffer, Upload.Indices.data(), Upload.Indices.size() * sizeof(uint32));
		FStaticMeshBuffers& Buffers = Implementation->MeshBuffers.at(Upload.Mesh);
		Buffers.EdgeIndexBuffer = std::move(Upload.Buffer);
		Buffers.EdgeIndexCount = static_cast<uint32>(Upload.Indices.size());
	}

	const int32 UploadedTextureCount = Implementation->Textures.WritePending(CommandList);
	const int32 UploadedEnvironmentCount = Implementation->Environments.ProcessPending(CommandList);

	if (DrawCount > 0)
	{
		CommandList.writeBuffer(
			Implementation->DrawBuffer, Contents.DrawData.data(), Contents.DrawData.size() * sizeof(FDrawData));
	}
	if (bReadsLights)
	{
		CommandList.writeBuffer(Implementation->ViewBuffer, &ViewConstants, sizeof(FViewConstants));
	}

	// The shadow maps: every mesh that casts a shadow, drawn from each light's point of view, once per cascade.
	for (int32 Layer = 0; Layer < ShadowMapCount; ++Layer)
	{
		const nvrhi::TextureSubresourceSet LayerOnly(0, 1, static_cast<nvrhi::ArraySlice>(Layer), 1);
		const bool bClearShadowDepth = true;
		const bool bClearShadowStencil = false;
		CommandList.clearDepthStencilTexture(Implementation->Shadows.GetTexture(),
			LayerOnly,
			bClearShadowDepth,
			FShadowMaps::FarthestDepth,
			bClearShadowStencil,
			0);

		const float MapSize = static_cast<float>(Implementation->Shadows.GetMapSize());
		nvrhi::GraphicsState State;
		State.pipeline = Implementation->Shadows.GetPipeline();
		State.framebuffer = Implementation->Shadows.GetLayerTarget(Layer);
		State.viewport.addViewportAndScissorRect(nvrhi::Viewport(MapSize, MapSize));
		State.bindings.push_back(Implementation->Shadows.GetPassBindings());
		State.vertexBuffers.resize(1);

		FShadowMaps::FPassConstants PassConstants;
		PassConstants.MatrixIndex = Layer;
		for (int32 DrawIndex = 0; DrawIndex < DrawCount; ++DrawIndex)
		{
			if (!Contents.CastsShadows[static_cast<std::size_t>(DrawIndex)])
			{
				continue;
			}

			const FStaticMeshBuffers& Buffers =
				Implementation->MeshBuffers.at(Contents.Meshes[static_cast<std::size_t>(DrawIndex)]);
			State.vertexBuffers[0] =
				nvrhi::VertexBufferBinding().setBuffer(Buffers.VertexBuffer).setSlot(0).setOffset(0);
			State.indexBuffer = nvrhi::IndexBufferBinding()
									.setBuffer(Buffers.IndexBuffer)
									.setFormat(nvrhi::Format::R32_UINT)
									.setOffset(0);
			CommandList.setGraphicsState(State);
			// Setting the state forgets the constants, so they are given again for every mesh.
			CommandList.setPushConstants(&PassConstants, sizeof(FShadowMaps::FPassConstants));
			CommandList.drawIndexed(nvrhi::DrawArguments()
										.setVertexCount(Buffers.IndexCount)
										.setStartInstanceLocation(static_cast<uint32>(DrawIndex)));
		}
	}

	const nvrhi::Viewport Viewport(static_cast<float>(TargetData.Width), static_cast<float>(TargetData.Height));
	const bool bClearDepth = true;
	const bool bClearStencil = false;
	CommandList.clearDepthStencilTexture(
		TargetData.DepthTexture, nvrhi::AllSubresources, bClearDepth, FarthestDepth, bClearStencil, 0);

	// Draws every mesh of the picture in one way, each with the pipeline for meshes as they are made or the one
	// for mirrored meshes. MaterialBindings is false for pipelines that do not read materials, and TargetBindings
	// null for ones that read nothing of the render target. Pipelines that draw edges are given the corners of the
	// edges of the triangles in place of those of the triangles.
	const auto DrawMeshes = [&](const FMeshPipelines& Pipelines,
								nvrhi::IFramebuffer* Framebuffer,
								bool bMaterialBindings,
								nvrhi::IBindingSet* TargetBindings,
								EMeshPrimitives Primitives)
	{
		const bool bDrawsEdges = Primitives == EMeshPrimitives::Edges;
		nvrhi::GraphicsState State;
		State.framebuffer = Framebuffer;
		State.viewport.addViewportAndScissorRect(Viewport);
		State.bindings.push_back(Implementation->SceneBindingSet);
		if (bMaterialBindings)
		{
			State.bindings.push_back(nullptr);
		}
		if (TargetBindings != nullptr)
		{
			State.bindings.push_back(TargetBindings);
		}
		State.vertexBuffers.resize(1);

		for (int32 DrawIndex = 0; DrawIndex < DrawCount; ++DrawIndex)
		{
			const FStaticMeshBuffers& Buffers =
				Implementation->MeshBuffers.at(Contents.Meshes[static_cast<std::size_t>(DrawIndex)]);
			State.vertexBuffers[0] =
				nvrhi::VertexBufferBinding().setBuffer(Buffers.VertexBuffer).setSlot(0).setOffset(0);
			State.indexBuffer = nvrhi::IndexBufferBinding()
									.setBuffer(bDrawsEdges ? Buffers.EdgeIndexBuffer : Buffers.IndexBuffer)
									.setFormat(nvrhi::Format::R32_UINT)
									.setOffset(0);
			if (bMaterialBindings)
			{
				State.bindings[1] = MaterialBindingSets[static_cast<std::size_t>(DrawIndex)];
			}
			const bool bIsMirrored = Contents.IsMirrored[static_cast<std::size_t>(DrawIndex)];
			State.pipeline = bIsMirrored ? Pipelines.Mirrored : Pipelines.AsMade;
			CommandList.setGraphicsState(State);

			// The instance number is how the shaders find this mesh's FDrawData.
			CommandList.drawIndexed(nvrhi::DrawArguments()
										.setVertexCount(bDrawsEdges ? Buffers.EdgeIndexCount : Buffers.IndexCount)
										.setStartInstanceLocation(static_cast<uint32>(DrawIndex)));
		}
	};

	if (bHasOcclusion)
	{
		// Ambient occlusion is worked out from the depth of the picture and the way its surfaces face, so those
		// are drawn first, by themselves. The lit pass afterwards draws the same surfaces at the same depths.
		const nvrhi::Color NoSurface(0.5f, 0.5f, 1.0f, 1.0f);
		CommandList.clearTextureFloat(TargetData.NormalTexture, nvrhi::AllSubresources, NoSurface);
		const bool bPrepassReadsMaterials = false;
		DrawMeshes(Implementation->PrepassPipelines,
			TargetData.PrepassFramebuffer,
			bPrepassReadsMaterials,
			nullptr,
			EMeshPrimitives::Triangles);
		Implementation->Occlusion.Draw(CommandList,
			TargetData.OcclusionBindings,
			TargetData.OcclusionFramebuffers[0],
			TargetData.OcclusionFramebuffers[1],
			OcclusionConstants);
	}

	if (bShowsOcclusion)
	{
		if (bHasOcclusion)
		{
			Implementation->Occlusion.Show(
				CommandList, TargetData.OcclusionBindings, TargetData.OutputFramebuffer, OcclusionConstants);
		}
		else
		{
			// Switched off, ambient occlusion hides nothing anywhere.
			const nvrhi::Color Unoccluded(1.0f, 1.0f, 1.0f, 1.0f);
			CommandList.clearTextureFloat(TargetData.Texture, nvrhi::AllSubresources, Unoccluded);
		}
	}
	else
	{
		// A lit scene is drawn into the high dynamic range buffer; an unlit one straight onto the surface.
		const float MaxBackground = bIsLit ? MaxSceneLight : 1.0f;
		const nvrhi::Color ClearColor(std::clamp(BackgroundColor.R, 0.0f, MaxBackground),
			std::clamp(BackgroundColor.G, 0.0f, MaxBackground),
			std::clamp(BackgroundColor.B, 0.0f, MaxBackground),
			std::clamp(BackgroundColor.A, 0.0f, 1.0f));
		CommandList.clearTextureFloat(
			bIsLit ? TargetData.SceneColorTexture : TargetData.Texture, nvrhi::AllSubresources, ClearColor);

		const bool bReadsMaterials = true;
		if (bIsLit)
		{
			DrawMeshes(Implementation->LitPipelines,
				TargetData.SceneFramebuffer,
				bReadsMaterials,
				TargetData.LitBindingSet,
				EMeshPrimitives::Triangles);
		}
		else if (bIsWireframe)
		{
			// The edges have no back: one pipeline draws them for meshes as they are made and for mirrored ones.
			FMeshPipelines EdgePipelines;
			EdgePipelines.AsMade = Implementation->WireframePipeline;
			EdgePipelines.Mirrored = Implementation->WireframePipeline;
			DrawMeshes(EdgePipelines, TargetData.Framebuffer, bReadsMaterials, nullptr, EMeshPrimitives::Edges);
		}
		else if (bShowsCascades)
		{
			const bool bCascadesReadMaterials = false;
			DrawMeshes(Implementation->CascadePipelines,
				TargetData.Framebuffer,
				bCascadesReadMaterials,
				nullptr,
				EMeshPrimitives::Triangles);
		}
		else
		{
			DrawMeshes(Implementation->UnlitPipelines,
				TargetData.Framebuffer,
				bReadsMaterials,
				nullptr,
				EMeshPrimitives::Triangles);
		}
	}

	if (bHasSky)
	{
		// The sky is drawn last, at the farthest depth, so that it shows only where no surface is.
		nvrhi::GraphicsState State;
		State.pipeline = Implementation->SkyPipeline;
		State.framebuffer = TargetData.SceneFramebuffer;
		State.viewport.addViewportAndScissorRect(Viewport);
		State.bindings.push_back(Implementation->SceneBindingSet);
		CommandList.setGraphicsState(State);

		const uint32 FullScreenTriangleVertexCount = 3;
		CommandList.draw(nvrhi::DrawArguments().setVertexCount(FullScreenTriangleVertexCount));
	}

	if (bIsLit)
	{
		nvrhi::GraphicsState State;
		State.pipeline = Implementation->TonemapPipeline;
		State.framebuffer = TargetData.OutputFramebuffer;
		State.viewport.addViewportAndScissorRect(Viewport);
		State.bindings.push_back(TargetData.TonemapBindingSet);
		CommandList.setGraphicsState(State);
		CommandList.setPushConstants(&View.Exposure, sizeof(float));

		const uint32 FullScreenTriangleVertexCount = 3;
		CommandList.draw(nvrhi::DrawArguments().setVertexCount(FullScreenTriangleVertexCount));
	}

	if (bHasOutlines)
	{
		// The meshes that get a line around them are marked in the mask, and the line is then drawn onto the
		// finished picture, around what is marked.
		const nvrhi::Color Unmarked(0.0f, 0.0f, 0.0f, 0.0f);
		CommandList.clearTextureFloat(TargetData.OutlineMaskTexture, nvrhi::AllSubresources, Unmarked);

		nvrhi::GraphicsState State;
		State.pipeline = Implementation->Outlines.GetMaskPipeline();
		State.framebuffer = TargetData.OutlineMaskFramebuffer;
		State.viewport.addViewportAndScissorRect(Viewport);
		State.bindings.push_back(Implementation->SceneBindingSet);
		State.vertexBuffers.resize(1);
		for (int32 DrawIndex = 0; DrawIndex < DrawCount; ++DrawIndex)
		{
			if (!Contents.IsOutlined[static_cast<std::size_t>(DrawIndex)])
			{
				continue;
			}

			const FStaticMeshBuffers& Buffers =
				Implementation->MeshBuffers.at(Contents.Meshes[static_cast<std::size_t>(DrawIndex)]);
			State.vertexBuffers[0] =
				nvrhi::VertexBufferBinding().setBuffer(Buffers.VertexBuffer).setSlot(0).setOffset(0);
			State.indexBuffer = nvrhi::IndexBufferBinding()
									.setBuffer(Buffers.IndexBuffer)
									.setFormat(nvrhi::Format::R32_UINT)
									.setOffset(0);
			CommandList.setGraphicsState(State);
			CommandList.drawIndexed(nvrhi::DrawArguments()
										.setVertexCount(Buffers.IndexCount)
										.setStartInstanceLocation(static_cast<uint32>(DrawIndex)));
		}

		FOutlines::FConstants OutlineConstants;
		OutlineConstants.Color = glm::vec4(std::clamp(OutlineColor.R, 0.0f, 1.0f),
			std::clamp(OutlineColor.G, 0.0f, 1.0f),
			std::clamp(OutlineColor.B, 0.0f, 1.0f),
			std::clamp(OutlineColor.A, 0.0f, 1.0f));
		OutlineConstants.Settings = glm::vec4(OutlineLineWidth, 0.0f, 0.0f, 0.0f);
		Implementation->Outlines.Draw(
			CommandList, TargetData.OutlineBindings, TargetData.OutputFramebuffer, Viewport, OutlineConstants);
	}

	CommandList.close();
	Device.executeCommandList(&CommandList);
	Device.runGarbageCollection();

	Implementation->Statistics.DrawnMeshCount = DrawCount;
	Implementation->Statistics.UploadedMeshCount = static_cast<int32>(Uploads.size());
	Implementation->Statistics.UploadedEdgeListCount = static_cast<int32>(EdgeUploads.size());
	Implementation->Statistics.CachedMeshCount = static_cast<int32>(Implementation->MeshBuffers.size());
	Implementation->Statistics.UploadedTextureCount = UploadedTextureCount;
	Implementation->Statistics.CachedTextureCount = Implementation->Textures.GetCount();
	Implementation->Statistics.UploadedEnvironmentCount = UploadedEnvironmentCount;
	Implementation->Statistics.CachedEnvironmentCount = Implementation->Environments.GetCount();
	Implementation->Statistics.SkyLightCount = bHasSky ? 1 : 0;
	Implementation->Statistics.ShadowMapCount = ShadowMapCount;
	Implementation->Statistics.AmbientOcclusionPassCount = bHasOcclusion ? 1 : 0;
	// Only a lit picture is lit by the lights: one of the shadow cascades reads the directional ones for the shadow
	// maps of one of them.
	Implementation->Statistics.DirectionalLightCount = bIsLit ? Contents.ViewConstants.LightCounts.x : 0;
	Implementation->Statistics.PointLightCount = Contents.ViewConstants.LightCounts.y;
	Implementation->Statistics.OutlinedMeshCount = bHasOutlines ? Contents.OutlinedMeshCount : 0;
	return true;
}

const FSceneRenderStatistics& FSceneRenderer::GetStatistics() const
{
	return Implementation->Statistics;
}

nvrhi::IBindingSet* FSceneRenderer::FImplementation::FindOrCreateMaterialBindings(WMaterial* Material)
{
	// In the order of EMaterialTextureSlot.
	std::array<WTexture*, MaterialTextureSlotCount> Sources{};
	if (Material != nullptr)
	{
		Sources = {Material->BaseColorTexture.Get(),
			Material->MetallicRoughnessTexture.Get(),
			Material->NormalTexture.Get(),
			Material->EmissiveTexture.Get(),
			Material->OcclusionTexture.Get()};
	}

	std::array<nvrhi::ITexture*, MaterialTextureSlotCount> SlotTextures{};
	std::array<nvrhi::ISampler*, MaterialTextureSlotCount> SlotSamplers{};
	for (std::size_t Slot = 0; Slot < MaterialTextureSlotCount; ++Slot)
	{
		SlotTextures[Slot] = Textures.FindOrCreate(Sources[Slot]);
		if (SlotTextures[Slot] == nullptr)
		{
			return nullptr;
		}

		// The white texture stands in for a missing one, and how a single pixel wraps does not matter.
		const bool bHasOwnTexture = SlotTextures[Slot] != Textures.GetWhiteTexture();
		SlotSamplers[Slot] = bHasOwnTexture ? Textures.GetSampler(Sources[Slot]->WrapU, Sources[Slot]->WrapV)
											: Textures.GetSampler(ETextureWrap::Repeat, ETextureWrap::Repeat);
	}

	const auto Existing = Materials.find(Material);
	const bool bIsCurrent = Existing != Materials.end() && Existing->second.Textures == SlotTextures &&
		Existing->second.Samplers == SlotSamplers;
	if (bIsCurrent)
	{
		return Existing->second.BindingSet;
	}

	nvrhi::BindingSetDesc Description;
	for (uint32 Slot = 0; Slot < MaterialTextureSlotCount; ++Slot)
	{
		Description.addItem(nvrhi::BindingSetItem::Texture_SRV(Slot, SlotTextures[Slot]));
		Description.addItem(nvrhi::BindingSetItem::Sampler(Slot, SlotSamplers[Slot]));
	}

	FMaterialBindings Bindings;
	Bindings.Material = Material;
	Bindings.Textures = SlotTextures;
	Bindings.Samplers = SlotSamplers;
	Bindings.BindingSet = Context->GetDevice()->createBindingSet(Description, MaterialBindingLayout);
	if (Bindings.BindingSet == nullptr)
	{
		return nullptr;
	}

	nvrhi::IBindingSet* const BindingSet = Bindings.BindingSet;
	Materials.insert_or_assign(Material, std::move(Bindings));
	return BindingSet;
}
