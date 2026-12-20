#include "ChronoPhysicsScene.h"

#include "ChronoConversions.h"
#include "Logging/Log.h"
#include "MeshContact.h"
#include "MeshContactChoice.h"
#include "MeshSide.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsBodyDescription.h"
#include "Physics/PhysicsBodyState.h"
#include "Physics/PhysicsMassProperties.h"
#include "Physics/PhysicsRayHit.h"
#include "Physics/PhysicsShapeKind.h"
#include "ShapeRayCast.h"

#include <chrono/collision/ChCollisionInfo.h>
#include <chrono/collision/ChCollisionModel.h>
#include <chrono/collision/ChCollisionShape.h>
#include <chrono/collision/ChCollisionShapeBox.h>
#include <chrono/collision/ChCollisionShapeCylinder.h>
#include <chrono/collision/ChCollisionShapeMeshTriangle.h>
#include <chrono/collision/ChCollisionShapeSphere.h>
#include <chrono/collision/ChCollisionShapeTriangleMesh.h>
#include <chrono/collision/ChCollisionSystem.h>
#include <chrono/core/ChFrame.h>
#include <chrono/core/ChFrameMoving.h>
#include <chrono/core/ChMatrix33.h>
#include <chrono/core/ChQuaternion.h>
#include <chrono/core/ChRotation.h>
#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/functions/ChFunctionPositionSetpoint.h>
#include <chrono/functions/ChFunctionRotationSetpoint.h>
#include <chrono/geometry/ChTriangleMeshConnected.h>
#include <chrono/physics/ChBody.h>
#include <chrono/physics/ChBodyAuxRef.h>
#include <chrono/physics/ChContactContainer.h>
#include <chrono/physics/ChContactMaterialNSC.h>
#include <chrono/physics/ChContactable.h>
#include <chrono/physics/ChLinkMotionImposed.h>
#include <chrono/physics/ChSystemNSC.h>
#include <chrono/utils/ChConstants.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <tuple>
#include <utility>

namespace
{
	/**
	 * How far outside its shapes a body's collision model finds contacts, in metres: the envelope that Chrono suggests,
	 * which ChSystemNSC's constructor sets as the default of every model of the process.
	 */
	constexpr float CollisionEnvelope = 0.03f;

	/**
	 * How far inside its shapes a body's collision model keeps its margin at most, in metres: the safe margin that
	 * Chrono suggests, which rounds a box's edges and corners by as much (D-125).
	 */
	constexpr float CollisionSafeMargin = 0.01f;

	/**
	 * The share of the smallest half size of a box, and of the radius and half the straight part of a capsule, that the
	 * safe margin of its body is at most: Bullet shrinks a box by the margin and the envelope and grows it again by the
	 * envelope alone, so a margin of more than its half size turns it inside out (D-125).
	 */
	constexpr float SafeMarginShareOfSize = 0.2f;

	/** The collision family of dynamic bodies, a bit of Bullet's group of an object. */
	constexpr int16 DynamicFamily = 1 << 0;

	/** The collision family of static bodies without a trigger. */
	constexpr int16 StaticFamily = 1 << 1;

	/** The collision family of static bodies with a trigger. */
	constexpr int16 StaticTriggerFamily = 1 << 2;

	/** The collision family of kinematic bodies without a trigger. */
	constexpr int16 KinematicFamily = 1 << 3;

	/** The collision family of kinematic bodies with a trigger. */
	constexpr int16 KinematicTriggerFamily = 1 << 4;

	/** Every collision family of the plugin. */
	constexpr int16 EveryFamily =
		DynamicFamily | StaticFamily | StaticTriggerFamily | KinematicFamily | KinematicTriggerFamily;

	/** The collision family of a body, and the families of the bodies that Bullet may pair it with. */
	struct FCollisionFamily
	{
		/** The body's own family. */
		int16 Group = DynamicFamily;

		/** The families that the body may be paired with, which a pair needs of both its bodies. */
		int16 Mask = EveryFamily;
	};

	/**
	 * Returns the collision family of a body, which keeps Bullet's broadphase from pairing bodies that nothing could
	 * come of: two static bodies, and a kinematic body with a static or kinematic one, unless one of the two has a
	 * trigger. The narrowphase callback drops every solid contact of two bodies of which neither is dynamic, and a
	 * touch of a trigger is noted only where one of the two bodies is not static (D-126), so a step reports what it
	 * reported when they were paired. Bullet left such bodies paired whenever their bounds overlapped, and went through
	 * their shapes in every sub-step: two static meshes of 20,000 triangles a centimetre apart cost a second a frame.
	 *
	 * @param Motion How the body moves.
	 * @param bHasTrigger Whether the body has a trigger shape.
	 */
	FCollisionFamily FindCollisionFamily(EBodyMotion Motion, bool bHasTrigger)
	{
		switch (Motion)
		{
			case EBodyMotion::Static:
				return bHasTrigger
					? FCollisionFamily{StaticTriggerFamily, DynamicFamily | KinematicFamily | KinematicTriggerFamily}
					: FCollisionFamily{StaticFamily, DynamicFamily | KinematicTriggerFamily};
			case EBodyMotion::Kinematic:
				return bHasTrigger
					? FCollisionFamily{KinematicTriggerFamily, EveryFamily}
					: FCollisionFamily{KinematicFamily, DynamicFamily | StaticTriggerFamily | KinematicTriggerFamily};
			case EBodyMotion::Dynamic:
				return FCollisionFamily{DynamicFamily, EveryFamily};
			default:
				WW_CHECKF(false, "A physics body has a motion that ChronoPhysics does not know");
				return FCollisionFamily{};
		}
	}

	/**
	 * The mass in kilograms below which a dynamic body is warned about: Chrono drops a contact impulse below 1e-14
	 * newton seconds (ChConstraintContactNormal::Project), which a body below about 2.4e-13 kg needs to rest against
	 * gravity in a sub-step of a 240th of a second, so a body under this mass may fall through what it rests on
	 * (D-125).
	 */
	constexpr double LightestHeldMass = 1.0e-9;

	/** Tells ChBody::AccumulateForce that a force and the point that it acts at are along the world's axes. */
	constexpr bool bIsAlongBodyAxes = false;

	/**
	 * How many times as heavy as the engine says a kinematic body is in Chrono, with its inertia as many times as
	 * large: so heavy that what it carries or pushes moves it so little that its link keeps it where it is to be to the
	 * last bits, which a body of its own mass under a crate a hundred times as heavy was not (D-126).
	 */
	constexpr double KinematicMassScale = 1.0e6;

	/** How far the length of a rotation or a direction may be from 1, which is further than rounding takes one. */
	constexpr float UnitLengthTolerance = 1.0e-4f;

