#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Math/WorldSector.h"

#include <vector>

class FChronoGame;
class WRigidBodyComponent;

/**
 * The test scene of the ChronoPhysics plugin (D-127): a body of every motion, a collider of every kind, a trigger and
 * contacts, and a body that is moved during the game, all placed from an offset, so that a test can play it at the
 * world's origin and far from it and compare. The offset moves with the world origin of the scene (D-130), so that a
 * test can move the origin in the middle of the game and the scene goes on where it is in the world.
 *
 * Every body is placed a multiple of an eighth of a metre from the offset, and the kinematic body moves by a multiple
 * of 2^-9 metres in each frame. Double precision holds such places exactly up to 2^44 metres from the origin, beyond
 * ten billion kilometres, and the physics origin is a whole number of metres (D-122): at every offset of whole metres,
 * the physics is given the same numbers, and the places that it gives back differ only by the rounding of adding the
 * physics origin back, at most half of 2^-9 metres ten billion kilometres out.
 *
 * Its bodies are at the root of the scene, in this order, each with a name and a WChronoTestTouchComponent:
 * - Floor, a static box of 12 by 2 by 12 metres whose top is at the height of the offset. The first body, at whole
 *   metres, so that the physics origin is where it is at every offset.
 * - Shelf, a static mesh, a plane of 2 by 2 metres facing up, 3 metres to the left of the middle and a metre high.
 * - Zone, a static trigger box of 2 metres, 3 metres to the right of the middle, from 1.5 to 3.5 metres high: half a
 *   metre above Ball once it rests on Floor, so that Ball leaves it, as it would not where the two only touched.
 * - Pusher, a kinematic box of half a metre, which moves along Z from 2 metres behind the middle by PusherStep in
 *   each frame that PlayFrames plays.
 * - Ball, a dynamic ball of a metre, which falls through Zone onto Floor.
 * - Capsule, a dynamic capsule of a metre on its side, which falls onto Shelf.
 * - Crate, a dynamic box of half a metre, which falls onto Floor 4 metres ahead of the middle and is put in the
 *   middle, in Pusher's way, before frame CrateMoveFrame, as a script or the gizmo moves a body during a game. It falls
 *   onto Floor again, and Pusher meets it after 48 frames and pushes it before it.
 */
class FChronoPhysicsTestScene
{
public:
	/** The step between two numbers of double precision ten billion kilometres from the origin, 2^-9 metres. */
	static constexpr double FarStep = 1.0 / 512.0;

	/** How far Pusher moves along Z in each frame: 16 times FarStep, a 32nd of a metre, 1.875 metres a second. */
	static constexpr double PusherStep = 16.0 * FarStep;

	/** The frame before which PlayFrames puts Crate in Pusher's way, when Crate has come to rest where it fell. */
	static constexpr int32 CrateMoveFrame = 24;

	/**
	 * Makes the bodies of the scene in the scene of a game that has not begun.
	 *
	 * @param InGame The game, which outlives this.
	 * @param InOffset What every body is placed from: a whole number of metres along each axis, which is exact.
	 */
	FChronoPhysicsTestScene(const FChronoGame& InGame, const FVector& InOffset);

	/**
	 * Plays frames of the game, which has begun. Before each, it puts Pusher where it is to be at the end of the frame,
	 * and before frame CrateMoveFrame Crate in Pusher's way.
	 */
	void PlayFrames(int32 FrameCount);

	/**
	 * Returns what every body is placed from, in the places of the scene as they are now: the offset that the scene was
	 * made with, moved by the shift from the world origin that the scene had then to the one that it has now.
	 */
	FVector GetOffset() const;

	/** Returns the rigid bodies of the scene, in the order above. */
	std::vector<WRigidBodyComponent*> GetBodies() const;

	/** Returns the rigid body of Pusher. */
	WRigidBodyComponent& GetPusher() const;

	/** Returns the rigid body of Crate. */
	WRigidBodyComponent& GetCrate() const;

	/** Returns where Pusher is put for the end of a frame, where 0 is before the first. */
	FVector GetPusherLocation(int32 Frame) const;

	/** Returns where Crate is put before frame CrateMoveFrame. */
	FVector GetCrateMovedLocation() const;

private:
	/** Returns the rigid body of the entity of an identifier, which the scene has. */
	WRigidBodyComponent& FindRigidBody(int64 EntityId) const;

	/** The game whose scene has the bodies. */
	const FChronoGame& Game;

	/** What every body is placed from, in the places of the scene as they were when it was made. */
	FVector StartOffset;

	/** The world origin that the scene was measured from when it was made. */
	FWorldSector StartOrigin;

	/** The identifier of Pusher's entity. */
	int64 PusherId = 0;

	/** The identifier of Crate's entity. */
	int64 CrateId = 0;

	/** How many frames PlayFrames has played. */
	int32 PlayedFrameCount = 0;
};
