#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <span>

struct FPhysicsShape;

/**
 * How the mass of a rigid body is spread: how heavy it is, where its centre of mass is, and how hard it is to turn
 * about each axis, its inertia tensor. The engine works it out from the shapes of the body (Compute), so that every
 * physics plugin is given the same numbers (D-122).
 *
 * Everything is in the space of the body (FPhysicsShape), and in double precision, as libraries of physics work: so
 * what Compute makes of any finite mass and sizes, which are single precision, is finite too. The inertia tensor is
 * about the centre of mass, along the body's axes, and symmetric: its diagonal and the three elements above it say
 * all of it.
 */
struct FPhysicsMassProperties
{
	/** The mass, in kilograms. */
	double Mass = 1.0;

	/** Where the centre of mass is in the space of the body, in metres. */
	FVector CenterOfMass = FVector(0.0);

	/** The diagonal of the inertia tensor, Ixx, Iyy and Izz, in kilogram square metres. */
	FVector InertiaDiagonal = FVector(0.1);

	/**
	 * The elements of the inertia tensor off its diagonal, Ixy, Ixz and Iyz, in kilogram square metres: the products of
	 * inertia with their sign turned, so that mass on the side of positive X and positive Y makes Ixy below zero.
	 */
	FVector InertiaOffDiagonal = FVector(0.0);

	/**
	 * Works out how a mass is spread over the shapes of a body, as though each shape were of one even material.
	 *
	 * The mass is shared by the shapes that have an inside, boxes, balls and capsules, by their volume, and each part
	 * is spread evenly through its shape. The centre of mass is that of the parts. The inertia tensor is the sum of
	 * each shape's own about its middle, carried over to the centre of mass by the parallel axis theorem. A trigger
	 * and a mesh are left out: a trigger is no matter, and a mesh is a surface without an inside. Without a shape that
	 * has an inside, the mass is at the origin of the body, as a ball one metre across whose middle is there, which is
	 * what a new mass has (the default of this structure, for one kilogram).
	 *
	 * A mass that is not a finite number above zero is a fatal error, and so is a shape with an inside that is not at
	 * a finite place or has a size that is not finite and above zero (FPhysicsShape): whoever makes a body checks
	 * what it is given.
	 *
	 * @param InMass The mass of the body, in kilograms.
	 * @param Shapes The shapes of the body.
	 */
	ENGINE_API static FPhysicsMassProperties Compute(float InMass, std::span<const FPhysicsShape> Shapes);

	bool operator==(const FPhysicsMassProperties& Other) const = default;
};