	/** Returns whether every element of a vector is finite. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/** Returns whether every element of a vector is finite. */
	bool IsFinite(const FVector3f& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/** Returns whether a rotation is finite and of unit length. */
	bool IsRotation(const FQuat& Rotation)
	{
		const bool bIsFinite = std::isfinite(Rotation.w) && std::isfinite(Rotation.x) && std::isfinite(Rotation.y) &&
			std::isfinite(Rotation.z);
		return bIsFinite && std::abs(glm::length(Rotation) - 1.0f) <= UnitLengthTolerance;
	}

	/** Returns whether a number is finite and above zero. */
	bool IsAboveZero(double Value)
	{
		return std::isfinite(Value) && Value > 0.0;
	}

	/**
	 * Checks a place and a rotation that the scene is given, which is a fatal error where the place is not finite or
	 * the rotation not finite and of unit length: Chrono checks nothing that it is given.
	 */
	void CheckPlacement(const FVector& Location, const FQuat& Rotation)
	{
		WW_CHECKF(IsFinite(Location) && IsRotation(Rotation),
			"A physics body cannot be put at ({}, {}, {}), turned by ({}, {}, {}, {}): a place has to be finite and a "
			"rotation finite and of unit length",
			Location.x,
			Location.y,
			Location.z,
			Rotation.w,
			Rotation.x,
			Rotation.y,
			Rotation.z);
	}

	/** Checks a force, an impulse or a velocity that the scene is given, which is a fatal error if it is not finite. */
	void CheckVector(const FVector3f& Vector)
	{
		WW_CHECKF(IsFinite(Vector),
			"A physics body cannot be pushed, or set moving, by ({}, {}, {}): the vector has to be finite",
			Vector.x,
			Vector.y,
			Vector.z);
	}

	/**
	 * Returns whether a mesh has a triangle, whole triangles only, corners that are finite, indices that name one, and
	 * triangles of three different corners: Chrono takes a triangle that names a corner twice for a neighbour of its
	 * own, and then points before the first corner (ChCollisionModelBullet::injectTriangleMesh).
	 */
	bool IsMesh(const FPhysicsShape& Shape)
	{
		const std::size_t CornerCount = Shape.Vertices.size();
		const bool bHasTriangles = !Shape.Indices.empty() && Shape.Indices.size() % 3 == 0;
		const bool bHasFiniteCorners =
			std::ranges::all_of(Shape.Vertices, [](const FVector3f& Vertex) { return IsFinite(Vertex); });
		const bool bNamesCorners =
			std::ranges::all_of(Shape.Indices, [CornerCount](uint32 Index) { return Index < CornerCount; });
		bool bHasThreeCorners = true;
		for (std::size_t Index = 0; Index + 2 < Shape.Indices.size(); Index += 3)
		{
			const uint32 First = Shape.Indices[Index];
			const uint32 Second = Shape.Indices[Index + 1];
			const uint32 Third = Shape.Indices[Index + 2];
			bHasThreeCorners = bHasThreeCorners && First != Second && Second != Third && Third != First;
		}
		return bHasTriangles && bHasFiniteCorners && bNamesCorners && bHasThreeCorners;
	}

	/** Returns whether a shape has the sizes that its kind needs, finite and above zero. */
	bool HasSize(const FPhysicsShape& Shape)
	{
		switch (Shape.Kind)
		{
			case EPhysicsShapeKind::Box:
				return IsAboveZero(Shape.HalfExtents.x) && IsAboveZero(Shape.HalfExtents.y) &&
					IsAboveZero(Shape.HalfExtents.z);
			case EPhysicsShapeKind::Sphere:
				return IsAboveZero(Shape.Radius);
			case EPhysicsShapeKind::Capsule:
				return IsAboveZero(Shape.Radius) && IsAboveZero(Shape.Height);
			case EPhysicsShapeKind::Mesh:
				return IsMesh(Shape);
			default:
				return false;
		}
	}

	/**
	 * Checks the description of a body as the interface promises it (IPhysicsScene::AddBody), which is a fatal error
	 * where it breaks the promise: Chrono would take a mass of 0 for an inverse mass of 1e32, a size or a value that is
	 * not finite for a number, and an index past the corners of a mesh, or a triangle that names a corner twice, for a
	 * place in memory that is no corner.
	 */
	void CheckDescription(const FPhysicsBodyDescription& Description)
	{
		CheckPlacement(Description.Location, Description.Rotation);
		const bool bIsDynamic = Description.Motion == EBodyMotion::Dynamic;
		// A kinematic body has a mass in Chrono too, which its link drives along its way.
		if (Description.Motion != EBodyMotion::Static)
		{
			const FPhysicsMassProperties& MassProperties = Description.MassProperties;
			const FVector& Diagonal = MassProperties.InertiaDiagonal;
			const bool bHasMass = IsAboveZero(MassProperties.Mass) && IsFinite(MassProperties.CenterOfMass) &&
				IsAboveZero(Diagonal.x) && IsAboveZero(Diagonal.y) && IsAboveZero(Diagonal.z) &&
				IsFinite(MassProperties.InertiaOffDiagonal);
			WW_CHECKF(bHasMass,
				"A dynamic or kinematic physics body needs a mass, a centre of mass and an inertia that are finite, "
				"with a mass and moments of inertia above zero: its mass is {}",
				MassProperties.Mass);
		}
		for (const FPhysicsShape& Shape : Description.Shapes)
		{
			WW_CHECKF(
				!bIsDynamic || Shape.Kind != EPhysicsShapeKind::Mesh, "A dynamic physics body cannot have a mesh");
			const bool bHasSurface = std::isfinite(Shape.Friction) && Shape.Friction >= 0.0f &&
				Shape.Restitution >= 0.0f && Shape.Restitution <= 1.0f;
			WW_CHECKF(HasSize(Shape) && IsFinite(Shape.Offset) && bHasSurface,
				"A physics shape needs sizes that are finite and above zero, or a mesh of whole triangles of three "
				"different corners that are finite, an offset that is finite, a friction that is finite and not below "
				"zero, and a restitution from 0 to 1");
		}
	}

	/** Returns Chrono's frame of a place and a rotation of the engine. */
	chrono::ChFramed MakeFrame(const FVector& Location, const FQuat& Rotation)
	{
		return chrono::ChFramed(
			FChronoConversions::ToChronoVector(Location), FChronoConversions::ToChronoQuaternion(Rotation));
	}

	/** Makes the material of a shape, with its friction and restitution. */
	std::shared_ptr<chrono::ChContactMaterialNSC> MakeMaterial(const FPhysicsShape& Shape)
	{
		const std::shared_ptr<chrono::ChContactMaterialNSC> Material =
			chrono_types::make_shared<chrono::ChContactMaterialNSC>();
		// Both the static and the sliding friction; a contact with non-smooth contacts uses the static one.
		Material->SetFriction(Shape.Friction);
		Material->SetRestitution(Shape.Restitution);
		return Material;
	}

	/**
	 * Returns the safe margin of the collision model of a body of shapes: Chrono's suggestion, or SafeMarginShareOfSize
	 * of the smallest half size of its boxes and of the smallest radius and half straight part of its capsules where
	 * that is less. Chrono's ChCollisionModelBullet::Populate reads the margin of a model once, before its shapes, and
	 * gives every box and cylinder that margin, so it has to fit the thinnest of them; a ball's margin is its radius,
	 * and a triangle's is none, whatever the model's.
	 */
	float FindSafeMargin(const std::vector<FPhysicsShape>& Shapes)
	{
		float Margin = CollisionSafeMargin;
		for (const FPhysicsShape& Shape : Shapes)
		{
			if (Shape.Kind == EPhysicsShapeKind::Box)
			{
				const float SmallestHalfSize =
					std::min({Shape.HalfExtents.x, Shape.HalfExtents.y, Shape.HalfExtents.z});
				Margin = std::min(Margin, SafeMarginShareOfSize * SmallestHalfSize);
			}
			else if (Shape.Kind == EPhysicsShapeKind::Capsule)
			{
				// Its cylinder is shrunk along its length and across it alike.
				Margin = std::min(Margin, SafeMarginShareOfSize * std::min(Shape.Radius, Shape.Height / 2.0f));
			}
		}
		return Margin;
	}

	/**
	 * Returns Chrono's mesh of a mesh shape of the engine, with its corners in the space of the body: Chrono ignores
	 * the frame of a mesh, so the offset is put into the corners.
	 */
	std::shared_ptr<chrono::ChTriangleMeshConnected> MakeChronoMesh(const FPhysicsShape& Shape)
	{
		const chrono::ChVector3d Offset = FChronoConversions::ToChronoVector(Shape.Offset);
		const std::shared_ptr<chrono::ChTriangleMeshConnected> Mesh =
			chrono_types::make_shared<chrono::ChTriangleMeshConnected>();
		std::vector<chrono::ChVector3d>& Corners = Mesh->GetCoordsVertices();
		Corners.reserve(Shape.Vertices.size());
		for (const FVector3f& Vertex : Shape.Vertices)
		{
			Corners.push_back(Offset + FChronoConversions::ToChronoVector(Vertex));
		}
		std::vector<chrono::ChVector3i>& Triangles = Mesh->GetIndicesVertexes();
		Triangles.reserve(Shape.Indices.size() / 3);
		for (std::size_t Index = 0; Index + 2 < Shape.Indices.size(); Index += 3)
		{
			Triangles.emplace_back(static_cast<int>(Shape.Indices[Index]),
				static_cast<int>(Shape.Indices[Index + 1]),
				static_cast<int>(Shape.Indices[Index + 2]));
		}
		return Mesh;
	}

	/** Returns a mesh of Chrono's, with its corners in the space of the body, as one surface. */
	FMeshSurface MakeSurface(const chrono::ChTriangleMeshConnected& Mesh, const FPhysicsShape& Shape)
	{
		std::vector<FVector> Corners;
		Corners.reserve(Mesh.GetCoordsVertices().size());
		for (const chrono::ChVector3d& Corner : Mesh.GetCoordsVertices())
		{
			Corners.push_back(FChronoConversions::ToLocation(Corner));
		}
		return FMeshSurface(Corners, Shape.Indices);
	}

	/**
	 * Splits the triangles of Order from Begin to End, by the places of their centres, into parts of at most
	 * FChronoPhysicsScene::MeshPartTriangleCount: in two halves across the longest side of the box that holds the
	 * centres, the lower first, until a part is small enough. Triangles whose centres are at one place along the side
	 * are ordered by their indices, so that the same mesh is always split the same.
	 *
	 * @param Centres The centre of each triangle.
	 * @param InOutOrder The indices of the triangles, which this orders so that each part's are together.
	 * @param OutParts Takes the end in InOutOrder of each part, in order.
	 */
	void SplitTriangles(const std::vector<chrono::ChVector3d>& Centres,
		std::vector<int32>& InOutOrder,
		std::size_t Begin,
		std::size_t End,
		std::vector<std::size_t>& OutParts)
	{
		if (End - Begin <= static_cast<std::size_t>(FChronoPhysicsScene::MeshPartTriangleCount))
		{
			// In the order of the mesh within a part, whatever order the splitting left them in.
			std::sort(InOutOrder.begin() + static_cast<std::ptrdiff_t>(Begin),
				InOutOrder.begin() + static_cast<std::ptrdiff_t>(End));
			OutParts.push_back(End);
			return;
		}
		chrono::ChVector3d Lowest = Centres[static_cast<std::size_t>(InOutOrder[Begin])];
		chrono::ChVector3d Highest = Lowest;
		for (std::size_t Index = Begin; Index < End; ++Index)
		{
			const chrono::ChVector3d& Centre = Centres[static_cast<std::size_t>(InOutOrder[Index])];
			for (uint32 Axis = 0; Axis < 3; ++Axis)
			{
				Lowest[Axis] = std::min(Lowest[Axis], Centre[Axis]);
				Highest[Axis] = std::max(Highest[Axis], Centre[Axis]);
			}
		}
		const chrono::ChVector3d Size = Highest - Lowest;
		uint32 Axis = 0;
		for (uint32 Other = 1; Other < 3; ++Other)
		{
			if (Size[Other] > Size[Axis])
			{
				Axis = Other;
			}
		}
		const auto ByPlace = [&Centres, Axis](int32 First, int32 Second)
		{
			const double FirstPlace = Centres[static_cast<std::size_t>(First)][Axis];
			const double SecondPlace = Centres[static_cast<std::size_t>(Second)][Axis];
			return std::tie(FirstPlace, First) < std::tie(SecondPlace, Second);
		};
		const std::size_t Middle = Begin + (End - Begin) / 2;
		const auto OrderBegin = InOutOrder.begin() + static_cast<std::ptrdiff_t>(Begin);
		std::nth_element(OrderBegin,
			InOutOrder.begin() + static_cast<std::ptrdiff_t>(Middle),
			InOutOrder.begin() + static_cast<std::ptrdiff_t>(End),
			ByPlace);
		SplitTriangles(Centres, InOutOrder, Begin, Middle, OutParts);
		SplitTriangles(Centres, InOutOrder, Middle, End, OutParts);
	}

	/**
	 * Adds Chrono's shapes of a shape of the engine to a collision model, each with the shape's material, and returns
	 * them: one for a box and a ball, three for a capsule, and one for a mesh, which Chrono makes a shape of each of
	 * its triangles of.
	 */
	std::vector<std::shared_ptr<chrono::ChCollisionShape>> AddCollisionShapes(
		chrono::ChCollisionModel& Model, const FPhysicsShape& Shape)
	{
		const std::shared_ptr<chrono::ChContactMaterialNSC> Material = MakeMaterial(Shape);
		const chrono::ChVector3d Offset = FChronoConversions::ToChronoVector(Shape.Offset);
		std::vector<std::shared_ptr<chrono::ChCollisionShape>> Added;
		switch (Shape.Kind)
		{
			case EPhysicsShapeKind::Box:
			{
				// Whole lengths along X, Y and Z, in that order, in double precision, in which twice a half extent of
				// the largest single-precision numbers is still finite. Never a ChBox made of three lengths, whose
				// constructor takes the third for X.
				const FVector Lengths = FVector(Shape.HalfExtents) * 2.0;
				Added.push_back(
					chrono_types::make_shared<chrono::ChCollisionShapeBox>(Material, Lengths.x, Lengths.y, Lengths.z));
				Model.AddShape(Added.back(), chrono::ChFramed(Offset));
				break;
			}
			case EPhysicsShapeKind::Sphere:
				Added.push_back(chrono_types::make_shared<chrono::ChCollisionShapeSphere>(Material, Shape.Radius));
				Model.AddShape(Added.back(), chrono::ChFramed(Offset));
				break;
			case EPhysicsShapeKind::Capsule:
			{
				// Two balls and the cylinder between them, never Chrono's capsule: Chrono's algorithm for a capsule
				// against a box takes a capsule to lie along the Y axis of its frame, and every other algorithm along
				// Z, which Chrono makes it along (D-126).
				const chrono::ChVector3d HalfStraight(0.0, Shape.Height / 2.0, 0.0);
				for (const chrono::ChVector3d& End : {Offset - HalfStraight, Offset + HalfStraight})
				{
					Added.push_back(chrono_types::make_shared<chrono::ChCollisionShapeSphere>(Material, Shape.Radius));
					Model.AddShape(Added.back(), chrono::ChFramed(End));
				}
				// Chrono's cylinder lies along the Z axis of its frame, which is turned onto the body's Y axis.
				Added.push_back(
					chrono_types::make_shared<chrono::ChCollisionShapeCylinder>(Material, Shape.Radius, Shape.Height));
				Model.AddShape(Added.back(), chrono::ChFramed(Offset, chrono::QuatFromAngleX(-chrono::CH_PI_2)));
				break;
			}
			case EPhysicsShapeKind::Mesh:
				// Its triangle shapes point into the corners, which the mesh shape keeps alive and unchanged with the
				// body.
				Added.push_back(chrono_types::make_shared<chrono::ChCollisionShapeTriangleMesh>(
					Material, MakeChronoMesh(Shape), false, false));
				Model.AddShape(Added.back(), chrono::ChFramed());
				break;
			default:
				WW_CHECKF(false, "ChronoPhysics makes no shape of the kind {}", static_cast<int32>(Shape.Kind));
				break;
		}
		return Added;
	}

	/**
	 * Returns whether a shape that Chrono's collision system names is one of a body's triggers: the shape itself, or
	 * for a triangle of a mesh, the mesh that it belongs to.
	 */
	bool IsTrigger(
		const std::vector<const chrono::ChCollisionShape*>& TriggerShapes, const chrono::ChCollisionShape* Shape)
	{
		return std::ranges::find(TriggerShapes, Shape) != TriggerShapes.end() ||
			(Shape->GetParentShape() != nullptr &&
				std::ranges::find(TriggerShapes, Shape->GetParentShape()) != TriggerShapes.end());
	}

	/**
	 * Chrono's narrowphase callback, which asks a function whether to keep each contact that the collision system
	 * finds.
	 */
	class FNarrowphaseCallback final : public chrono::ChCollisionSystem::NarrowphaseCallback
	{
	public:
		explicit FNarrowphaseCallback(std::function<bool(const chrono::ChCollisionInfo&)> InAccept)
			: Accept(std::move(InAccept))
		{
		}

		bool OnNarrowphase(chrono::ChCollisionInfo& Info) override
		{
			return Accept(Info);
		}

	private:
		std::function<bool(const chrono::ChCollisionInfo&)> Accept;
	};

	/**
	 * Chrono's custom collision callback, which calls a function once the collision system has given the contact
	 * container every contact that it kept of a sub-step, before the solver sees them.
	 */
	class FCustomCollisionCallback final : public chrono::ChSystem::CustomCollisionCallback
	{
	public:
		explicit FCustomCollisionCallback(std::function<void()> InAdd)
			: Add(std::move(InAdd))
		{
		}

		void OnCustomCollision([[maybe_unused]] chrono::ChSystem* System) override
		{
			Add();
		}

	private:
		std::function<void()> Add;
	};

	/**
	 * What is noted of a contact of the contact container: its points, its normal from A to B, its distance and force.
	 */
	using FContactFunction = std::function<void(const chrono::ChVector3d& PointA,
		const chrono::ChVector3d& PointB,
		const chrono::ChVector3d& NormalFromAToB,
		double Distance,
		double NormalForce,
		const chrono::ChContactable* ContactableA,
		const chrono::ChContactable* ContactableB)>;

	/** Hands every contact of Chrono's contact container to a function. */
	class FContactReport final : public chrono::ChContactContainer::ReportContactCallback
	{
	public:
		explicit FContactReport(FContactFunction InNote)
			: Note(std::move(InNote))
		{
		}

		bool OnReportContact(const chrono::ChVector3d& PointA,
			const chrono::ChVector3d& PointB,
			const chrono::ChMatrix33<>& PlaneCoordinates,
			double Distance,
			[[maybe_unused]] double EffectiveRadius,
			const chrono::ChVector3d& ReactionForces,
			[[maybe_unused]] const chrono::ChVector3d& ReactionTorques,
			chrono::ChContactable* ContactableA,
			chrono::ChContactable* ContactableB,
			[[maybe_unused]] int ConstraintOffset) override
		{
			// The X axis of the contact's plane is its normal, and the first of its reaction forces is along it.
			Note(PointA, PointB, PlaneCoordinates.GetAxisX(), Distance, ReactionForces.x(), ContactableA, ContactableB);
			return true;
		}

	private:
		FContactFunction Note;
	};
}

FChronoPhysicsScene::FChronoPhysicsScene()
	: Ground(chrono_types::make_shared<chrono::ChBody>())
{
	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	// At the physics origin, unturned, and without shapes: the links of kinematic bodies measure from it.
	Ground->SetFixed(true);
	ChronoSystem.AddBody(Ground);
	ChronoSystem.GetCollisionSystem()->RegisterNarrowphaseCallback(chrono_types::make_shared<FNarrowphaseCallback>(
		[this](const chrono::ChCollisionInfo& Info) { return AcceptContact(Info); }));
	ChronoSystem.RegisterCustomCollisionCallback(
		chrono_types::make_shared<FCustomCollisionCallback>([this]() { AddMeshContacts(); }));
}

FChronoPhysicsScene::~FChronoPhysicsScene() = default;

int64 FChronoPhysicsScene::AddBody(const FPhysicsBodyDescription& Description)
{
	CheckDescription(Description);
	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	const std::shared_ptr<chrono::ChBodyAuxRef> ChronoBody = chrono_types::make_shared<chrono::ChBodyAuxRef>();
	FBody Body;
	Body.Motion = Description.Motion;
	Body.ChronoBody = ChronoBody;
	Body.Shapes = Description.Shapes;

	if (Description.Motion == EBodyMotion::Static)
	{
		// Chrono's solver leaves a fixed body where it is.
		ChronoBody->SetFixed(true);
	}
	else
	{
		const FPhysicsMassProperties& MassProperties = Description.MassProperties;
		const double MassScale = Description.Motion == EBodyMotion::Kinematic ? KinematicMassScale : 1.0;
		ChronoBody->SetMass(MassProperties.Mass * MassScale);
		ChronoBody->SetInertia(FChronoConversions::ToChronoInertia(MassProperties) * MassScale);
		// The centre of mass is placed against the reference frame, the body's origin, before the reference frame is
		// placed in the world, which then carries the centre of mass along.
		ChronoBody->SetFrameCOMToRef(chrono::ChFramed(FChronoConversions::ToChronoVector(MassProperties.CenterOfMass)));
		if (Description.Motion == EBodyMotion::Dynamic)
		{
			Body.ForceAccumulator = ChronoBody->AddAccumulator();
			if (MassProperties.Mass < LightestHeldMass && !bHasWarnedOfLightBody)
			{
				bHasWarnedOfLightBody = true;
				WW_LOG(LogPhysics,
					Warning,
					"A dynamic physics body of {} kg is lighter than {} kg, "
					"the lightest that ChronoPhysics is sure to hold up: "
					"Chrono drops the contact impulses that hold up a body far lighter, "
					"which may fall through what it rests on",
					MassProperties.Mass,
					LightestHeldMass);
			}
		}
	}
	ChronoBody->SetFrameRefToAbs(MakeFrame(Description.Location, Description.Rotation));

	// A model takes its envelope and margin from statics of the process, which every system's constructor sets, so
	// each model is given its own, before its shapes, a margin that its thinnest shape keeps an inside with.
	const std::shared_ptr<chrono::ChCollisionModel> Model = chrono_types::make_shared<chrono::ChCollisionModel>();
	Model->SetEnvelope(CollisionEnvelope);
	const float SafeMargin = FindSafeMargin(Description.Shapes);
	Model->SetSafeMargin(SafeMargin);
	Body.SafeMargin = SafeMargin;
	for (const FPhysicsShape& Shape : Description.Shapes)
	{
		const bool bIsSplitMesh = Shape.Kind == EPhysicsShapeKind::Mesh && !Shape.bIsTrigger &&
			Description.Motion == EBodyMotion::Static &&
			Shape.Indices.size() > static_cast<std::size_t>(MeshPartTriangleCount) * 3;
		if (bIsSplitMesh)
		{
			Body.Meshes.push_back(MakeSplitMesh(Shape, *ChronoBody));
			continue;
		}
		for (const std::shared_ptr<chrono::ChCollisionShape>& Added : AddCollisionShapes(*Model, Shape))
		{
			if (Shape.bIsTrigger)
			{
				Body.TriggerShapes.push_back(Added.get());
			}
			else if (Shape.Kind == EPhysicsShapeKind::Mesh)
			{
				// The mesh as one surface, worked out once, from the corners as Chrono has them.
				const std::shared_ptr<chrono::ChTriangleMeshConnected> Mesh =
					std::static_pointer_cast<chrono::ChTriangleMeshConnected>(
						std::static_pointer_cast<chrono::ChCollisionShapeTriangleMesh>(Added)->GetMesh());
				FBodyMesh BodyMesh{{FMeshPart{Added.get(), Mesh, {}, ChronoBody}}, MakeSurface(*Mesh, Shape)};
				Body.Meshes.push_back(std::move(BodyMesh));
			}
		}
	}
	// Bullet's world takes the family when the model is given to it, so it is set before.
	const FCollisionFamily Family = FindCollisionFamily(Description.Motion, !Body.TriggerShapes.empty());
	Model->SetFamilyGroup(Family.Group);
	Model->SetFamilyMask(Family.Mask);
	// A body collides only once it is told to. A model without shapes is kept out of the world of Bullet by Chrono
	// (ChCollisionSystemBullet::Add), and meets nothing.
	ChronoBody->AddCollisionModel(Model);
	ChronoBody->EnableCollision(true);

	ChronoSystem.AddBody(ChronoBody);
	// A system gives its collision system its bodies at its first step only, so a body that is made later is given to
	// it here. The first step binds every body again, which does nothing to one that is bound.
	ChronoSystem.GetCollisionSystem()->BindItem(ChronoBody);

	if (Description.Motion == EBodyMotion::Kinematic)
	{
		Body.Placement = FTransform{Description.Location, Description.Rotation, FVector3f(1.0f)};
		Body.PositionSetpoint = chrono_types::make_shared<chrono::ChFunctionPositionSetpoint>();
		Body.RotationSetpoint = chrono_types::make_shared<chrono::ChFunctionRotationSetpoint>();
		Body.PositionSetpoint->SetSetpointAndDerivatives(
			FChronoConversions::ToChronoVector(Description.Location), chrono::VNULL, chrono::VNULL);
		Body.RotationSetpoint->SetSetpointAndDerivatives(
			FChronoConversions::ToChronoQuaternion(Description.Rotation), chrono::VNULL, chrono::VNULL);
		// The link puts the body's origin, which is its reference frame as seen from its centre of mass, where the
		// setpoints say, measured from the ground, which is at the physics origin.
		Body.Link = chrono_types::make_shared<chrono::ChLinkMotionImposed>();
		Body.Link->Initialize(ChronoBody, Ground, true, ChronoBody->GetFrameRefToCOM(), chrono::ChFramed());
		Body.Link->SetPositionFunction(Body.PositionSetpoint);
		Body.Link->SetRotationFunction(Body.RotationSetpoint);
		ChronoSystem.AddLink(Body.Link);
	}

	++LastBody;
	BodyNumbers.emplace(static_cast<const chrono::ChContactable*>(ChronoBody.get()), LastBody);
	// Every part of a split mesh is the body to everything outside the scene.
	for (const FBodyMesh& Mesh : Body.Meshes)
	{
		for (const FMeshPart& Part : Mesh.Parts)
		{
			BodyNumbers.emplace(static_cast<const chrono::ChContactable*>(Part.ChronoBody.get()), LastBody);
		}
	}
	Bodies.emplace(LastBody, std::move(Body));
	return LastBody;
}

FChronoPhysicsScene::FBodyMesh FChronoPhysicsScene::MakeSplitMesh(
	const FPhysicsShape& Shape, const chrono::ChBodyAuxRef& ChronoBody)
{
	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	const std::shared_ptr<chrono::ChTriangleMeshConnected> Whole = MakeChronoMesh(Shape);
	const std::vector<chrono::ChVector3d>& WholeCorners = Whole->GetCoordsVertices();
	const std::vector<chrono::ChVector3i>& WholeTriangles = Whole->GetIndicesVertexes();
	FBodyMesh BodyMesh{{}, MakeSurface(*Whole, Shape)};

	std::vector<chrono::ChVector3d> Centres;
	Centres.reserve(WholeTriangles.size());
	for (const chrono::ChVector3i& Triangle : WholeTriangles)
	{
		Centres.push_back(
			(WholeCorners[static_cast<std::size_t>(Triangle[0])] + WholeCorners[static_cast<std::size_t>(Triangle[1])] +
				WholeCorners[static_cast<std::size_t>(Triangle[2])]) /
			3.0);
	}
	std::vector<int32> Order(WholeTriangles.size());
	std::iota(Order.begin(), Order.end(), 0);
	std::vector<std::size_t> PartEnds;
	SplitTriangles(Centres, Order, 0, Order.size(), PartEnds);

	// Which corner of the part's mesh each corner of the whole is, while the part is made.
	std::vector<int32> PartCorners(WholeCorners.size(), -1);
	std::size_t PartBegin = 0;
	for (const std::size_t PartEnd : PartEnds)
	{
		const std::shared_ptr<chrono::ChTriangleMeshConnected> Mesh =
			chrono_types::make_shared<chrono::ChTriangleMeshConnected>();
		FMeshPart Part;
		Part.Mesh = Mesh;
		for (std::size_t Index = PartBegin; Index < PartEnd; ++Index)
		{
			const chrono::ChVector3i& Triangle = WholeTriangles[static_cast<std::size_t>(Order[Index])];
			chrono::ChVector3i PartTriangle;
			for (uint32 Corner = 0; Corner < 3; ++Corner)
			{
				const std::size_t WholeCorner = static_cast<std::size_t>(Triangle[Corner]);
				if (PartCorners[WholeCorner] < 0)
				{
					PartCorners[WholeCorner] = static_cast<int32>(Part.WholeCorners.size());
					Part.WholeCorners.push_back(static_cast<uint32>(WholeCorner));
					Mesh->GetCoordsVertices().push_back(WholeCorners[WholeCorner]);
				}
				PartTriangle[Corner] = PartCorners[WholeCorner];
			}
			Mesh->GetIndicesVertexes().push_back(PartTriangle);
		}
		for (const uint32 WholeCorner : Part.WholeCorners)
		{
			PartCorners[WholeCorner] = -1;
		}
		PartBegin = PartEnd;

		// A fixed body at the place of the body, so that the part's corners are in the body's space as the whole's are.
		Part.ChronoBody = chrono_types::make_shared<chrono::ChBodyAuxRef>();
		Part.ChronoBody->SetFixed(true);
		Part.ChronoBody->SetFrameRefToAbs(ChronoBody.GetFrameRefToAbs());
		const std::shared_ptr<chrono::ChCollisionModel> Model = chrono_types::make_shared<chrono::ChCollisionModel>();
		Model->SetEnvelope(CollisionEnvelope);
		Model->SetSafeMargin(CollisionSafeMargin);
		const std::shared_ptr<chrono::ChCollisionShapeTriangleMesh> PartShape =
			chrono_types::make_shared<chrono::ChCollisionShapeTriangleMesh>(MakeMaterial(Shape), Mesh, false, false);
		Model->AddShape(PartShape, chrono::ChFramed());
		Part.Shape = PartShape.get();
		// A part has no trigger, and is never paired with another part, or another static body.
		const FCollisionFamily Family = FindCollisionFamily(EBodyMotion::Static, false);
		Model->SetFamilyGroup(Family.Group);
		Model->SetFamilyMask(Family.Mask);
		Part.ChronoBody->AddCollisionModel(Model);
		Part.ChronoBody->EnableCollision(true);
		ChronoSystem.AddBody(Part.ChronoBody);
		ChronoSystem.GetCollisionSystem()->BindItem(Part.ChronoBody);
		BodyMesh.Parts.push_back(std::move(Part));
	}
	return BodyMesh;
}

void FChronoPhysicsScene::RemoveBody(int64 Body)
{
	const FBody& Removed = FindBody(Body);
	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	// Chrono removes only what its system has, and checks that in Debug alone, so only a body of this scene is removed.
	if (Removed.Link != nullptr)
	{
		ChronoSystem.RemoveLink(Removed.Link);
	}
	// Takes the body's model out of the collision system as well, so nothing collides with it from now on.
	ChronoSystem.RemoveBody(Removed.ChronoBody);
	BodyNumbers.erase(static_cast<const chrono::ChContactable*>(Removed.ChronoBody.get()));
	// And the parts of its split meshes, each a Chrono body of its own.
	for (const FBodyMesh& Mesh : Removed.Meshes)
	{
		for (const FMeshPart& Part : Mesh.Parts)
		{
			if (Part.ChronoBody != Removed.ChronoBody)
			{
				ChronoSystem.RemoveBody(Part.ChronoBody);
				BodyNumbers.erase(static_cast<const chrono::ChContactable*>(Part.ChronoBody.get()));
			}
		}
	}
	Bodies.erase(Body);
}

void FChronoPhysicsScene::MoveBody(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	CheckPlacement(Location, Rotation);
	chrono::ChBodyAuxRef& ChronoBody = *Moved.ChronoBody;
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		// A kinematic body moves only along the way to its targets, from where it is put now.
		ChronoBody.SetFrameRefToAbs(MakeFrame(Location, Rotation));
		ChronoBody.SetPosDt(chrono::VNULL);
		ChronoBody.SetAngVelParent(chrono::VNULL);
		Moved.Placement = FTransform{Location, Rotation, FVector3f(1.0f)};
		return;
	}
	// Chrono keeps how a body turns as the rate at which its rotation changes, which a new rotation would turn too.
	const chrono::ChVector3d AngularVelocity = ChronoBody.GetAngVelParent();
	ChronoBody.SetFrameRefToAbs(MakeFrame(Location, Rotation));
	ChronoBody.SetAngVelParent(AngularVelocity);
	// The parts of a static body's split meshes are where the body is.
	for (const FBodyMesh& Mesh : Moved.Meshes)
	{
		for (const FMeshPart& Part : Mesh.Parts)
		{
			if (Part.ChronoBody != Moved.ChronoBody)
			{
				Part.ChronoBody->SetFrameRefToAbs(ChronoBody.GetFrameRefToAbs());
			}
		}
	}
}

