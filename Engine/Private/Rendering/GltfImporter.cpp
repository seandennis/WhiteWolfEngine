#include "Rendering/GltfImporter.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Core/Base64.h"
#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Math/LinearColor.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/DirectionalLightComponent.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/Material.h"
#include "Rendering/PointLightComponent.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/StaticMeshVertex.h"
#include "Rendering/Texture.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <cgltf.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
	/** The extensions that a file may require and still be imported. */
	constexpr std::string_view SupportedExtensions[] = {"KHR_lights_punctual", "KHR_materials_emissive_strength"};

	/** Frees what cgltf allocated for a file. */
	struct FGltfDataDeleter
	{
		void operator()(cgltf_data* Data) const
		{
			cgltf_free(Data);
		}
	};

	/**
	 * Keeps the content of the files that cgltf asks for, such as the .bin file beside a .gltf file, for as long
	 * as an import runs. cgltf is given pointers into it.
	 */
	struct FGltfFileStore
	{
		std::vector<std::unique_ptr<std::string>> Files;

		/** Why the last file could not be read. */
		std::string LastError;
	};

	/** Reads a file for cgltf through the engine's file functions, which handle paths that are not ASCII. */
	cgltf_result ReadFileForGltf(const cgltf_memory_options* /*MemoryOptions*/,
		const cgltf_file_options* FileOptions,
		const char* Path,
		cgltf_size* Size,
		void** Data)
	{
		FGltfFileStore& Store = *static_cast<FGltfFileStore*>(FileOptions->user_data);

		// The addresses of buffers name files: ParseGltfFile has refused one that does not.
		std::unique_ptr<std::string> Content = std::make_unique<std::string>();
		if (!FFileHelper::LoadFileToString(FFileHelper::PathFromUtf8(Path), *Content, Store.LastError))
		{
			return cgltf_result_file_not_found;
		}

		// A buffer says how long it is; a file that is shorter would be read beyond its end.
		const cgltf_size ExpectedSize = *Size;
		if (Content->size() < ExpectedSize)
		{
			Store.LastError = std::format(
				"'{}' is {} bytes long, but the glTF file says it holds {} bytes", Path, Content->size(), ExpectedSize);
			return cgltf_result_data_too_short;
		}

		*Size = Content->size();
		*Data = Content->data();
		Store.Files.push_back(std::move(Content));
		return cgltf_result_success;
	}

	void ReleaseFileForGltf(
		const cgltf_memory_options* /*MemoryOptions*/, const cgltf_file_options* /*FileOptions*/, void* /*Data*/)
	{
		// The file store releases everything together, when the import is over.
	}

	/**
	 * Returns the name of the file that an address of a glTF file gives, relative to the glTF file's directory, with
	 * its escapes such as %20 read. The name need not be UTF-8: an escape can stand for any byte.
	 */
	std::string DecodeFileAddress(std::string_view Address)
	{
		std::string FileName(Address);
		FileName.resize(cgltf_decode_uri(FileName.data()));
		return FileName;
	}

	/**
	 * Returns why the name of a file that an address gives can name no file, or nothing if it can: a name that is not
	 * UTF-8, as %FF and an escape of JSON that is no character make it, and one that holds U+0000, as %00 does, at
	 * which the system would end the name. Either would name another file, which may be there.
	 *
	 * @return The name as it can be shown, between quotes, and what is wrong with it.
	 */
	std::optional<std::string> FindWhyNoFileIsNamed(std::string_view FileName)
	{
		if (!FUtf8::IsValid(FileName))
		{
			return std::format("\"{}\", is not UTF-8", FUtf8::MakeValidName(FileName));
		}
		if (FileName.find('\0') != std::string_view::npos)
		{
			return std::format("\"{}\", holds U+0000, which no name of a file can", FUtf8::MakeValidName(FileName));
		}
		return std::nullopt;
	}

	/** Returns the character that a JSON escape of one letter stands for: a new line for n, and so on. */
	char DecodeShortEscape(char Escape)
	{
		switch (Escape)
		{
			case 'b':
				return '\b';
			case 'f':
				return '\f';
			case 'n':
				return '\n';
			case 'r':
				return '\r';
			case 't':
				return '\t';
			default:
				// A quote, a backslash and a slash stand for themselves. JSON has no other escape, which cgltf refuses.
				return Escape;
		}
	}

	/**
	 * Reads the four hexadecimal digits of a \u escape at a place in text, and moves the place past them.
	 *
	 * @return Their value, or nothing, with the place left where it was, where there are not four.
	 */
	std::optional<char32_t> ReadHexQuad(std::string_view Text, std::size_t& Index)
	{
		constexpr std::size_t DigitCount = 4;
		if (Text.size() - Index < DigitCount)
		{
			return std::nullopt;
		}
		uint32 Value = 0;
		const char* const First = Text.data() + Index;
		const std::from_chars_result Result = std::from_chars(First, First + DigitCount, Value, 16);
		if (Result.ec != std::errc() || Result.ptr != First + DigitCount)
		{
			return std::nullopt;
		}
		Index += DigitCount;
		return static_cast<char32_t>(Value);
	}

	/** A byte that no UTF-8 text has, as the escape %FF gives. */
	constexpr char ByteThatIsNotUtf8 = '\xFF';

	/** What stands in for the escape of what is no character in a string of a glTF file. */
	enum class EUnreadableEscape
	{
		/** The replacement character, U+FFFD: for a name, which is only shown. */
		ReplacementCharacter,

		/**
		 * A byte that is not UTF-8, as the escape %FF gives: for the address of a file, which is then refused, as one
		 * whose name is not UTF-8 is. A file of the name mended with the replacement character may be there.
		 */
		ByteThatIsNotUtf8,
	};

	/**
	 * Reads the escapes of a string of a glTF file in place. cgltf leaves the strings of the file's JSON text as they
	 * are written there: a quote as \", a slash as \/, a letter such as ü as a \u escape. A surrogate pair, written as
	 * two \u escapes, is one character. Half of a pair without the other half, which is no character, and U+0000,
	 * which would end the string where cgltf keeps it, become what Unreadable says. Bytes that are not UTF-8 are left
	 * as they are, for whoever uses the string to mend or refuse. What the escapes stand for is never longer than they
	 * are, so it fits where they were.
	 */
	void DecodeJsonEscapes(char* Text, EUnreadableEscape Unreadable)
	{
		if (Text == nullptr)
		{
			return;
		}
		const std::string_view Escaped(Text);
		std::string Decoded;
		Decoded.reserve(Escaped.size());
		for (std::size_t Index = 0; Index < Escaped.size();)
		{
			const char Character = Escaped[Index];
			++Index;
			if (Character != '\\' || Index == Escaped.size())
			{
				Decoded.push_back(Character);
				continue;
			}
			const char Escape = Escaped[Index];
			++Index;
			const std::optional<char32_t> Unit = Escape == 'u' ? ReadHexQuad(Escaped, Index) : std::nullopt;
			if (!Unit.has_value())
			{
				Decoded.push_back(DecodeShortEscape(Escape));
				continue;
			}

			// A high half of a pair followed by the escape of a low half is one character.
			char32_t Value = *Unit;
			const bool bIsHighHalf = Value >= 0xD800 && Value <= 0xDBFF;
			if (bIsHighHalf && Escaped.substr(Index).starts_with("\\u"))
			{
				std::size_t AfterLowHalf = Index + 2;
				const std::optional<char32_t> LowHalf = ReadHexQuad(Escaped, AfterLowHalf);
				if (LowHalf.has_value() && *LowHalf >= 0xDC00 && *LowHalf <= 0xDFFF)
				{
					Value = static_cast<char32_t>(0x10000 + ((Value - 0xD800) << 10) + (*LowHalf - 0xDC00));
					Index = AfterLowHalf;
				}
			}
			const bool bIsText = Value != U'\0' && FUtf8::IsCharacter(Value);
			if (bIsText)
			{
				FUtf8::AppendCharacter(Decoded, Value);
			}
			else if (Unreadable == EUnreadableEscape::ReplacementCharacter)
			{
				FUtf8::AppendCharacter(Decoded, FUtf8::ReplacementCharacter);
			}
			else
			{
				Decoded.push_back(ByteThatIsNotUtf8);
			}
		}

		WW_CHECKF(Decoded.size() <= Escaped.size(), "the escapes of \"{}\" stand for more than they are", Escaped);
		std::ranges::copy(Decoded, Text);
		Text[Decoded.size()] = '\0';
	}

	std::string_view DescribeResult(cgltf_result Result)
	{
		switch (Result)
		{
			case cgltf_result_data_too_short:
				return "the file ends before its data does";
			case cgltf_result_unknown_format:
				return "the file is neither a .gltf nor a .glb file";
			case cgltf_result_invalid_json:
				return "the file's JSON text is not valid";
			case cgltf_result_invalid_gltf:
				return "the file's content is not valid glTF";
			case cgltf_result_file_not_found:
				return "a file it refers to cannot be read";
			case cgltf_result_io_error:
				return "a file it refers to cannot be read";
			case cgltf_result_out_of_memory:
				return "there is not enough memory to read it";
			case cgltf_result_legacy_gltf:
				return "the file is glTF 1.0, and only glTF 2.0 is supported";
			default:
				return "the file could not be read";
		}
	}

	/** Reads every element of an accessor as Components floats each. False if the accessor is of another shape. */
	bool ReadFloats(
		const cgltf_accessor& Accessor, cgltf_type Type, std::size_t Components, std::vector<float>& OutValues)
	{
		if (Accessor.type != Type)
		{
			return false;
		}

		OutValues.assign(Accessor.count * Components, 0.0f);
		if (OutValues.empty())
		{
			return true;
		}

		return cgltf_accessor_unpack_floats(&Accessor, OutValues.data(), OutValues.size()) == OutValues.size();
	}

	ETextureWrap ToTextureWrap(cgltf_wrap_mode Mode)
	{
		switch (Mode)
		{
			case cgltf_wrap_mode_clamp_to_edge:
				return ETextureWrap::ClampToEdge;
			case cgltf_wrap_mode_mirrored_repeat:
				return ETextureWrap::MirroredRepeat;
			case cgltf_wrap_mode_repeat:
			default:
				return ETextureWrap::Repeat;
		}
	}

	/**
	 * Splits a node's matrix into a location, rotation and scale. A matrix with shear, which a transform cannot
	 * represent, comes out as the nearest transform without it.
	 */
	FTransform DecomposeMatrix(const cgltf_float* Matrix)
	{
		// The 16 numbers are the matrix column by column.
		FVector3f AxisX(Matrix[0], Matrix[1], Matrix[2]);
		FVector3f AxisY(Matrix[4], Matrix[5], Matrix[6]);
		FVector3f AxisZ(Matrix[8], Matrix[9], Matrix[10]);

		FVector3f Scale(glm::length(AxisX), glm::length(AxisY), glm::length(AxisZ));
		// A mirroring matrix turns the axes inside out; one negative scale puts them right again.
		if (glm::determinant(glm::mat3(AxisX, AxisY, AxisZ)) < 0.0f)
		{
			Scale.x = -Scale.x;
		}

		const bool bHasRotation = Scale.x != 0.0f && Scale.y != 0.0f && Scale.z != 0.0f;

		FTransform Transform;
		Transform.Location = FVector(Matrix[12], Matrix[13], Matrix[14]);
		Transform.Scale = Scale;
		if (bHasRotation)
		{
			Transform.Rotation =
				glm::normalize(glm::quat_cast(glm::mat3(AxisX / Scale.x, AxisY / Scale.y, AxisZ / Scale.z)));
		}
		return Transform;
	}

	/** One import in progress: the parsed file, what has been created from it so far, and the warnings. */
	class FGltfImport
	{
	public:
		/**
		 * @param InPackage The package of the file, if it is a file of the content directory: its meshes and
		 * materials are then taken from the package instead of being created. Null to create them.
		 */
		FGltfImport(const cgltf_data& InData,
			std::filesystem::path InPath,
			std::vector<std::string>* InWarnings,
			const WAssetPackage* InPackage)
			: Data(InData)
			, Path(std::move(InPath))
			, Warnings(InWarnings)
			, Package(InPackage)
		{
		}

		/** Creates every mesh, material and texture of the file, and returns each with its key in the file's package.
		 */
		std::vector<std::pair<std::string, WAsset*>> CreateAllAssets()
		{
			std::vector<std::pair<std::string, WAsset*>> Assets;
			for (cgltf_size Index = 0; Index < Data.materials_count; ++Index)
			{
				// A material is always created; at worst it is without a texture that could not be read.
				Assets.emplace_back(GetMaterialKey(Data.materials[Index]), GetMaterial(&Data.materials[Index]));
			}

			// The textures are the ones the materials use, each once for every way it is used.
			for (const std::pair<const FTextureKey, WTexture*>& Entry : Textures)
			{
				if (Entry.second != nullptr)
				{
					const std::string_view ColorSpaceName =
						Entry.first.second == ETextureColorSpace::Srgb ? "Srgb" : "Linear";
					Assets.emplace_back(
						std::format("Textures/{}/{}", cgltf_texture_index(&Data, Entry.first.first), ColorSpaceName),
						Entry.second);
				}
			}

			for (cgltf_size MeshIndex = 0; MeshIndex < Data.meshes_count; ++MeshIndex)
			{
				const cgltf_mesh& Mesh = Data.meshes[MeshIndex];
				for (cgltf_size PartIndex = 0; PartIndex < Mesh.primitives_count; ++PartIndex)
				{
					const cgltf_primitive& Primitive = Mesh.primitives[PartIndex];
					if (WStaticMesh* const StaticMesh = GetMesh(Mesh, Primitive))
					{
						Assets.emplace_back(GetMeshKey(Mesh, Primitive), StaticMesh);
					}
				}
			}
			return Assets;
		}

		/** Creates the entities of the file's scene below a new entity named after the file, and returns that. */
		WEntity* CreateEntities(WScene& Scene)
		{
			WarnAboutWhatIsLeftOut();

			WEntity* const Root = Scene.CreateEntity(FFileHelper::PathToUtf8(Path.stem()));
			WW_CHECK(Root != nullptr);

			/** A node that is still to be turned into an entity, with the entity of its parent. */
			struct FPendingNode
			{
				const cgltf_node* Node = nullptr;
				WEntity* Parent = nullptr;
			};

			// Pushed in reverse, so that entities are created in the order of the file.
			std::vector<FPendingNode> Pending;
			const std::span<cgltf_node* const> RootNodes = GetRootNodes();
			for (std::size_t Index = RootNodes.size(); Index > 0; --Index)
			{
				Pending.push_back({RootNodes[Index - 1], Root});
			}

			while (!Pending.empty())
			{
				const FPendingNode Current = Pending.back();
				Pending.pop_back();

				WEntity* const Entity = CreateEntity(Scene, *Current.Node, Current.Parent);
				for (std::size_t Index = Current.Node->children_count; Index > 0; --Index)
				{
					Pending.push_back({Current.Node->children[Index - 1], Entity});
				}
			}

			return Root;
		}

	private:
		void Warn(const std::string& Message)
		{
			WW_LOG(LogRendering, Warning, "Importing '{}': {}", FFileHelper::PathToUtf8(Path), Message);
			if (Warnings != nullptr)
			{
				Warnings->push_back(Message);
			}
		}

		/** Says once, for the whole file, which kinds of content are not imported. */
		void WarnAboutWhatIsLeftOut()
		{
			if (Data.animations_count > 0)
			{
				Warn(std::format("the file's {} animations are not imported", Data.animations_count));
			}
			if (Data.skins_count > 0)
			{
				Warn(std::format(
					"the file's {} skins are not imported; skinned meshes stay in their rest pose", Data.skins_count));
			}
			if (Data.cameras_count > 0)
			{
				Warn(std::format("the file's {} cameras are not imported", Data.cameras_count));
			}
		}

		/** The nodes at the top of the scene the file shows by default, or of its first scene. */
		std::span<cgltf_node* const> GetRootNodes() const
		{
			const cgltf_scene* const Scene =
				Data.scene != nullptr ? Data.scene : (Data.scenes_count > 0 ? &Data.scenes[0] : nullptr);
			if (Scene == nullptr)
			{
				return {};
			}
			return std::span<cgltf_node* const>(Scene->nodes, Scene->nodes_count);
		}

		/**
		 * Returns the name of a node, which its entity is given. cgltf does not check that the names of a file are
		 * UTF-8, as every name of the engine is: bytes that are not become the replacement character.
		 */
		std::string DescribeNode(const cgltf_node& Node) const
		{
			return Node.name != nullptr ? FUtf8::MakeValid(Node.name)
										: std::format("Node{}", cgltf_node_index(&Data, &Node));
		}

		WEntity* CreateEntity(WScene& Scene, const cgltf_node& Node, WEntity* Parent)
		{
			WEntity* const Entity = Scene.CreateEntity(DescribeNode(Node), Parent);
			WW_CHECK(Entity != nullptr);

			FTransform Transform;
			if (Node.has_matrix != 0)
			{
				Transform = DecomposeMatrix(Node.matrix);
			}
			else
			{
				// A glTF rotation is stored x, y, z, w.
				Transform.Location = FVector(Node.translation[0], Node.translation[1], Node.translation[2]);
				Transform.Rotation =
					glm::normalize(FQuat(Node.rotation[3], Node.rotation[0], Node.rotation[1], Node.rotation[2]));
				Transform.Scale = FVector3f(Node.scale[0], Node.scale[1], Node.scale[2]);
			}
			Entity->SetRelativeTransform(Transform);

			if (Node.mesh != nullptr)
			{
				AddMeshComponents(*Entity, *Node.mesh);
			}
			if (Node.light != nullptr)
			{
				AddLightComponent(*Entity, *Node.light);
			}
			return Entity;
		}

		/** Adds one mesh component for each part of a glTF mesh, which has one material per part. */
		void AddMeshComponents(WEntity& Entity, const cgltf_mesh& Mesh)
		{
			for (cgltf_size Index = 0; Index < Mesh.primitives_count; ++Index)
			{
				const cgltf_primitive& Primitive = Mesh.primitives[Index];
				WStaticMesh* const StaticMesh = GetMesh(Mesh, Primitive);
				if (StaticMesh == nullptr)
				{
					continue;
				}

				WStaticMeshComponent* const Component = Entity.AddComponent<WStaticMeshComponent>();
				WW_CHECK(Component != nullptr);
				Component->Mesh = StaticMesh;
				Component->Material = GetMaterial(Primitive.material);
			}
		}

		void AddLightComponent(WEntity& Entity, const cgltf_light& Light)
		{
			const FLinearColor Color(Light.color[0], Light.color[1], Light.color[2]);
			if (Light.type == cgltf_light_type_directional)
			{
				WDirectionalLightComponent* const Component = Entity.AddComponent<WDirectionalLightComponent>();
				WW_CHECK(Component != nullptr);
				Component->Color = Color;
				Component->Intensity = Light.intensity;
			}
			else if (Light.type == cgltf_light_type_point)
			{
				WPointLightComponent* const Component = Entity.AddComponent<WPointLightComponent>();
				WW_CHECK(Component != nullptr);
				Component->Color = Color;
				Component->Intensity = Light.intensity;
				Component->Range = Light.range;
			}
			else
			{
				Warn(std::format("the light of '{}' is a spot light, which is not imported", Entity.GetName()));
			}
		}

		/** Returns the key that one part of a glTF mesh has in the file's package. */
		std::string GetMeshKey(const cgltf_mesh& Mesh, const cgltf_primitive& Primitive) const
		{
			return std::format("Meshes/{}/Primitives/{}",
				cgltf_mesh_index(&Data, &Mesh),
				static_cast<std::size_t>(&Primitive - Mesh.primitives));
		}

		/** Returns the key that a glTF material has in the file's package. */
		std::string GetMaterialKey(const cgltf_material& Material) const
		{
			return std::format("Materials/{}", cgltf_material_index(&Data, &Material));
		}

		std::string DescribeMesh(const cgltf_mesh& Mesh) const
		{
			return Mesh.name != nullptr ? std::format("mesh '{}'", FUtf8::MakeValid(Mesh.name))
										: std::format("mesh {}", cgltf_mesh_index(&Data, &Mesh));
		}

		/** Returns the static mesh for one part of a glTF mesh, created on first use. Null if it cannot be imported. */
		WStaticMesh* GetMesh(const cgltf_mesh& Mesh, const cgltf_primitive& Primitive)
		{
			if (Package != nullptr)
			{
				// The package has every part that could be read, and said why when it left one out.
				return Cast<WStaticMesh>(Package->FindAsset(GetMeshKey(Mesh, Primitive)));
			}

			const auto Existing = Meshes.find(&Primitive);
			if (Existing != Meshes.end())
			{
				return Existing->second;
			}

			WStaticMesh* StaticMesh = nullptr;
			std::vector<FStaticMeshVertex> Vertices;
			std::vector<uint32> Indices;
			std::string Problem;
			if (ReadGeometry(Primitive, Vertices, Indices, Problem))
			{
				StaticMesh = NewObject<WStaticMesh>();
				if (!StaticMesh->SetGeometry(std::move(Vertices), std::move(Indices), Problem))
				{
					StaticMesh = nullptr;
				}
			}
			if (StaticMesh == nullptr)
			{
				Warn(std::format("a part of {} is not imported: {}", DescribeMesh(Mesh), Problem));
			}

			if (Primitive.targets_count > 0)
			{
				Warn(std::format("the morph targets of {} are not imported", DescribeMesh(Mesh)));
			}

			Meshes.emplace(&Primitive, StaticMesh);
			return StaticMesh;
		}

		/** Reads the triangles of one part of a glTF mesh. On failure OutProblem says why. */
		bool ReadGeometry(const cgltf_primitive& Primitive,
			std::vector<FStaticMeshVertex>& OutVertices,
			std::vector<uint32>& OutIndices,
			std::string& OutProblem) const
		{
			if (Primitive.type != cgltf_primitive_type_triangles)
			{
				OutProblem = "it is made of points, lines, triangle strips or triangle fans, and only triangle lists "
							 "are supported";
				return false;
			}
			if (Primitive.has_draco_mesh_compression != 0)
			{
				OutProblem = "it is compressed with Draco, which is not supported";
				return false;
			}

			const cgltf_accessor* const Positions = cgltf_find_accessor(&Primitive, cgltf_attribute_type_position, 0);
			const cgltf_accessor* const Normals = cgltf_find_accessor(&Primitive, cgltf_attribute_type_normal, 0);
			const cgltf_accessor* const TextureCoordinates =
				cgltf_find_accessor(&Primitive, cgltf_attribute_type_texcoord, 0);

			std::vector<float> PositionValues;
			if (Positions == nullptr || !ReadFloats(*Positions, cgltf_type_vec3, 3, PositionValues))
			{
				OutProblem = "it has no positions, or they are not three numbers each";
				return false;
			}
			const std::size_t VertexCount = Positions->count;

			std::vector<float> NormalValues;
			const bool bHasNormals = Normals != nullptr && Normals->count == VertexCount &&
				ReadFloats(*Normals, cgltf_type_vec3, 3, NormalValues);

			std::vector<float> CoordinateValues;
			const bool bHasCoordinates = TextureCoordinates != nullptr && TextureCoordinates->count == VertexCount &&
				ReadFloats(*TextureCoordinates, cgltf_type_vec2, 2, CoordinateValues);

			OutVertices.assign(VertexCount, FStaticMeshVertex());
			for (std::size_t Index = 0; Index < VertexCount; ++Index)
			{
				FStaticMeshVertex& Vertex = OutVertices[Index];
				Vertex.Position =
					FVector3f(PositionValues[Index * 3], PositionValues[Index * 3 + 1], PositionValues[Index * 3 + 2]);
				if (bHasNormals)
				{
					Vertex.Normal =
						FVector3f(NormalValues[Index * 3], NormalValues[Index * 3 + 1], NormalValues[Index * 3 + 2]);
				}
				if (bHasCoordinates)
				{
					Vertex.TextureCoordinate = FVector2f(CoordinateValues[Index * 2], CoordinateValues[Index * 2 + 1]);
				}
			}

			if (Primitive.indices != nullptr)
			{
				OutIndices.assign(Primitive.indices->count, 0);
				const bool bRead = OutIndices.empty() ||
					cgltf_accessor_unpack_indices(
						Primitive.indices, OutIndices.data(), sizeof(uint32), OutIndices.size()) == OutIndices.size();
				if (!bRead)
				{
					OutProblem = "its indices cannot be read";
					return false;
				}
			}
			else
			{
				// Without indices, every three vertices are a triangle.
				OutIndices.resize(VertexCount);
				for (std::size_t Index = 0; Index < VertexCount; ++Index)
				{
					OutIndices[Index] = static_cast<uint32>(Index);
				}
			}

			if (!bHasNormals)
			{
				return MakeFlatNormals(OutVertices, OutIndices, OutProblem);
			}
			return true;
		}

		/**
		 * Gives a mesh without normals the lighting glTF asks for: every triangle flat. Each triangle gets its own
		 * three vertices, with the triangle's own direction as their normal.
		 */
		static bool MakeFlatNormals(
			std::vector<FStaticMeshVertex>& Vertices, std::vector<uint32>& Indices, std::string& OutProblem)
		{
			std::vector<FStaticMeshVertex> FlatVertices;
			FlatVertices.reserve(Indices.size());
			for (std::size_t First = 0; First + 2 < Indices.size(); First += 3)
			{
				const bool bIsInRange = Indices[First] < Vertices.size() && Indices[First + 1] < Vertices.size() &&
					Indices[First + 2] < Vertices.size();
				if (!bIsInRange)
				{
					OutProblem = "an index names a vertex that does not exist";
					return false;
				}

				FStaticMeshVertex Corners[3] = {
					Vertices[Indices[First]], Vertices[Indices[First + 1]], Vertices[Indices[First + 2]]};
				const FVector3f Perpendicular =
					glm::cross(Corners[1].Position - Corners[0].Position, Corners[2].Position - Corners[0].Position);
				const float Length = glm::length(Perpendicular);
				// A triangle without area faces nowhere; any direction will do for something that is never seen.
				const FVector3f Normal = Length > 0.0f ? Perpendicular / Length : FVector3f(0.0f, 1.0f, 0.0f);
				for (FStaticMeshVertex& Corner : Corners)
				{
					Corner.Normal = Normal;
					FlatVertices.push_back(Corner);
				}
			}

			Indices.resize(FlatVertices.size());
			for (std::size_t Index = 0; Index < Indices.size(); ++Index)
			{
				Indices[Index] = static_cast<uint32>(Index);
			}
			Vertices = std::move(FlatVertices);
			return true;
		}

		std::string DescribeMaterial(const cgltf_material& Material) const
		{
			return Material.name != nullptr ? std::format("material '{}'", FUtf8::MakeValid(Material.name))
											: std::format("material {}", cgltf_material_index(&Data, &Material));
		}

		/** Returns the engine material for a glTF material, created on first use. Null for "no material". */
		WMaterial* GetMaterial(const cgltf_material* Source)
		{
			if (Source == nullptr)
			{
				return nullptr;
			}
			if (Package != nullptr)
			{
				return Cast<WMaterial>(Package->FindAsset(GetMaterialKey(*Source)));
			}

			const auto Existing = Materials.find(Source);
			if (Existing != Materials.end())
			{
				return Existing->second;
			}

			const std::string Description = DescribeMaterial(*Source);
			WMaterial* const Material = NewObject<WMaterial>();

			// A glTF material that says nothing is white, fully metallic and fully rough.
			Material->Metallic = 1.0f;
			Material->Roughness = 1.0f;
			if (Source->has_pbr_metallic_roughness != 0)
			{
				const cgltf_pbr_metallic_roughness& Pbr = Source->pbr_metallic_roughness;
				Material->BaseColor = FLinearColor(Pbr.base_color_factor[0],
					Pbr.base_color_factor[1],
					Pbr.base_color_factor[2],
					Pbr.base_color_factor[3]);
				Material->Metallic = Pbr.metallic_factor;
				Material->Roughness = Pbr.roughness_factor;
				Material->BaseColorTexture =
					GetTexture(Pbr.base_color_texture, ETextureColorSpace::Srgb, Description, "base colour");
				Material->MetallicRoughnessTexture = GetTexture(
					Pbr.metallic_roughness_texture, ETextureColorSpace::Linear, Description, "metallic-roughness");
			}

			const float EmissiveStrength =
				Source->has_emissive_strength != 0 ? Source->emissive_strength.emissive_strength : 1.0f;
			Material->EmissiveColor = FLinearColor(Source->emissive_factor[0] * EmissiveStrength,
				Source->emissive_factor[1] * EmissiveStrength,
				Source->emissive_factor[2] * EmissiveStrength);
			Material->EmissiveTexture =
				GetTexture(Source->emissive_texture, ETextureColorSpace::Srgb, Description, "emissive");

			Material->NormalTexture =
				GetTexture(Source->normal_texture, ETextureColorSpace::Linear, Description, "normal");
			if (Source->normal_texture.texture != nullptr)
			{
				Material->NormalScale = Source->normal_texture.scale;
			}

			// glTF keeps the strength of an occlusion texture where it keeps the scale of a normal texture.
			Material->OcclusionTexture =
				GetTexture(Source->occlusion_texture, ETextureColorSpace::Linear, Description, "occlusion");
			if (Source->occlusion_texture.texture != nullptr)
			{
				Material->OcclusionStrength = Source->occlusion_texture.scale;
			}

			if (Source->alpha_mode != cgltf_alpha_mode_opaque)
			{
				Warn(std::format(
					"{} is transparent or cut out, which is not supported; it is imported opaque", Description));
			}
			if (Source->double_sided != 0)
			{
				Warn(std::format("{} is double-sided, which is not supported; only its front is drawn", Description));
			}
			if (Source->unlit != 0)
			{
				Warn(std::format("{} is unlit, which is not supported; it is lit like any other", Description));
			}
			if (Source->has_pbr_specular_glossiness != 0 && Source->has_pbr_metallic_roughness == 0)
			{
				Warn(std::format("{} uses the specular-glossiness model, which is not supported", Description));
			}

			Materials.emplace(Source, Material);
			return Material;
		}

		/**
		 * Returns the engine texture for a texture a glTF material uses, created on first use. Null if the material
		 * has no such texture or it cannot be imported.
		 *
		 * @param ColorSpace What the material uses the texture for: colours or data.
		 * @param Owner The material, for warnings.
		 * @param Usage Which of the material's textures this is, for warnings.
		 */
		WTexture* GetTexture(const cgltf_texture_view& View,
			ETextureColorSpace ColorSpace,
			const std::string& Owner,
			std::string_view Usage)
		{
			if (View.texture == nullptr)
			{
				return nullptr;
			}
			if (View.texcoord != 0)
			{
				Warn(
					std::format("the {} texture of {} uses texture coordinate set {}, and only set 0 is supported; the "
								"texture is left out",
						Usage,
						Owner,
						View.texcoord));
				return nullptr;
			}
			if (View.has_transform != 0)
			{
				Warn(std::format("the {} texture of {} is moved or scaled by KHR_texture_transform, which is ignored",
					Usage,
					Owner));
			}

			const cgltf_image* const Source = View.texture->image;
			if (Source == nullptr)
			{
				Warn(std::format(
					"the {} texture of {} has no PNG or JPEG image; the texture is left out", Usage, Owner));
				return nullptr;
			}

			// One picture can be a colour texture in one material and a data texture in another.
			const FTextureKey Key(View.texture, ColorSpace);
			const auto Existing = Textures.find(Key);
			if (Existing != Textures.end())
			{
				return Existing->second;
			}

			WTexture* Texture = nullptr;
			FImage Image;
			std::string Problem;
			if (LoadImage(*Source, Image, Problem))
			{
				Texture = NewObject<WTexture>();
				if (!Texture->SetImage(std::move(Image), ColorSpace, Problem))
				{
					Texture = nullptr;
				}
			}

			if (Texture == nullptr)
			{
				Warn(std::format("the {} texture of {} is left out: {}", Usage, Owner, Problem));
			}
			else if (View.texture->sampler != nullptr)
			{
				Texture->WrapU = ToTextureWrap(View.texture->sampler->wrap_s);
				Texture->WrapV = ToTextureWrap(View.texture->sampler->wrap_t);
			}

			Textures.emplace(Key, Texture);
			return Texture;
		}

		/** Reads the picture of a glTF image from wherever the file keeps it. */
		bool LoadImage(const cgltf_image& Source, FImage& OutImage, std::string& OutProblem) const
		{
			if (Source.buffer_view != nullptr)
			{
				// The picture is a PNG or JPEG file inside one of the glTF file's buffers.
				const cgltf_buffer_view& View = *Source.buffer_view;
				const bool bIsInBuffer = View.buffer != nullptr && View.buffer->data != nullptr &&
					View.offset <= View.buffer->size && View.size <= View.buffer->size - View.offset;
				if (!bIsInBuffer)
				{
					OutProblem = "its data lies outside the file's buffers";
					return false;
				}

				const std::byte* const Bytes = static_cast<const std::byte*>(View.buffer->data) + View.offset;
				return FImageFile::LoadFromMemory(std::span<const std::byte>(Bytes, View.size), OutImage, OutProblem);
			}

			if (Source.uri == nullptr)
			{
				OutProblem = "the file does not say where its picture is";
				return false;
			}

			const std::string_view Uri(Source.uri);
			constexpr std::string_view DataPrefix = "data:";
			if (Uri.starts_with(DataPrefix))
			{
				// The picture is written into the glTF file itself, as base64 text after a comma.
				constexpr std::string_view Base64Marker = ";base64,";
				const std::size_t MarkerPosition = Uri.find(Base64Marker);
				const std::optional<std::vector<std::byte>> Bytes = MarkerPosition != std::string_view::npos
					? FBase64::Decode(Uri.substr(MarkerPosition + Base64Marker.size()))
					: std::nullopt;
				if (!Bytes.has_value())
				{
					OutProblem = "its embedded picture is not valid base64 text";
					return false;
				}
				return FImageFile::LoadFromMemory(*Bytes, OutImage, OutProblem);
			}

			// The picture is a file beside the glTF file, which its address has to name: a path made of what can be
			// read of another address would name another file, which may be there.
			const std::string FileName = DecodeFileAddress(Uri);
			if (const std::optional<std::string> Problem = FindWhyNoFileIsNamed(FileName))
			{
				OutProblem = std::format("the name of its file, {}", *Problem);
				return false;
			}
			return FImageFile::Load(Path.parent_path() / FFileHelper::PathFromUtf8(FileName), OutImage, OutProblem);
		}

		using FTextureKey = std::pair<const cgltf_texture*, ETextureColorSpace>;

		const cgltf_data& Data;
		std::filesystem::path Path;
		std::vector<std::string>* Warnings = nullptr;
		const WAssetPackage* Package = nullptr;

		// What has been created so far. Null marks something that could not be imported, so that it is neither
		// tried nor warned about twice.
		std::unordered_map<const cgltf_primitive*, WStaticMesh*> Meshes;
		std::unordered_map<const cgltf_material*, WMaterial*> Materials;
		std::map<FTextureKey, WTexture*> Textures;
	};

	/** A glTF file that has been read and checked, with everything its data points into. */
	struct FParsedGltf
	{
		// Declared before the data, and so destroyed after it: the data points into both.
		std::string FileContent;
		FGltfFileStore FileStore;
		std::unique_ptr<cgltf_data, FGltfDataDeleter> Data;
	};

	/** Reads a glTF file with its buffers and checks it. On failure OutError says why it cannot be imported. */
	bool ParseGltfFile(const std::filesystem::path& Path, FParsedGltf& OutParsed, std::string& OutError)
	{
		const std::string PathText = FFileHelper::PathToUtf8(Path);

		if (!FFileHelper::LoadFileToString(Path, OutParsed.FileContent, OutError))
		{
			return false;
		}

		cgltf_options Options{};
		Options.file.read = &ReadFileForGltf;
		Options.file.release = &ReleaseFileForGltf;
		Options.file.user_data = &OutParsed.FileStore;

		cgltf_data* ParsedData = nullptr;
		cgltf_result Result =
			cgltf_parse(&Options, OutParsed.FileContent.data(), OutParsed.FileContent.size(), &ParsedData);
		OutParsed.Data.reset(ParsedData);
		if (Result != cgltf_result_success)
		{
			OutError = std::format("'{}' cannot be imported: {}", PathText, DescribeResult(Result));
			return false;
		}

		for (cgltf_size Index = 0; Index < OutParsed.Data->extensions_required_count; ++Index)
		{
			const std::string_view Extension(OutParsed.Data->extensions_required[Index]);
			const bool bIsSupported =
				std::ranges::find(SupportedExtensions, Extension) != std::ranges::end(SupportedExtensions);
			if (!bIsSupported)
			{
				OutError = std::format("'{}' cannot be imported: it requires the extension {}, which is not supported",
					PathText,
					Extension);
				return false;
			}
		}

		// cgltf leaves the strings of the JSON text with their escapes. Those that an import reads are read here: the
		// addresses of the buffers before cgltf loads the buffers from them. An escape that is no character becomes the
		// replacement character in a name, which is only shown, and in an address a byte that no name of a file has.
		cgltf_data& Data = *OutParsed.Data;
		for (cgltf_size Index = 0; Index < Data.buffers_count; ++Index)
		{
			DecodeJsonEscapes(Data.buffers[Index].uri, EUnreadableEscape::ByteThatIsNotUtf8);
		}
		for (cgltf_size Index = 0; Index < Data.images_count; ++Index)
		{
			DecodeJsonEscapes(Data.images[Index].uri, EUnreadableEscape::ByteThatIsNotUtf8);
		}
		for (cgltf_size Index = 0; Index < Data.nodes_count; ++Index)
		{
			DecodeJsonEscapes(Data.nodes[Index].name, EUnreadableEscape::ReplacementCharacter);
		}
		for (cgltf_size Index = 0; Index < Data.meshes_count; ++Index)
		{
			DecodeJsonEscapes(Data.meshes[Index].name, EUnreadableEscape::ReplacementCharacter);
		}
		for (cgltf_size Index = 0; Index < Data.materials_count; ++Index)
		{
			DecodeJsonEscapes(Data.materials[Index].name, EUnreadableEscape::ReplacementCharacter);
		}

		// cgltf reads the file of a buffer that is not written into the glTF file from its address, the escapes such as
		// %20 read, which has to name the file: it would otherwise read another.
		for (cgltf_size Index = 0; Index < Data.buffers_count; ++Index)
		{
			const char* const Uri = Data.buffers[Index].uri;
			if (Uri == nullptr || std::string_view(Uri).starts_with("data:"))
			{
				continue;
			}
			if (const std::optional<std::string> Problem = FindWhyNoFileIsNamed(DecodeFileAddress(Uri)))
			{
				OutError = std::format(
					"'{}' cannot be imported: the name of a file that it refers to, {}", PathText, *Problem);
				return false;
			}
		}

		Result = cgltf_load_buffers(&Options, OutParsed.Data.get(), PathText.c_str());
		if (Result != cgltf_result_success)
		{
			const std::string_view Reason =
				OutParsed.FileStore.LastError.empty() ? DescribeResult(Result) : OutParsed.FileStore.LastError;
			OutError = std::format("'{}' cannot be imported: {}", PathText, Reason);
			return false;
		}

		Result = cgltf_validate(OutParsed.Data.get());
		if (Result != cgltf_result_success)
		{
			OutError = std::format("'{}' cannot be imported: {}", PathText, DescribeResult(Result));
			return false;
		}
		return true;
	}
}

