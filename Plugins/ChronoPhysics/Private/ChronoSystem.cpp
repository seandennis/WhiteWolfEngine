#include "ChronoSystem.h"

#include "ChronoCollisionStatistics.h"
#include "ChronoIslandSolver.h"

#include <chrono/collision/bullet/BulletCollision/BroadphaseCollision/cbtBroadphaseProxy.h>
#include <chrono/collision/bullet/BulletCollision/CollisionDispatch/cbtCollisionConfiguration.h>
#include <chrono/collision/bullet/BulletCollision/CollisionDispatch/cbtCollisionDispatcher.h>
#include <chrono/collision/bullet/BulletCollision/CollisionDispatch/cbtCollisionObject.h>
#include <chrono/collision/bullet/BulletCollision/CollisionDispatch/cbtCollisionWorld.h>
#include <chrono/collision/bullet/BulletCollision/CollisionDispatch/cbtConvexConvexAlgorithm.h>
#include <chrono/collision/bullet/BulletCollision/CollisionShapes/cbtBoxShape.h>
#include <chrono/collision/bullet/BulletCollision/CollisionShapes/cbtCollisionShape.h>
#include <chrono/collision/bullet/BulletCollision/CollisionShapes/cbtCompoundShape.h>
#include <chrono/collision/bullet/ChCollisionSystemBullet.h>
#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/physics/ChSystemNSC.h>
#include <chrono/timestepper/ChTimestepper.h>

#include <cmath>
#include <limits>
#include <memory>

namespace
{
	/** Gravity, in m/s^2, down the world's Y axis. */
	constexpr double GravityAcceleration = 9.81;

	/** The speed of approach below which a contact does not bounce, as Chrono's documentation suggests, in m/s. */
	constexpr double MinBounceSpeed = 0.15;

	/** The fastest that the solver pushes bodies apart that have sunk into each other, Chrono's default, in m/s. */
	constexpr double MaxPenetrationRecoverySpeed = 0.6;

	/**
	 * How many times the Barzilai-Borwein solver goes over the contacts in each sub-step at most: Chrono's default,
	 * with which stacks and a tower of ten boxes rest and a tonne rests on a kilogram (D-125).
	 */
	constexpr int32 SolverIterations = 50;

	/**
	 * The share of the residual that a sub-step began with at which the Barzilai-Borwein solver stops before its last
	 * iteration. Bodies that rest apart reach it within a few, so that 400 crates resting on a floor cost a fifth of
	 * what they cost without it, and bodies that press on each other never do, so that a stack is solved as closely as
	 * with a tolerance of 0 (D-125).
	 */
	constexpr double SolverTolerance = 1.0e-6;

	/**
	 * How many of its last answers the Barzilai-Borwein solver compares a new one with before it takes it: Chrono's
	 * default, with which it was measured (D-125).
	 */
	constexpr int32 SolverLineSearchSteps = 10;

	/**
	 * How many times the Barzilai-Borwein solver shortens a step that is no better than its last answers: Chrono's
	 * default, with which it was measured (D-125).
	 */
	constexpr int32 SolverBacktraceSteps = 3;

	/**
	 * How many times Bullet turns a box a little against a triangle of a mesh, each time about another axis, to find
	 * more points where the two touch. It does so only while it knows of fewer than three points of the two, Bullet's
	 * own threshold, which a box that rests on a triangle reaches (cbtConvexConvexAlgorithm::processCollision); four
	 * held crates on a mesh of two triangles still, and fewer let them wander (D-125).
	 */
	constexpr int32 BoxOnMeshPerturbationIterations = 4;

	/**
	 * The half diagonal of the core of the smallest box that gives its body more points on a mesh, the box less its
	 * safe margin, in metres: that of a cube of about 1.5 centimetres. Given them, cubes of 7.5 millimetres and smaller
	 * were thrown up and fell through a mesh on which they rest without them, and one of 8 millimetres held (D-125).
	 */
	constexpr double SmallestHeldBoxCoreRadius = 0.01;

	/** The bit of what is known of a body that says that it has a box whose core is SmallestHeldBoxCoreRadius or more.
	 */
	constexpr int HeldBoxFact = 1;

	/** The bit of what is known of a body that says that it has a triangle of a mesh. */
	constexpr int TriangleFact = 2;