void FChronoPhysicsScene::SetKinematicTarget(int64 Body, const FVector& Location, const FQuat& Rotation)
{
	FBody& Moved = FindBody(Body);
	CheckPlacement(Location, Rotation);
	if (Moved.Motion == EBodyMotion::Kinematic)
	{
		Moved.Target = FTransform{Location, Rotation, FVector3f(1.0f)};
	}
}

void FChronoPhysicsScene::AddForce(int64 Body, const FVector3f& Force)
{
	FBody& Pushed = FindBody(Body);
	CheckVector(Force);
	if (Pushed.Motion == EBodyMotion::Dynamic)
	{
		chrono::ChBodyAuxRef& ChronoBody = *Pushed.ChronoBody;
		// At the centre of mass, where a force turns nothing. Chrono adds what the accumulator holds to every sub-step
		// of the next step, until Step empties it.
		ChronoBody.AccumulateForce(
			Pushed.ForceAccumulator, FChronoConversions::ToChronoVector(Force), ChronoBody.GetPos(), bIsAlongBodyAxes);
	}
}

void FChronoPhysicsScene::AddImpulse(int64 Body, const FVector3f& Impulse)
{
	FBody& Pushed = FindBody(Body);
	CheckVector(Impulse);
	if (Pushed.Motion == EBodyMotion::Dynamic)
	{
		// Chrono has no impulses: a blow at the centre of mass changes its velocity by the impulse over the mass.
		chrono::ChBodyAuxRef& ChronoBody = *Pushed.ChronoBody;
		ChronoBody.SetPosDt(ChronoBody.GetPosDt() + FChronoConversions::ToChronoVector(Impulse) / ChronoBody.GetMass());
	}
}