WEntity* FGltfImporter::Import(
	const std::filesystem::path& Path, WScene& Scene, std::string& OutError, std::vector<std::string>* OutWarnings)
{
	// A file of the content directory is brought in as the assets of its package, which have asset paths, so that
	// the scene can be saved with its references to them. Any other file gets meshes and materials of its own.
	const WAssetPackage* Package = nullptr;
	if (const std::optional<std::string> AssetFile = FAssetManager::GetAssetFileOfPath(Path))
	{
		Package = FAssetManager::LoadPackage(*AssetFile, OutError);
		if (Package == nullptr)
		{
			return nullptr;
		}
		if (OutWarnings != nullptr)
		{
			OutWarnings->insert(OutWarnings->end(), Package->GetWarnings().begin(), Package->GetWarnings().end());
		}
	}

	FParsedGltf Parsed;
	if (!ParseGltfFile(Path, Parsed, OutError))
	{
		return nullptr;
	}

	FGltfImport ImportInProgress(*Parsed.Data, Path, OutWarnings, Package);
	return ImportInProgress.CreateEntities(Scene);
}

bool FGltfImporter::LoadAssets(const std::filesystem::path& Path,
	std::vector<std::pair<std::string, WAsset*>>& OutAssets,
	std::string& OutError,
	std::vector<std::string>* OutWarnings)
{
	FParsedGltf Parsed;
	if (!ParseGltfFile(Path, Parsed, OutError))
	{
		return false;
	}

	FGltfImport ImportInProgress(*Parsed.Data, Path, OutWarnings, nullptr);
	OutAssets = ImportInProgress.CreateAllAssets();
	return true;
}