	/**
	 * Returns what the near callback asks of a body whose shape of Bullet this is, which may be a compound of shapes:
	 * HeldBoxFact where it has a box whose core, the box less its safe margin, has a half diagonal no smaller than
	 * SmallestHeldBoxCoreRadius, and TriangleFact where it has a triangle of a mesh, or neither.
	 *
	 * @param Shape The shape of the body.
	 * @param InOutLookedAt Counts every shape that is looked at, the compound and its children.
	 */
	int FindBodyFacts(const cbtCollisionShape& Shape, int64& InOutLookedAt)
	{
		++InOutLookedAt;
		switch (Shape.getShapeType())
		{
			case BOX_SHAPE_PROXYTYPE:
			{
				const double CoreRadius =
					static_cast<double>(static_cast<const cbtBoxShape&>(Shape).getHalfExtentsWithoutMargin().length());
				return CoreRadius >= SmallestHeldBoxCoreRadius ? HeldBoxFact : 0;
			}
			case CH_TRIANGLE_SHAPE_PROXYTYPE:
				return TriangleFact;
			case COMPOUND_SHAPE_PROXYTYPE:
			{
				const cbtCompoundShape& Compound = static_cast<const cbtCompoundShape&>(Shape);
				int Facts = 0;
				for (int32 Index = 0; Index < Compound.getNumChildShapes(); ++Index)
				{
					Facts |= FindBodyFacts(*Compound.getChildShape(Index), InOutLookedAt);
				}
				return Facts;
			}
			default:
				return 0;
		}
	}

	/**
	 * The collision configuration that the dispatcher of a system is given after it is made: Chrono's own, which it
	 * passes every question on to, and what the near callback of the system needs, as Bullet gives a near callback
	 * nothing but the dispatcher. A dispatcher asks its configuration for its algorithms and pools in its constructor
	 * only (Bullet's cbtCollisionDispatcher.cpp), so it can be given another afterwards.
	 */
	class FBoxOnMeshConfiguration final : public cbtCollisionConfiguration
	{
	public:
		/**
		 * Wraps Chrono's configuration of a dispatcher, whose near callback it keeps.
		 *
		 * @param InChronoConfiguration The configuration that Chrono made the dispatcher with, which outlives this.
		 * @param InOrdinaryNearCallback The near callback that the dispatcher was made with, Bullet's own.
		 * @param InStatistics What the near callback counts, which outlives this.
		 */
		FBoxOnMeshConfiguration(cbtCollisionConfiguration& InChronoConfiguration,
			cbtNearCallback InOrdinaryNearCallback,
			FChronoCollisionStatistics& InStatistics)
			: ChronoConfiguration(InChronoConfiguration)
			, OrdinaryNearCallback(InOrdinaryNearCallback)
			// Both are convex, so this is the algorithm that Bullet makes for every pair of convex shapes that has no
		    // algorithm of its own, which a box and Chrono's triangle have not (cbtDefaultCollisionConfiguration.cpp).
			, ConvexCreateFunc(*static_cast<cbtConvexConvexAlgorithm::CreateFunc*>(
				  InChronoConfiguration.getCollisionAlgorithmCreateFunc(
					  BOX_SHAPE_PROXYTYPE, CH_TRIANGLE_SHAPE_PROXYTYPE)))
			, Statistics(InStatistics)
		{
		}

		/** Returns Chrono's configuration's pool of the points where two shapes touch. */
		cbtPoolAllocator* getPersistentManifoldPool() override
		{
			return ChronoConfiguration.getPersistentManifoldPool();
		}

		/** Returns Chrono's configuration's pool of algorithms. */
		cbtPoolAllocator* getCollisionAlgorithmPool() override
		{
			return ChronoConfiguration.getCollisionAlgorithmPool();
		}

		/** Returns what Chrono's configuration makes the algorithm of two types of shape with. */
		cbtCollisionAlgorithmCreateFunc* getCollisionAlgorithmCreateFunc(int ProxyType0, int ProxyType1) override
		{
			return ChronoConfiguration.getCollisionAlgorithmCreateFunc(ProxyType0, ProxyType1);
		}

		/** Returns what Chrono's configuration makes the algorithm of the closest points of two types of shape with. */
		cbtCollisionAlgorithmCreateFunc* getClosestPointsAlgorithmCreateFunc(int ProxyType0, int ProxyType1) override
		{
			return ChronoConfiguration.getClosestPointsAlgorithmCreateFunc(ProxyType0, ProxyType1);
		}

		/** Returns Chrono's configuration, which the dispatcher was made with. */
		cbtCollisionConfiguration& GetChronoConfiguration() const
		{
			return ChronoConfiguration;
		}