void FChronoPhysicsScene::SetLinearVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	CheckVector(Velocity);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		// The velocity of the centre of mass, which is what Chrono's body is.
		Moved.ChronoBody->SetPosDt(FChronoConversions::ToChronoVector(Velocity));
	}
}

void FChronoPhysicsScene::SetAngularVelocity(int64 Body, const FVector3f& Velocity)
{
	FBody& Moved = FindBody(Body);
	CheckVector(Velocity);
	if (Moved.Motion == EBodyMotion::Dynamic)
	{
		Moved.ChronoBody->SetAngVelParent(FChronoConversions::ToChronoVector(Velocity));
	}
}

FPhysicsBodyState FChronoPhysicsScene::GetBodyState(int64 Body) const
{
	const chrono::ChBodyAuxRef& ChronoBody = *FindBody(Body).ChronoBody;
	// The reference frame is the body's origin; Chrono's body itself is its centre of mass.
	const chrono::ChFrameMoving<double>& Origin = ChronoBody.GetFrameRefToAbs();
	FPhysicsBodyState State;
	State.Location = FChronoConversions::ToLocation(Origin.GetPos());
	State.Rotation = FChronoConversions::ToQuat(Origin.GetRot());
	State.LinearVelocity = FChronoConversions::ToVector3f(ChronoBody.GetPosDt());
	State.AngularVelocity = FChronoConversions::ToVector3f(ChronoBody.GetAngVelParent());
	return State;
}