bool FGltfImporter::IsGltfFile(const std::filesystem::path& Path)
{
	std::string Extension = FFileHelper::PathToUtf8(Path.extension());
	std::ranges::transform(Extension,
		Extension.begin(),
		[](unsigned char Character) { return static_cast<char>(std::tolower(Character)); });
	return Extension == ".gltf" || Extension == ".glb";
}

bool FGltfImporter::GetExternalFiles(
	const std::filesystem::path& Path, std::vector<std::string>& OutFiles, std::string& OutError)
{
	FParsedGltf Parsed;
	if (!ParseGltfFile(Path, Parsed, OutError))
	{
		return false;
	}

	OutFiles.clear();
	const auto AddFile = [&OutFiles](const char* Uri)
	{
		// Data that is written into the glTF file itself is no file, and neither is data that has no address.
		if (Uri == nullptr || std::string_view(Uri).starts_with("data:"))
		{
			return;
		}

		std::string FileName = DecodeFileAddress(Uri);
		if (std::ranges::find(OutFiles, FileName) == OutFiles.end())
		{
			OutFiles.push_back(std::move(FileName));
		}
	};

	for (cgltf_size Index = 0; Index < Parsed.Data->buffers_count; ++Index)
	{
		AddFile(Parsed.Data->buffers[Index].uri);
	}
	for (cgltf_size Index = 0; Index < Parsed.Data->images_count; ++Index)
	{
		AddFile(Parsed.Data->images[Index].uri);
	}

	// A buffer whose address names no file was refused as the file was read; a picture is read only when it is
	// imported, and no copy of one so named could be named either.
	for (const std::string& File : OutFiles)
	{
		if (const std::optional<std::string> Problem = FindWhyNoFileIsNamed(File))
		{
			OutError = std::format("'{}' refers to a file whose name, {}", FFileHelper::PathToUtf8(Path), *Problem);
			OutFiles.clear();
			return false;
		}
	}
	return true;
}