		/** Returns the near callback that the dispatcher was made with. */
		cbtNearCallback GetOrdinaryNearCallback() const
		{
			return OrdinaryNearCallback;
		}

		/** Returns what makes the algorithm of two convex shapes, which reads its numbers as it makes one. */
		cbtConvexConvexAlgorithm::CreateFunc& GetConvexCreateFunc() const
		{
			return ConvexCreateFunc;
		}

		/** Returns what the near callback counts. */
		FChronoCollisionStatistics& GetStatistics() const
		{
			return Statistics;
		}

	private:
		/** Chrono's configuration, which the dispatcher was made with and Chrono deletes. */
		cbtCollisionConfiguration& ChronoConfiguration;

		/** The near callback that the dispatcher was made with. */
		cbtNearCallback OrdinaryNearCallback;

		/** What makes the algorithm of two convex shapes, which Chrono's configuration owns. */
		cbtConvexConvexAlgorithm::CreateFunc& ConvexCreateFunc;

		/** What the near callback counts, which the FChronoSystem of the dispatcher keeps. */
		FChronoCollisionStatistics& Statistics;
	};

	/**
	 * The near callback of a system's dispatcher, which hands a pair of bodies to the ordinary one, and where one body
	 * has a box of 1.5 centimetres or more and the other a triangle of a mesh, has the algorithms that are made for the
	 * pair meanwhile look for more points where a box touches a triangle: Bullet's algorithm finds one point of the two
	 * in a step, on which a crate on a mesh wanders and turns (D-125). Bullet makes the algorithms of a pair, and of
	 * the shapes of a compound, only from inside the near callback of the pair, and keeps them while the pair overlaps.
	 * Other pairs keep one point, as balls and capsules roll on one; given to every pair, the extra points made balls
	 * roll off and capsules topple, and given to bodies of smaller boxes, they threw them through the mesh. The other
	 * shapes of a body that has such a box, smaller boxes too, get them as well on a mesh, as the number is the
	 * algorithm's of every two convex shapes and Bullet makes those of the shapes of a compound in the near callback of
	 * its pair: a crate with a knob of a centimetre would otherwise wander as a crate without the points does. It is
	 * changed and put back within the call, on the one thread that steps the system, as Chrono is built without OpenMP
	 * and so with Bullet's serial dispatcher (D-124), and belongs to the configuration of one system, which no other
	 * system shares.
	 *
	 * What it asks of the two bodies was found once, when the collision system was given them (FBulletCollisionSystem),
	 * and kept with their objects of Bullet: looking through the shapes of the bodies of every pair in every sub-step
	 * went through every triangle of a mesh for each body near it.
	 */
	void HoldBoxesOnMeshes(cbtBroadphasePair& Pair, cbtCollisionDispatcher& Dispatcher, const cbtDispatcherInfo& Info)
	{
		// The configuration of every dispatcher that this is the near callback of is the plugin's own.
		const FBoxOnMeshConfiguration& Configuration =
			static_cast<const FBoxOnMeshConfiguration&>(*Dispatcher.getCollisionConfiguration());
		const int FirstFacts = static_cast<const cbtCollisionObject*>(Pair.m_pProxy0->m_clientObject)->getUserIndex();
		const int SecondFacts = static_cast<const cbtCollisionObject*>(Pair.m_pProxy1->m_clientObject)->getUserIndex();
		// Bullet's world has no object that the collision system was not given, and a user index of -1 is Bullet's own.
		WW_CHECKF(FirstFacts >= 0 && SecondFacts >= 0,
			"Bullet's broadphase paired a body that ChronoPhysics' collision system was not given");
		FChronoCollisionStatistics& Statistics = Configuration.GetStatistics();
		++Statistics.NarrowphasePairCount;
		const bool bIsHeldBoxOnMesh = ((FirstFacts & HeldBoxFact) != 0 && (SecondFacts & TriangleFact) != 0) ||
			((SecondFacts & HeldBoxFact) != 0 && (FirstFacts & TriangleFact) != 0);
		if (!bIsHeldBoxOnMesh)
		{
			Configuration.GetOrdinaryNearCallback()(Pair, Dispatcher, Info);
			return;
		}
		++Statistics.HeldBoxPairCount;
		cbtConvexConvexAlgorithm::CreateFunc& CreateFunc = Configuration.GetConvexCreateFunc();
		const int32 OrdinaryIterations = CreateFunc.m_numPerturbationIterations;
		CreateFunc.m_numPerturbationIterations = BoxOnMeshPerturbationIterations;
		Configuration.GetOrdinaryNearCallback()(Pair, Dispatcher, Info);
		CreateFunc.m_numPerturbationIterations = OrdinaryIterations;
	}