void FChronoPhysicsScene::Step(double Seconds, std::vector<FPhysicsContact>& OutContacts)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A physics step has to last a finite time above zero, not {}",
		Seconds);

	chrono::ChSystemNSC& ChronoSystem = System.GetSystem();
	Touches.clear();
	const std::shared_ptr<FContactReport> Report = chrono_types::make_shared<FContactReport>(
		[this](const chrono::ChVector3d& PointA,
			const chrono::ChVector3d& PointB,
			const chrono::ChVector3d& NormalFromAToB,
			double Distance,
			double NormalForce,
			const chrono::ChContactable* ContactableA,
			const chrono::ChContactable* ContactableB)
		{
			NoteContact(FChronoConversions::ToLocation(PointA),
				FChronoConversions::ToLocation(PointB),
				FChronoConversions::ToLocation(NormalFromAToB),
				Distance,
				NormalForce,
				ContactableA,
				ContactableB);
		});
	System.Step(
		Seconds,
		[this, Seconds, &ChronoSystem](int32 SubStepIndex, int32 SubStepCount)
		{
			SteerKinematicBodies(Seconds, SubStepIndex, SubStepCount);
			// Chrono brings its items up to date at the start of a sub-step only where there are contacts or it was
		    // told that something changed: the setpoints of the links change before every sub-step, and places and
		    // velocities may have been set since the last.
			ChronoSystem.ForceUpdate();
		},
		[&ChronoSystem, &Report]([[maybe_unused]] int32 SubStepIndex, [[maybe_unused]] int32 SubStepCount)
		{ ChronoSystem.GetContactContainer()->ReportAllContacts(Report); });

	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Motion == EBodyMotion::Dynamic)
		{
			// A force lasts one step, and Chrono never empties an accumulator by itself.
			Body.ChronoBody->EmptyAccumulator(Body.ForceAccumulator);
		}
		else if (Body.Motion == EBodyMotion::Kinematic && Body.Target.has_value())
		{
			// The target is reached, and stays the body's place until it is given another.
			Body.Placement = *Body.Target;
			Body.Target.reset();
		}
	}

	OutContacts.clear();
	for (const std::pair<const FTouchKey, FPhysicsContact>& Entry : Touches)
	{
		OutContacts.push_back(Entry.second);
	}
	Touches.clear();
}

