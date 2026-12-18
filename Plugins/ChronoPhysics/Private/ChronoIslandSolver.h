#pragma once

#include "CoreMinimal.h"

#include <chrono/core/ChMatrix.h>
#include <chrono/solver/ChConstraint.h>
#include <chrono/solver/ChSolverBB.h>
#include <chrono/solver/ChSystemDescriptor.h>
#include <chrono/solver/ChVariables.h>

#include <cstddef>
#include <vector>

/**
 * Chrono's Barzilai-Borwein solver, given each island of a sub-step on its own (D-125): the bodies that the contacts
 * and links of the sub-step join, with those contacts and links. A body that is fixed joins nothing, so that crates on
 * one floor are islands apart.
 *
 * Chrono's solver solves every contact of a system in one: the length of each of its steps is worked out from all of
 * them, it stops when all of them together are near enough, and where they are not, it falls back to the best answer
 * it found for all of them. So a heavy body on a light one, which it may not solve within its iterations, moved a table
 * ten metres away by a centimetre and made a capsule there roll. Given islands apart, each is solved as if it were
 * alone, and what one island does moves no body of another.
 *
 * A body that nothing touches is given its free motion, as Chrono's solver gives it. GetIterations is the most that an
 * island of the last sub-step took, and GetError the largest residual that one of them was left with.
 */
class FChronoIslandSolver final : public chrono::ChSolverBB
{
public:
	/**
	 * Solves the constraints of a sub-step island by island, as Chrono's solver solves those of a whole system, and
	 * leaves the descriptor as it was given, its variables and constraints numbered for the whole system.
	 *
	 * A constraint that acts on no body that moves is a fatal error: the plugin makes none, and Chrono's solver, which
	 * divides by how much a constraint moves its bodies, would make every number of its system one that is no number.
	 *
	 * @param Descriptor The variables and the constraints of the sub-step, which Chrono's system gathered.
	 * @return The largest residual that one island was left with.
	 */
	double Solve(chrono::ChSystemDescriptor& Descriptor) override;

	/** Returns the largest residual that an island of the last sub-step was left with. */
	double GetError() const override;

private:
	/**
	 * Puts the moving variables and the active constraints of a descriptor together island by island, each island in
	 * the order of the descriptor: IslandVariables and IslandConstraints, from IslandVariableStarts and
	 * IslandConstraintStarts.
	 */
	void GatherIslands(chrono::ChSystemDescriptor& Descriptor);

	/** Returns the index of the variable that stands for the island of a variable, shortening the way to it. */
	std::size_t FindRepresentative(std::size_t VariableIndex);

	/** The variables and constraints of one island at a time, which Chrono's solver is given. */
	chrono::ChSystemDescriptor IslandDescriptor;

	/**
	 * A row of the Jacobian that keeps no numbers, only the columns that a constraint puts numbers into, which are
	 * where it acts on the variables of the system. Every constraint of Chrono puts its numbers in through SetElement,
	 * which Chrono made virtual for such rows (its ChSparsityPatternLearner is one), where putting them into a sparse
	 * matrix of Eigen cost the islands as much as Chrono's solver took for crates resting apart.
	 *
	 * It is a sparse matrix privately, and gives itself out as one (GetMatrix): Chrono's SetElement makes Eigen's
	 * sparse matrix a class with virtual functions whose destructor is not virtual, and GCC warns of every class that
	 * has such a class as a public base (-Wnon-virtual-dtor), as a row could then be destroyed through it, which no
	 * row is.
	 */
	class FJacobianColumns final : private chrono::ChSparseMatrix
	{
	public:
		FJacobianColumns() = default;
		FJacobianColumns(const FJacobianColumns&) = delete;
		FJacobianColumns& operator=(const FJacobianColumns&) = delete;

		/** Virtual, as a class with virtual functions has it, where Eigen's sparse matrix has none. */
		virtual ~FJacobianColumns() = default;

		/** Returns the row as the sparse matrix that a constraint puts its numbers into. */
		chrono::ChSparseMatrix& GetMatrix();

		/** Keeps the column that a constraint puts a number into, of the one row that it is given. */
		void SetElement(int Row, int Column, double Value, bool bOverwrite) override;

		/** The columns that the constraint put numbers into, in its order, some of them more than once. */
		std::vector<int> Columns;
	};

	/** The columns of the constraint that is looked at. */
	FJacobianColumns JacobianColumns;

	/** The variables of the system that move, in the order of the descriptor. */
	std::vector<chrono::ChVariables*> MovingVariables;

	/** The constraints of the system that are active, in the order of the descriptor. */
	std::vector<chrono::ChConstraint*> ActiveConstraints;

	/** For each column of the system, the index of the moving variable that it belongs to. */
	std::vector<std::size_t> VariableOfColumn;

	/** For each active constraint, the index of the first moving variable that it acts on. */
	std::vector<std::size_t> FirstVariableOfConstraint;

	/** For each moving variable, another of its island, nearer the one that stands for it, or itself. */
	std::vector<std::size_t> Representatives;

	/** For each moving variable that stands for an island, the number of the island. */
	std::vector<std::size_t> IslandOfRepresentative;

	/** For each moving variable, the island that it is in. */
	std::vector<std::size_t> IslandOfVariable;

	/** Where the variables of each island begin in IslandVariables, and after the last, how many there are. */
	std::vector<std::size_t> IslandVariableStarts;

	/** Where the constraints of each island begin in IslandConstraints, and after the last, how many there are. */
	std::vector<std::size_t> IslandConstraintStarts;

	/** For each island, where its next variable or constraint goes while they are put together. */
	std::vector<std::size_t> NextOfIsland;

	/** The moving variables, island after island. */
	std::vector<chrono::ChVariables*> IslandVariables;

	/** The active constraints, island after island. */
	std::vector<chrono::ChConstraint*> IslandConstraints;

	/** The largest residual that an island of the last sub-step was left with. */
	double LargestError = 0.0;
};
