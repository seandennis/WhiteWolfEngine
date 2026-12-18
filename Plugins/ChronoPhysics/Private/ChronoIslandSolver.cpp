#include "ChronoIslandSolver.h"

#include <algorithm>
#include <limits>
#include <numeric>

namespace
{
	/** What stands in for an island that is not numbered yet, or a variable that is not found yet. */
	constexpr std::size_t None = std::numeric_limits<std::size_t>::max();
}

double FChronoIslandSolver::Solve(chrono::ChSystemDescriptor& Descriptor)
{
	// Chrono's solver refuses such blocks, which only Chrono's finite elements make.
	WW_CHECKF(!Descriptor.HasKRMBlocks(), "A ChronoPhysics system has stiffness, damping or mass blocks to solve");

	GatherIslands(Descriptor);

	const std::size_t IslandCount = IslandVariableStarts.size() - 1;
	int MostIterations = 0;
	LargestError = 0.0;
	for (std::size_t Island = 0; Island < IslandCount; ++Island)
	{
		const std::size_t FirstVariable = IslandVariableStarts[Island];
		const std::size_t EndVariable = IslandVariableStarts[Island + 1];
		const std::size_t FirstConstraint = IslandConstraintStarts[Island];
		const std::size_t EndConstraint = IslandConstraintStarts[Island + 1];
		if (FirstConstraint == EndConstraint)
		{
			// What Chrono's solver gives a body that no constraint acts on: its velocity as forces alone change it.
			for (std::size_t Index = FirstVariable; Index < EndVariable; ++Index)
			{
				chrono::ChVariables& Variable = *IslandVariables[Index];
				Variable.ComputeMassInverseTimesVector(Variable.State(), Variable.Force());
			}
			continue;
		}

		IslandDescriptor.BeginInsertion();
		for (std::size_t Index = FirstVariable; Index < EndVariable; ++Index)
		{
			IslandDescriptor.InsertVariables(IslandVariables[Index]);
		}
		for (std::size_t Index = FirstConstraint; Index < EndConstraint; ++Index)
		{
			IslandDescriptor.InsertConstraint(IslandConstraints[Index]);
		}
		// Numbers the variables and constraints of the island from zero, which Chrono's solver needs.
		IslandDescriptor.EndInsertion();

		ChSolverBB::Solve(IslandDescriptor);
		MostIterations = std::max(MostIterations, m_iterations);
		LargestError = std::max(LargestError, ChSolverBB::GetError());
	}

	// Numbers them for the whole system again, as Chrono's system gave them.
	Descriptor.UpdateCountsAndOffsets();
	m_iterations = MostIterations;
	return LargestError;
}

double FChronoIslandSolver::GetError() const
{
	return LargestError;
}