std::optional<FPhysicsRayHit> FChronoPhysicsScene::RayCast(
	const FVector& Start, const FVector3f& Direction, double MaxDistance) const
{
	const bool bIsDirection = IsFinite(Direction) && std::abs(glm::length(Direction) - 1.0f) <= UnitLengthTolerance;
	WW_CHECKF(IsFinite(Start) && bIsDirection && IsAboveZero(MaxDistance),
		"A physics ray cannot begin at ({}, {}, {}), go along ({}, {}, {}) and reach {} metres: it has to begin at a "
		"finite place, go along a direction of unit length and reach a finite distance above zero",
		Start.x,
		Start.y,
		Start.z,
		Direction.x,
		Direction.y,
		Direction.z,
		MaxDistance);

	const chrono::ChVector3d WorldStart = FChronoConversions::ToChronoVector(Start);
	const chrono::ChVector3d WorldDirection = FChronoConversions::ToChronoVector(Direction).GetNormalized();
	std::optional<FPhysicsRayHit> Nearest;
	for (const std::pair<const int64, FBody>& Entry : Bodies)
	{
		// The shapes are met where the body is now, in its own space.
		const chrono::ChFrameMoving<double>& Origin = Entry.second.ChronoBody->GetFrameRefToAbs();
		const FVector LocalStart = FChronoConversions::ToLocation(Origin.TransformPointParentToLocal(WorldStart));
		const FVector LocalDirection =
			FChronoConversions::ToLocation(Origin.TransformDirectionParentToLocal(WorldDirection));
		for (const FPhysicsShape& Shape : Entry.second.Shapes)
		{
			// Only a hit that is nearer than the nearest so far counts, so a body of a lower number wins a tie.
			const double Reach = Nearest.has_value() ? Nearest->Distance : MaxDistance;
			FVector LocalNormal(0.0);
			const std::optional<double> Distance =
				FShapeRayCast::Intersect(Shape, LocalStart, LocalDirection, Reach, LocalNormal);
			if (Distance.has_value() && (!Nearest.has_value() || *Distance < Nearest->Distance))
			{
				FPhysicsRayHit Hit;
				Hit.Body = Entry.first;
				Hit.Distance = *Distance;
				Hit.Point = Start + FChronoConversions::ToLocation(WorldDirection) * *Distance;
				Hit.Normal = glm::normalize(FChronoConversions::ToVector3f(
					Origin.TransformDirectionLocalToParent(FChronoConversions::ToChronoVector(LocalNormal))));
				Nearest = Hit;
			}
		}
	}
	return Nearest;
}

FChronoPhysicsScene::FBody& FChronoPhysicsScene::FindBody(int64 Body)
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}

const FChronoPhysicsScene::FBody& FChronoPhysicsScene::FindBody(int64 Body) const
{
	const auto Found = Bodies.find(Body);
	WW_CHECKF(Found != Bodies.end(), "The physics scene has no body {}", Body);
	return Found->second;
}

std::optional<int64> FChronoPhysicsScene::FindBodyNumber(const chrono::ChContactable* Contactable) const
{
	const auto Found = BodyNumbers.find(Contactable);
	if (Found == BodyNumbers.end())
	{
		return std::nullopt;
	}
	return Found->second;
}

bool FChronoPhysicsScene::AcceptContact(const chrono::ChCollisionInfo& Info)
{
	const std::optional<int64> NumberA = FindBodyNumber(Info.modelA->GetContactable());
	const std::optional<int64> NumberB = FindBodyNumber(Info.modelB->GetContactable());
	// The collision system holds the models of the scene's bodies only: a body that is taken out takes its model out.
	WW_CHECKF(NumberA.has_value() && NumberB.has_value(),
		"Chrono's collision system found a contact of a body that the physics scene does not have");
	const FBody& BodyA = FindBody(*NumberA);
	const FBody& BodyB = FindBody(*NumberB);
	if (IsTrigger(BodyA.TriggerShapes, Info.shapeA) || IsTrigger(BodyB.TriggerShapes, Info.shapeB))
	{
		// The collision system also finds shapes up to an envelope apart, which do not touch yet.
		const bool bOverlaps = Info.distance <= 0.0;
		const bool bHasMover = BodyA.Motion != EBodyMotion::Static || BodyB.Motion != EBodyMotion::Static;
		if (bOverlaps && bHasMover)
		{
			NoteTouch(*NumberA,
				*NumberB,
				FChronoConversions::ToLocation(Info.vpA),
				FChronoConversions::ToLocation(Info.vpB),
				FChronoConversions::ToLocation(Info.vN),
				true);
		}
		return false;
	}
	// A kinematic body's link cannot give way, and a static body never moves: neither pushes the other (D-126).
	if (BodyA.Motion != EBodyMotion::Dynamic && BodyB.Motion != EBodyMotion::Dynamic)
	{
		return false;
	}

	// A dynamic body has no mesh, so at most one of the two shapes is a triangle of one.
	const FMeshPart* Part = nullptr;
	if (const FBodyMesh* const MeshA = FindBodyMesh(BodyA, Info.shapeA, Part))
	{
		GatherMeshContact(Info, *NumberB, *NumberA, BodyA, *MeshA, *Part);
		return false;
	}
	if (const FBodyMesh* const MeshB = FindBodyMesh(BodyB, Info.shapeB, Part))
	{
		GatherMeshContact(Info, *NumberA, *NumberB, BodyB, *MeshB, *Part);
		return false;
	}
	return true;
}

const FChronoPhysicsScene::FBodyMesh* FChronoPhysicsScene::FindBodyMesh(
	const FBody& Body, const chrono::ChCollisionShape* Shape, const FMeshPart*& OutPart)
{
	if (Shape->GetType() != chrono::ChCollisionShape::Type::MESHTRIANGLE)
	{
		return nullptr;
	}
	for (const FBodyMesh& Mesh : Body.Meshes)
	{
		const auto Found = std::ranges::find_if(
			Mesh.Parts, [Shape](const FMeshPart& Part) { return Part.Shape == Shape->GetParentShape(); });
		if (Found != Mesh.Parts.end())
		{
			OutPart = &*Found;
			return &Mesh;
		}
	}
	// Every triangle that the collision system names belongs to a mesh of its body, as the scene made it.
	WW_CHECKF(false, "Chrono's collision system found a triangle of no mesh of its body");
	return nullptr;
}