	/**
	 * Chrono's Bullet collision system, which deletes what that of Chrono 10.0.0 leaves behind, and holds boxes on
	 * meshes at several points.
	 *
	 * ChCollisionSystemBullet's constructor makes the algorithm of segment against segment with new and its destructor
	 * does not delete it (Chrono's ChCollisionSystemBullet.cpp, lines 92 and 111 to 129), so every system would leave a
	 * block of 16 bytes behind, which the leak report of a Debug build finds (D-018). The member is protected, which is
	 * what Chrono offers a subclass. It is set to null after it is deleted, so that a Chrono whose destructor deletes
	 * it too deletes nothing more. What makes this right is the pinned Chrono, which nothing else deletes it in: an
	 * update of Chrono reads those lines again (D-124).
	 *
	 * Its dispatcher, a protected member too, is given the near callback HoldBoxesOnMeshes and, for it, a configuration
	 * of its own, which the system keeps, and both are put back before Chrono destroys the dispatcher. Bullet's
	 * functions are not exported from Chrono's library: only what Bullet's headers define, and virtual functions, are
	 * called.
	 *
	 * What the near callback asks of a body is found in Add, once for each body, and kept in the user index of the
	 * body's object of Bullet, which neither Chrono nor its Bullet uses. Chrono makes a model's object of Bullet, with
	 * its shapes, only in Add (ChCollisionSystemBullet.cpp), which every way of giving the collision system a body
	 * comes to: its first step (ChCollisionSystem::BindAll), BindItem for a body made later, and enabling a body's
	 * collision. A body that is removed (ChSystem::RemoveBody, Remove, Clear) takes its object with it, and the model
	 * makes a new one if it comes back, so nothing that was found of a body outlives it or reaches another, whatever
	 * its address; and the one way back into Bullet's world that passes Add, a change of a model's family
	 * (ChCollisionModelBullet::OnFamilyChange), gives the world the same object back, shapes and all.
	 */
	class FBulletCollisionSystem final : public chrono::ChCollisionSystemBullet
	{
	public:
		/**
		 * Makes Chrono's collision system and gives its dispatcher the plugin's near callback and configuration.
		 *
		 * @param InStatistics What the collision system counts, which outlives it.
		 */
		explicit FBulletCollisionSystem(FChronoCollisionStatistics& InStatistics)
			: BoxOnMeshConfiguration(*bt_collision_configuration, bt_dispatcher->getNearCallback(), InStatistics)
			, Statistics(InStatistics)
		{
			bt_dispatcher->setCollisionConfiguration(&BoxOnMeshConfiguration);
			bt_dispatcher->setNearCallback(&HoldBoxesOnMeshes);
		}

		/** Gives the dispatcher back what Chrono made it with, and deletes what Chrono leaves behind. */
		~FBulletCollisionSystem() override
		{
			bt_dispatcher->setNearCallback(BoxOnMeshConfiguration.GetOrdinaryNearCallback());
			bt_dispatcher->setCollisionConfiguration(&BoxOnMeshConfiguration.GetChronoConfiguration());
			delete m_collision_seg_seg;
			m_collision_seg_seg = nullptr;
		}

		FBulletCollisionSystem(const FBulletCollisionSystem&) = delete;
		FBulletCollisionSystem& operator=(const FBulletCollisionSystem&) = delete;

		/** Gives Bullet's world a model's object, as Chrono does, and finds what the near callback asks of its body. */
		void Add(std::shared_ptr<chrono::ChCollisionModel> Model) override
		{
			const int ObjectCount = bt_collision_world->getNumCollisionObjects();
			chrono::ChCollisionSystemBullet::Add(Model);
			// Chrono's Add puts a new object at the end of the world's objects (cbtCollisionWorld::addCollisionObject),
			// and none for a model that it was given before, or one without shapes, which meets nothing.
			if (bt_collision_world->getNumCollisionObjects() == ObjectCount)
			{
				return;
			}
			WW_CHECK(bt_collision_world->getNumCollisionObjects() == ObjectCount + 1);
			cbtCollisionObject& Object = *bt_collision_world->getCollisionObjectArray()[ObjectCount];
			Object.setUserIndex(FindBodyFacts(*Object.getCollisionShape(), Statistics.JudgedShapeCount));
		}