void FChronoIslandSolver::GatherIslands(chrono::ChSystemDescriptor& Descriptor)
{
	MovingVariables.clear();
	VariableOfColumn.clear();
	for (chrono::ChVariables* const Variable : Descriptor.GetVariables())
	{
		if (Variable->IsActive())
		{
			// The columns of the variable are those that the descriptor numbered it with.
			WW_CHECK(Variable->GetOffset() == VariableOfColumn.size());
			VariableOfColumn.insert(VariableOfColumn.end(), Variable->GetDOF(), MovingVariables.size());
			MovingVariables.push_back(Variable);
		}
	}
	const std::size_t VariableCount = MovingVariables.size();
	Representatives.resize(VariableCount);
	std::iota(Representatives.begin(), Representatives.end(), std::size_t{0});

	// A constraint joins the variables that it acts on, which it names by the columns that it puts numbers into.
	ActiveConstraints.clear();
	FirstVariableOfConstraint.clear();
	for (chrono::ChConstraint* const Constraint : Descriptor.GetConstraints())
	{
		if (!Constraint->IsActive())
		{
			continue;
		}
		JacobianColumns.Columns.clear();
		Constraint->PasteJacobianInto(JacobianColumns.GetMatrix(), 0, 0);
		std::size_t FirstVariable = None;
		for (const int Column : JacobianColumns.Columns)
		{
			WW_CHECKF(Column >= 0 && static_cast<std::size_t>(Column) < VariableOfColumn.size(),
				"A constraint of a ChronoPhysics system acts on column {} of {}",
				Column,
				VariableOfColumn.size());
			const std::size_t Variable = VariableOfColumn[static_cast<std::size_t>(Column)];
			if (FirstVariable == None)
			{
				FirstVariable = Variable;
			}
			else
			{
				Representatives[FindRepresentative(Variable)] = FindRepresentative(FirstVariable);
			}
		}
		WW_CHECKF(FirstVariable != None, "A constraint of a ChronoPhysics system acts on no body that moves");
		ActiveConstraints.push_back(Constraint);
		FirstVariableOfConstraint.push_back(FirstVariable);
	}

	// Islands are numbered in the order of their first variables, so that they are solved in the same order whenever
	// the same bodies touch in the same way.
	IslandOfRepresentative.assign(VariableCount, None);
	IslandOfVariable.resize(VariableCount);
	std::size_t IslandCount = 0;
	for (std::size_t Index = 0; Index < VariableCount; ++Index)
	{
		std::size_t& Island = IslandOfRepresentative[FindRepresentative(Index)];
		if (Island == None)
		{
			Island = IslandCount++;
		}
		IslandOfVariable[Index] = Island;
	}

	// Each island's variables and constraints, in the order of the descriptor, one island after another.
	IslandVariableStarts.assign(IslandCount + 1, 0);
	IslandConstraintStarts.assign(IslandCount + 1, 0);
	for (const std::size_t Island : IslandOfVariable)
	{
		++IslandVariableStarts[Island + 1];
	}
	for (const std::size_t FirstVariable : FirstVariableOfConstraint)
	{
		++IslandConstraintStarts[IslandOfVariable[FirstVariable] + 1];
	}
	std::partial_sum(IslandVariableStarts.begin(), IslandVariableStarts.end(), IslandVariableStarts.begin());
	std::partial_sum(IslandConstraintStarts.begin(), IslandConstraintStarts.end(), IslandConstraintStarts.begin());
	NextOfIsland.assign(IslandVariableStarts.begin(), IslandVariableStarts.end() - 1);
	IslandVariables.resize(VariableCount);
	for (std::size_t Index = 0; Index < VariableCount; ++Index)
	{
		IslandVariables[NextOfIsland[IslandOfVariable[Index]]++] = MovingVariables[Index];
	}
	NextOfIsland.assign(IslandConstraintStarts.begin(), IslandConstraintStarts.end() - 1);
	IslandConstraints.resize(ActiveConstraints.size());
	for (std::size_t Index = 0; Index < ActiveConstraints.size(); ++Index)
	{
		IslandConstraints[NextOfIsland[IslandOfVariable[FirstVariableOfConstraint[Index]]]++] =
			ActiveConstraints[Index];
	}
}

chrono::ChSparseMatrix& FChronoIslandSolver::FJacobianColumns::GetMatrix()
{
	return *this;
}

void FChronoIslandSolver::FJacobianColumns::SetElement(
	const int Row, const int Column, [[maybe_unused]] const double Value, [[maybe_unused]] const bool bOverwrite)
{
	// Each constraint is given the row as its first, and puts its numbers into that one row.
	WW_CHECKF(Row == 0, "A constraint of a ChronoPhysics system put a number into row {} of a single row", Row);
	Columns.push_back(Column);
}

std::size_t FChronoIslandSolver::FindRepresentative(std::size_t VariableIndex)
{
	std::size_t Index = VariableIndex;
	while (Representatives[Index] != Index)
	{
		// Each variable on the way is pointed at the one two further on, which halves the way for the next search.
		Representatives[Index] = Representatives[Representatives[Index]];
		Index = Representatives[Index];
	}
	return Index;
}