void FChronoPhysicsScene::GatherMeshContact(const chrono::ChCollisionInfo& Info,
	int64 OtherBody,
	int64 MeshBodyNumber,
	const FBody& MeshBody,
	const FBodyMesh& Mesh,
	const FMeshPart& Part)
{
	const bool bIsMeshA = Info.modelA->GetContactable() == Part.ChronoBody.get();
	// Turned round where the mesh is A, so that every contact of the mesh is from the other body toward the mesh.
	chrono::ChCollisionInfo Contact(Info, bIsMeshA);
	const chrono::ChCollisionShapeMeshTriangle* const Triangle =
		static_cast<const chrono::ChCollisionShapeMeshTriangle*>(Contact.shapeB);
	// Chrono's triangle points at its corners in the part's list, in the order of the triangle's indices, and a part
	// that is not the whole mesh knows which corner of the whole each of its own is.
	const chrono::ChVector3d* const PartCorners = Part.Mesh->GetCoordsVertices().data();
	const auto FindWholeCorner = [&Part, PartCorners](const chrono::ChVector3d* Corner)
	{
		const uint32 Index = static_cast<uint32>(Corner - PartCorners);
		return Part.WholeCorners.empty() ? Index : Part.WholeCorners[Index];
	};
	const std::optional<int32> Number = Mesh.Surface.FindTriangle(
		FindWholeCorner(Triangle->V1), FindWholeCorner(Triangle->V2), FindWholeCorner(Triangle->V3));
	WW_CHECKF(Number.has_value(), "Chrono's collision system found a triangle that its mesh does not have");
	// A triangle without an area is no part of the surface, and has no plane for a box's corners to be over: Chrono
	// gives its points, and would give corners on it, a normal of (1, 0, 0) for its normal of zero
	// (ChVector3::GetDirectionAxesAsX), which pushes what touches it along X. The engine gives the scene none (D-126).
	const FVector& TriangleNormal = Mesh.Surface.GetNormal(*Number);
	if (TriangleNormal == FVector(0.0))
	{
		return;
	}

	// The surface is in the space of the body, whose origin is its reference frame, where every part of it is too.
	const chrono::ChFrameMoving<double>& Frame = MeshBody.ChronoBody->GetFrameRefToAbs();
	const chrono::ChVector3d Point = Frame.TransformPointParentToLocal(Contact.vpB);
	const FVector Normal = FChronoConversions::ToLocation(Frame.TransformDirectionParentToLocal(-Contact.vN));
	// The middle of the shape that touches the triangle, which says which side of the surface it is on.
	const std::vector<chrono::ChCollisionShapeInstance>& Instances = Contact.modelA->GetShapeInstances();
	const auto Instance = std::ranges::find_if(Instances,
		[&Contact](const chrono::ChCollisionShapeInstance& Each) { return Each.shape.get() == Contact.shapeA; });
	WW_CHECKF(Instance != Instances.end(), "Chrono's collision system found a contact of a shape that its model lacks");
	const chrono::ChVector3d ShapeMiddle =
		Contact.modelA->GetContactable()->GetCollisionModelFrame().TransformPointLocalToParent(
			Instance->frame.GetPos());
	const FVector LocalPoint = FChronoConversions::ToLocation(Point);
	const FVector LocalMiddle = FChronoConversions::ToLocation(Frame.TransformPointParentToLocal(ShapeMiddle));
	const FVector Mended = Mesh.Surface.MendNormal(*Number, LocalPoint, Normal, LocalMiddle);
	// How far the box can move sideways to leave the triangle, by what Bullet found: below zero by how far one shape
	// must move to leave the other, where that way leans from the triangle's normal by more than the angle of
	// SidewaysCosine, and no bound where it goes out through the triangle's plane, as of a body that has gone through a
	// mesh at one end.
	const bool bIsFoundSideways = std::abs(glm::dot(Normal, TriangleNormal)) < SidewaysCosine;
	const double SidewaysDistance = bIsFoundSideways ? Contact.distance : std::numeric_limits<double>::infinity();
	if (Mended != Normal)
	{
		Contact.vN = -Frame.TransformDirectionLocalToParent(FChronoConversions::ToChronoVector(Mended));
		// The points stay on the two shapes, and how far apart they are is measured along the new normal.
		Contact.distance = (Contact.vpB - Contact.vpA).Dot(Contact.vN);
	}

	const std::size_t MeshIndex = static_cast<std::size_t>(&Mesh - MeshBody.Meshes.data());
	const FMeshContactKey Key(OtherBody, MeshBodyNumber, MeshIndex);
	GatheredMeshContacts.push_back(Contact);
	GatheredMeshContactKeys.push_back(Key);
	GatheredCornerPairs.push_back(NoCornerPair);
	if (Contact.shapeA->GetType() != chrono::ChCollisionShape::Type::BOX)
	{
		return;
	}
	// Bullet reports the points of one box and one triangle one after another, the one that it found and those that
	// it found by turning the box a little: the corners are gathered with the first, and are wanted no deeper than the
	// deepest of them that leans sideways. Bullet keeps the points of each pair of shapes of two bodies in a manifold
	// of their own, and Chrono reports a manifold's points together (ChCollisionSystemBullet::ReportContacts).
	const std::pair<const chrono::ChCollisionShape*, const chrono::ChCollisionShape*> Shapes = {
		Contact.shapeA, Contact.shapeB};
	if (Shapes == LastCorneredShapes)
	{
		CorneredPairDistances.back() = std::min(CorneredPairDistances.back(), SidewaysDistance);
		return;
	}
	LastCorneredShapes = Shapes;
	CorneredPairDistances.push_back(SidewaysDistance);
	const double SideSign = Mesh.Surface.FindSide(*Number, LocalPoint, LocalMiddle) == EMeshSide::Front ? 1.0 : -1.0;
	const FVector SideNormal = FChronoConversions::ToLocation(
		Frame.TransformDirectionLocalToParent(FChronoConversions::ToChronoVector(TriangleNormal * SideSign)));
	GatherBoxCorners(Contact,
		Key,
		static_cast<int32>(CorneredPairDistances.size() - 1),
		*Instance,
		FindBody(OtherBody).SafeMargin,
		SideNormal,
		Part);
}

void FChronoPhysicsScene::GatherBoxCorners(const chrono::ChCollisionInfo& Contact,
	const FMeshContactKey& Key,
	int32 CornerPair,
	const chrono::ChCollisionShapeInstance& Instance,
	double SafeMargin,
	const FVector& Normal,
	const FMeshPart& Part)
{
	const chrono::ChFrame<double> BoxFrame =
		Contact.modelA->GetContactable()->GetCollisionModelFrame().TransformLocalToParent(Instance.frame);
	const chrono::ChCollisionShapeMeshTriangle* const Triangle =
		static_cast<const chrono::ChCollisionShapeMeshTriangle*>(Contact.shapeB);
	const chrono::ChFrameMoving<double>& PartFrame = Part.ChronoBody->GetFrameRefToAbs();
	const std::array<chrono::ChVector3d, 3> Corners = {PartFrame.TransformPointLocalToParent(*Triangle->V1),
		PartFrame.TransformPointLocalToParent(*Triangle->V2),
		PartFrame.TransformPointLocalToParent(*Triangle->V3)};
	const chrono::ChVector3d Side = FChronoConversions::ToChronoVector(Normal);
	// Whether a point of the triangle's plane is over the triangle: inside each of its edges, or on one, seen from the
	// side, along which its corners run counter-clockwise from the front and clockwise from the back.
	const auto IsOverTriangle = [&Corners, &Side](const chrono::ChVector3d& Foot)
	{
		double Turn = 0.0;
		for (std::size_t Edge = 0; Edge < 3; ++Edge)
		{
			const double EdgeTurn = (Corners[(Edge + 1) % 3] - Corners[Edge]).Cross(Foot - Corners[Edge]).Dot(Side);
			if (EdgeTurn != 0.0 && Turn != 0.0 && (EdgeTurn > 0.0) != (Turn > 0.0))
			{
				return false;
			}
			Turn = EdgeTurn != 0.0 ? EdgeTurn : Turn;
		}
		return true;
	};

	const chrono::ChVector3d HalfLengths =
		static_cast<const chrono::ChCollisionShapeBox*>(Contact.shapeA)->GetHalflengths();
	const chrono::ChVector3d Core(std::max(HalfLengths.x() - SafeMargin, 0.0),
		std::max(HalfLengths.y() - SafeMargin, 0.0),
		std::max(HalfLengths.z() - SafeMargin, 0.0));
	const double Reach = static_cast<double>(Contact.modelA->GetEnvelope()) + Contact.modelB->GetEnvelope();
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const chrono::ChVector3d Local((Corner & 1) != 0 ? Core.x() : -Core.x(),
			(Corner & 2) != 0 ? Core.y() : -Core.y(),
			(Corner & 4) != 0 ? Core.z() : -Core.z());
		// The point of the box as Bullet rounds it that is nearest the plane: the corner of its core, moved by the
		// margin toward the plane. The sharp corner of the box would be further out than any point of Bullet's box.
		const chrono::ChVector3d Point = BoxFrame.TransformPointLocalToParent(Local) - Side * SafeMargin;
		const double Distance = (Point - Corners[0]).Dot(Side);
		const chrono::ChVector3d Foot = Point - Side * Distance;
		if (Distance > Reach || !IsOverTriangle(Foot))
		{
			continue;
		}
		chrono::ChCollisionInfo CornerContact(Contact);
		CornerContact.vpA = Point;
		CornerContact.vpB = Foot;
		CornerContact.vN = -Side;
		CornerContact.distance = Distance;
		// Chrono keeps what a contact solved in the cache of the point that Bullet found, which a corner has none of.
		CornerContact.reaction_cache = nullptr;
		GatheredMeshContacts.push_back(CornerContact);
		GatheredMeshContactKeys.push_back(Key);
		GatheredCornerPairs.push_back(CornerPair);
	}
}