		/** Finds the contacts of the bodies, counting the pairs of the sub-step anew. */
		void Run() override
		{
			Statistics.NarrowphasePairCount = 0;
			Statistics.HeldBoxPairCount = 0;
			chrono::ChCollisionSystemBullet::Run();
		}

	private:
		/** The configuration that the dispatcher is given, with what its near callback needs. */
		FBoxOnMeshConfiguration BoxOnMeshConfiguration;

		/** What the collision system counts, which the FChronoSystem that it belongs to keeps. */
		FChronoCollisionStatistics& Statistics;
	};
}

FChronoSystem::FChronoSystem()
	: System(std::make_unique<chrono::ChSystemNSC>())
{
	// A system has no collision system until it is given one, and without one nothing collides.
	System->SetCollisionSystem(chrono_types::make_shared<FBulletCollisionSystem>(CollisionStatistics));
	System->SetGravitationalAcceleration(chrono::ChVector3d(0.0, -GravityAcceleration, 0.0));
	// Chrono's defaults; with OpenMP compiled out, the numbers for collision and Eigen reach functions that do nothing.
	System->SetNumThreads(1, 1, 1);
	// Set as an object, never with the deprecated SetSolverType, which writes to standard output when it is misused.
	// Barzilai-Borwein, not Chrono's default PSOR, under which stacks crept and a heavy body pushed a light one through
	// a floor, given each island on its own, so that one that it does not solve moves no other (D-125).
	const std::shared_ptr<FChronoIslandSolver> Solver = chrono_types::make_shared<FChronoIslandSolver>();
	// Set, not left to Chrono's defaults, so that an update of Chrono changes them only where the plugin says so. A
	// warm start, which begins each sub-step with the last one's answer, let a tower of ten boxes fall.
	Solver->SetMaxIterations(SolverIterations);
	Solver->SetTolerance(SolverTolerance);
	Solver->SetMaxStepsArmijoLineSearch(SolverLineSearchSteps);
	Solver->SetMaxStepsArmijoBacktrace(SolverBacktraceSteps);
	Solver->EnableDiagonalPreconditioner(true);
	Solver->EnableWarmStart(false);
	System->SetSolver(Solver);
	System->SetTimestepperType(chrono::ChTimestepper::Type::EULER_IMPLICIT_LINEARIZED);
	// Chrono never sets this, and its contact container leaves it uninitialized.
	System->SetMinBounceSpeed(MinBounceSpeed);
	System->SetMaxPenetrationRecoverySpeed(MaxPenetrationRecoverySpeed);
	// Moving a body neither wakes it nor resets its timer, so a body could fall asleep in mid-air.
	System->SetSleepingAllowed(false);
}

FChronoSystem::~FChronoSystem() = default;

chrono::ChSystemNSC& FChronoSystem::GetSystem()
{
	return *System;
}

const chrono::ChSystemNSC& FChronoSystem::GetSystem() const
{
	return *System;
}

const FChronoCollisionStatistics& FChronoSystem::GetCollisionStatistics() const
{
	return CollisionStatistics;
}

void FChronoSystem::Step(double Seconds)
{
	Step(Seconds, FSubStepFunction(), FSubStepFunction());
}

void FChronoSystem::Step(double Seconds, const FSubStepFunction& BeforeSubStep, const FSubStepFunction& AfterSubStep)
{
	WW_CHECKF(std::isfinite(Seconds) && Seconds > 0.0,
		"A Chrono system cannot be stepped for {} seconds: a step lasts a number of seconds above zero",
		Seconds);
	const double SubStepCount = std::ceil(Seconds * SubStepsPerSecond);
	WW_CHECKF(SubStepCount <= static_cast<double>(std::numeric_limits<int32>::max()),
		"A Chrono system cannot be stepped for {} seconds: that is more sub-steps than can be counted",
		Seconds);

	const int32 Count = static_cast<int32>(SubStepCount);
	const double SubStepSeconds = Seconds / SubStepCount;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (BeforeSubStep)
		{
			BeforeSubStep(Index, Count);
		}
		// Always 1: a step of the dynamics cannot fail.
		System->DoStepDynamics(SubStepSeconds);
		if (AfterSubStep)
		{
			AfterSubStep(Index, Count);
		}
	}
}
