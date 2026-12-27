#include "ChronoSystem.h"
#include "TestChronoPhysics.h"

#include <chrono/core/ChTypes.h>
#include <chrono/core/ChVector3.h>
#include <chrono/physics/ChBody.h>
#include <chrono/physics/ChLinkRevoluteSpherical.h>
#include <chrono/physics/ChSystemNSC.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>

// What the build puts right in Chrono's source (ChronoSourceFixes.cmake, D-124), seen in the library that it builds.
TEST_SUITE("ChronoSourceFixes")
{
	TEST_CASE("A revolute-spherical joint keeps its arm at a right angle to an axis that its body turns over")
	{
		const FScopedChronoPhysicsTest PhysicsTest;
		FChronoSystem System;

		// The body of the axis turns about Z at 2 rad/s. It is a thousand times as heavy as the ball that the joint
		// holds to it, so that the ball does not slow it. The joint's axis is the body's Y axis, through a point beside
		// the body's origin, and its arm is a metre long, along X to the ball's centre. Both bodies fall alike, which
		// moves neither against the other.
		const double TurnRate = 2.0;
		const double ArmLength = 1.0;
		const chrono::ChVector3d Turn(0.0, 0.0, TurnRate);
		const chrono::ChVector3d AxisDirection(0.0, 1.0, 0.0);
		const chrono::ChVector3d AxisPoint(0.5, -0.5, 0.0);
		const chrono::ChVector3d BallPlace = AxisPoint + chrono::ChVector3d(ArmLength, 0.0, 0.0);

		const std::shared_ptr<chrono::ChBody> AxisBody = chrono_types::make_shared<chrono::ChBody>();
		AxisBody->SetMass(1000.0);
		AxisBody->SetInertiaXX(chrono::ChVector3d(1000.0, 1000.0, 1000.0));
		AxisBody->SetAngVelLocal(Turn);
		System.GetSystem().AddBody(AxisBody);

		const std::shared_ptr<chrono::ChBody> Ball = chrono_types::make_shared<chrono::ChBody>();
		Ball->SetMass(1.0);
		Ball->SetInertiaXX(chrono::ChVector3d(0.1, 0.1, 0.1));
		Ball->SetPos(BallPlace);
		// As a point of the turning body moves there, so that the joint begins with nothing to put right.
		Ball->SetPosDt(chrono::Vcross(Turn, BallPlace));
		System.GetSystem().AddBody(Ball);

		const std::shared_ptr<chrono::ChLinkRevoluteSpherical> Joint =
			chrono_types::make_shared<chrono::ChLinkRevoluteSpherical>();
		const bool bIsGivenInBodies = true;
		Joint->Initialize(
			AxisBody, Ball, bIsGivenInBodies, AxisPoint, AxisDirection, chrono::ChVector3d(0.0, 0.0, 0.0));
		System.GetSystem().AddLink(Joint);

		// How far the joint is open, worked out from where the bodies are: how far the ball is out of the plane through
		// the point at a right angle to the axis, and how much longer or shorter than a metre the arm is.
		double WorstAlongAxis = 0.0;
		double WorstOfLength = 0.0;
		const auto MeasureJoint = [&](int32, int32)
		{
			const chrono::ChVector3d Arm = Ball->GetPos() - AxisBody->TransformPointLocalToParent(AxisPoint);
			const chrono::ChVector3d Axis = AxisBody->TransformDirectionLocalToParent(AxisDirection);
			WorstAlongAxis = std::max(WorstAlongAxis, std::abs(chrono::Vdot(Axis, Arm)));
			WorstOfLength = std::max(WorstOfLength, std::abs(Arm.Length() - ArmLength));
		};
		const int32 FrameCount = 30;
		for (int32 Frame = 0; Frame < FrameCount; ++Frame)
		{
			System.Step(FrameSeconds, FChronoSystem::FSubStepFunction(), MeasureJoint);
		}

		// With the pinned line, the solver holds a rate of the first that is wrong by (axis x arm + direction of the
		// arm x point) . turn = (-1 - 0.5) * 2 metres a second, and takes the joint back at 0.6: the ball was 0.758
		// metres out of the plane. With the fixed line it is 0.00002 metres out of it, and the arm 0.00005 metres off
		// its length.
		CAPTURE(WorstAlongAxis);
		CAPTURE(WorstOfLength);
		CHECK(WorstAlongAxis < 1.0e-3);
		CHECK(WorstOfLength < 1.0e-3);
		// The body did turn all the while, without which the joint has nothing to keep.
		CHECK(AxisBody->GetAngVelLocal().z() == doctest::Approx(TurnRate).epsilon(0.01));
	}
}