void FChronoPhysicsScene::AddMeshContacts()
{
	MeshContactOrder.resize(GatheredMeshContacts.size());
	std::iota(MeshContactOrder.begin(), MeshContactOrder.end(), std::size_t{0});
	std::ranges::sort(MeshContactOrder,
		[this](std::size_t First, std::size_t Second) {
			return std::tie(GatheredMeshContactKeys[First], First) < std::tie(GatheredMeshContactKeys[Second], Second);
		});

	chrono::ChContactContainer& Container = *System.GetSystem().GetContactContainer();
	std::size_t PairStart = 0;
	while (PairStart < MeshContactOrder.size())
	{
		const FMeshContactKey& Key = GatheredMeshContactKeys[MeshContactOrder[PairStart]];
		std::size_t PairEnd = PairStart;
		WeighedMeshContacts.clear();
		WeighedMeshContactOrder.clear();
		while (PairEnd < MeshContactOrder.size() && GatheredMeshContactKeys[MeshContactOrder[PairEnd]] == Key)
		{
			++PairEnd;
		}
		// Every point that Bullet found, and the corners of boxes that are wanted, in the order in which they were
		// found.
		for (std::size_t Place = PairStart; Place < PairEnd; ++Place)
		{
			const std::size_t Gathered = MeshContactOrder[Place];
			const int32 CornerPair = GatheredCornerPairs[Gathered];
			const chrono::ChCollisionInfo& Contact = GatheredMeshContacts[Gathered];
			if (CornerPair != NoCornerPair &&
				!IsCornerWanted(Contact, CorneredPairDistances[static_cast<std::size_t>(CornerPair)]))
			{
				continue;
			}
			WeighedMeshContacts.push_back(
				FMeshContact{FChronoConversions::ToLocation((Contact.vpA + Contact.vpB) * 0.5),
					FChronoConversions::ToLocation(Contact.vN),
					Contact.distance});
			WeighedMeshContactOrder.push_back(Place);
		}

		for (const int32 Index : FMeshContactChoice::Choose(WeighedMeshContacts))
		{
			Container.AddContact(
				GatheredMeshContacts[MeshContactOrder[WeighedMeshContactOrder[static_cast<std::size_t>(Index)]]]);
		}
		PairStart = PairEnd;
	}
	GatheredMeshContacts.clear();
	GatheredMeshContactKeys.clear();
	GatheredCornerPairs.clear();
	CorneredPairDistances.clear();
	LastCorneredShapes = {nullptr, nullptr};
}

bool FChronoPhysicsScene::IsCornerWanted(const chrono::ChCollisionInfo& Corner, double PairDistance) const
{
	// A corner deeper behind the triangle's plane than the box can move sideways to leave the triangle is past the
	// triangle's edge, as the top corners of a box pushed into the riser of a step are below the step's top, beside
	// it: given, it would lift the box by the height of the step.
	const bool bHasSidewaysWay = PairDistance != std::numeric_limits<double>::infinity();
	if (bHasSidewaysWay && Corner.distance < PairDistance - FMeshContactChoice::TouchDistance)
	{
		return false;
	}
	// A corner of a box over an edge or a corner of the triangles of a flat part of the mesh is over each of them, and
	// Bullet may have found it too: it is one contact, the first of them. Given twice, the solver pushes the corner
	// twice as hard there as at the box's other corners, and a small box creeps across the mesh.
	return std::ranges::none_of(WeighedMeshContactOrder,
		[this, &Corner](std::size_t Weighed)
		{
			const chrono::ChCollisionInfo& Earlier = GatheredMeshContacts[MeshContactOrder[Weighed]];
			return Earlier.shapeA == Corner.shapeA &&
				(Earlier.vpA - Corner.vpA).Length2() <=
				FMeshContactChoice::TouchDistance * FMeshContactChoice::TouchDistance &&
				Earlier.vN.Dot(Corner.vN) >= FMeshContactChoice::GroupCosine;
		});
}

int32 FChronoPhysicsScene::GetSolverContactCount() const
{
	return static_cast<int32>(System.GetSystem().GetContactContainer()->GetNumContacts());
}

const FChronoCollisionStatistics& FChronoPhysicsScene::GetCollisionStatistics() const
{
	return System.GetCollisionStatistics();
}

void FChronoPhysicsScene::NoteContact(const FVector& PointA,
	const FVector& PointB,
	const FVector& NormalFromAToB,
	double Distance,
	double NormalForce,
	const chrono::ChContactable* ContactableA,
	const chrono::ChContactable* ContactableB)
{
	const std::optional<int64> NumberA = FindBodyNumber(ContactableA);
	const std::optional<int64> NumberB = FindBodyNumber(ContactableB);
	// The contacts of a sub-step are found at its start, of the bodies that the scene had all through it.
	WW_CHECKF(NumberA.has_value() && NumberB.has_value(),
		"Chrono's contact container holds a contact of a body that the physics scene does not have");
	if (Distance <= TouchDistance || NormalForce != 0.0)
	{
		NoteTouch(*NumberA, *NumberB, PointA, PointB, NormalFromAToB, false);
	}
}

void FChronoPhysicsScene::NoteTouch(int64 BodyA,
	int64 BodyB,
	const FVector& PointA,
	const FVector& PointB,
	const FVector& NormalFromAToB,
	bool bInvolvesTrigger)
{
	WW_CHECKF(BodyA != BodyB, "Chrono found a contact of the physics body {} with itself", BodyA);
	const bool bIsAFirst = BodyA < BodyB;
	const FTouchKey Key{std::min(BodyA, BodyB), std::max(BodyA, BodyB), bInvolvesTrigger};
	FPhysicsContact Contact;
	Contact.FirstBody = std::get<0>(Key);
	Contact.SecondBody = std::get<1>(Key);
	Contact.Point = (PointA + PointB) * 0.5;
	// The second body pushes the first away from itself, against the normal that goes from the first to the second.
	const FVector FromFirst = bIsAFirst ? NormalFromAToB : -NormalFromAToB;
	Contact.Normal = glm::normalize(FVector3f(-FromFirst));
	Contact.bInvolvesTrigger = bInvolvesTrigger;
	// The first contact noted of a pair in a step stays its contact.
	Touches.try_emplace(Key, Contact);
}

void FChronoPhysicsScene::SteerKinematicBodies(double Seconds, int32 SubStepIndex, int32 SubStepCount)
{
	const double Fraction = static_cast<double>(SubStepIndex) / static_cast<double>(SubStepCount);
	for (std::pair<const int64, FBody>& Entry : Bodies)
	{
		FBody& Body = Entry.second;
		if (Body.Motion != EBodyMotion::Kinematic)
		{
			continue;
		}
		// Evenly from where the body was to be at the start of the step to its target, along a straight line and
		// turning about one axis, so that the body is where the sub-step starts and moves as fast as the whole way.
		const FTransform& From = Body.Placement;
		const FTransform& To = Body.Target.has_value() ? *Body.Target : Body.Placement;
		const chrono::ChVector3d FromLocation = FChronoConversions::ToChronoVector(From.Location);
		const chrono::ChVector3d Way = FChronoConversions::ToChronoVector(To.Location) - FromLocation;
		const chrono::ChQuaterniond FromRotation = FChronoConversions::ToChronoQuaternion(From.Rotation);
		chrono::ChQuaterniond Turn = FChronoConversions::ToChronoQuaternion(To.Rotation) * FromRotation.GetConjugate();
		// The shorter of the two ways round.
		if (Turn.e0() < 0.0)
		{
			Turn = -Turn;
		}
		const chrono::ChVector3d TurnVector = Turn.GetRotVec();
		const chrono::ChQuaterniond Rotation = chrono::QuatFromRotVec(TurnVector * Fraction) * FromRotation;
		Body.PositionSetpoint->SetSetpointAndDerivatives(FromLocation + Way * Fraction, Way / Seconds, chrono::VNULL);
		// The angular velocity of the setpoint is along the axes of the turned body.
		Body.RotationSetpoint->SetSetpointAndDerivatives(
			Rotation, Rotation.RotateBack(TurnVector / Seconds), chrono::VNULL);
	}
}
