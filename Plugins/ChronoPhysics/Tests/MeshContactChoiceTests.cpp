#include "MeshContactChoice.h"

#include "Math/Vector.h"
#include "MeshContact.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace
{
	/** A contact at a point, with a normal up and at a distance. */
	FMeshContact MakeContact(double X, double Z, double Distance)
	{
		return FMeshContact{FVector(X, 0.0, Z), FVector(0.0, 1.0, 0.0), Distance};
	}

	/**
	 * The contacts of a crate on a grid: a contact at each point of a grid of 5 by 5 points from -1 to 1 along X and Z,
	 * all touching, as the corners of many triangles under a face of the crate, in the order of the rows.
	 */
	std::vector<FMeshContact> MakeGridContacts()
	{
		std::vector<FMeshContact> Contacts;
		for (int32 Row = 0; Row < 5; ++Row)
		{
			for (int32 Column = 0; Column < 5; ++Column)
			{
				Contacts.push_back(
					MakeContact(0.5 * static_cast<double>(Column) - 1.0, 0.5 * static_cast<double>(Row) - 1.0, 0.0));
			}
		}
		return Contacts;
	}
}

TEST_SUITE("FMeshContactChoice")
{
	TEST_CASE("Chooses nothing of no contacts, and the one contact of one")
	{
		CHECK(FMeshContactChoice::Choose({}).empty());
		CHECK(FMeshContactChoice::Choose({MakeContact(0.3, -0.2, 0.01)}) == std::vector<int32>{0});
	}

	TEST_CASE("Chooses the corners of a crate on many triangles, and the deepest contact, in the order given")
	{
		std::vector<FMeshContact> Contacts = MakeGridContacts();
		// The middle is the deepest, by a hair.
		Contacts[12].Distance = -1.0e-6;

		// The four corners of the grid, which are outermost along the diagonals and the first outermost of a row or
		// a column along the axes, and the middle.
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 4, 12, 20, 24});
	}

	TEST_CASE("Chooses no more than eight contacts and the deepest of a group, however many there are")
	{
		std::vector<FMeshContact> Contacts;
		// A ring of 100 points around the middle, and a point at the middle.
		for (int32 Index = 0; Index < 100; ++Index)
		{
			const double Angle = 0.0628 * static_cast<double>(Index);
			Contacts.push_back(MakeContact(std::cos(Angle), std::sin(Angle), 0.0));
		}
		Contacts.push_back(MakeContact(0.0, 0.0, -0.002));

		const std::vector<int32> Chosen = FMeshContactChoice::Choose(Contacts);
		CHECK(Chosen.size() <= static_cast<std::size_t>(FMeshContactChoice::DirectionCount + 1));
		CHECK(Chosen.size() >= 5);
		CHECK(Chosen.back() == 100);
	}

	TEST_CASE("Leaves out the side of a surface that a body is deeper in, where its contacts push from both sides")
	{
		// A plank that lies 2.3 cm into a surface from above and 2.7 cm from below: the contacts of the side below,
		// at the plank's top, push it down, those above push it up, and their points on the mesh are in its plane.
		std::vector<FMeshContact> Contacts;
		for (const double X : {-1.0, 1.0})
		{
			Contacts.push_back(FMeshContact{FVector(X, -0.0115, 0.0), FVector(0.0, -1.0, 0.0), -0.023});
			Contacts.push_back(FMeshContact{FVector(X, 0.0135, 0.0), FVector(0.0, 1.0, 0.0), -0.027});
		}
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 2});

		// The other way round, the plank is deeper from above.
		for (std::size_t Index = 0; Index < Contacts.size(); Index += 2)
		{
			Contacts[Index].Distance = -0.03;
		}
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{1, 3});

		// As deep in both, the side of the first contact counts.
		for (FMeshContact& Contact : Contacts)
		{
			Contact.Distance = -0.025;
		}
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 2});
	}

	TEST_CASE("Keeps the contacts that push opposite ways from surfaces with room between them, as the walls of a slot")
	{
		// A crate wedged between the walls of a slot 2 m wide and of one 2 mm wide, more than the millimetre that a
		// contact bears within, so that neither is one surface seen from its two sides.
		for (const double Room : {2.0, 2.0e-3})
		{
			CAPTURE(Room);
			// Each contact's point is midway between the shapes, half its overlap beyond the wall along its normal.
			const std::vector<FMeshContact> Contacts = {
				FMeshContact{FVector(-Room / 2.0 - 0.005, 0.0, 0.0), FVector(-1.0, 0.0, 0.0), -0.01},
				FMeshContact{FVector(Room / 2.0 + 0.01, 0.0, 0.0), FVector(1.0, 0.0, 0.0), -0.02}};
			CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 1});
		}
	}

	TEST_CASE("Leaves out the side of a thin slab that a body is deeper in, where its contacts push from both faces")
	{
		// A body whose middle is inside a slab 1 cm thick, from y = -0.005 to 0.005: the contact of the face above
		// pushes it up, 2 cm into it, and that of the face below pushes it down, 3 cm into it.
		const std::vector<FMeshContact> Contacts = {
			FMeshContact{FVector(0.0, -0.005, 0.0), FVector(0.0, -1.0, 0.0), -0.02},
			FMeshContact{FVector(0.0, 0.01, 0.0), FVector(0.0, 1.0, 0.0), -0.03}};
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0});
	}

	TEST_CASE("Keeps the contacts of the two walls of a groove of 30 degrees, whose normals are not opposite")
	{
		// A body wedged at the bottom of a groove whose walls lean 15 degrees from upright, 2 and 3 mm into them at one
		// point: their normals are 150 degrees apart, which is no surface seen from its two sides.
		const double Lean = glm::radians(15.0);
		const std::vector<FMeshContact> Contacts = {
			FMeshContact{FVector(0.0, 0.01, 0.0), FVector(std::cos(Lean), -std::sin(Lean), 0.0), -0.002},
			FMeshContact{FVector(0.0, 0.01, 0.0), FVector(-std::cos(Lean), -std::sin(Lean), 0.0), -0.003}};
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 1});
	}

	TEST_CASE("Chooses from each group of normals that lie within five degrees of the first of the group")
	{
		std::vector<FMeshContact> Contacts = MakeGridContacts();
		const double Near = glm::radians(4.0);
		const double Far = glm::radians(10.0);
		// Two contacts beside the middle whose normals lean, one into the group of the rest and one out of it.
		Contacts[11].Normal = FVector(std::sin(Near), std::cos(Near), 0.0);
		Contacts[13].Normal = FVector(std::sin(Far), std::cos(Far), 0.0);

		const std::vector<int32> Chosen = FMeshContactChoice::Choose(Contacts);
		// The contact whose normal is ten degrees off is a group by itself, and so chosen; the other, beside the
		// middle, is outermost in no direction.
		CHECK(Chosen == std::vector<int32>{0, 4, 13, 20, 24});
	}

	TEST_CASE("Chooses an outermost contact only among those within a millimetre of touching as far as the deepest")
	{
		std::vector<FMeshContact> Contacts = MakeGridContacts();
		// The corners of the grid are 2 millimetres short of touching, as contacts that Bullet finds ahead of a
		// touch; the middle touches.
		for (const std::size_t Corner : {0u, 4u, 20u, 24u})
		{
			Contacts[Corner].Distance = 0.002;
		}

		const std::vector<int32> Chosen = FMeshContactChoice::Choose(Contacts);
		// The corners do not bear, and the outermost points that do, beside them, are chosen in their place, with the
		// first that touches, which is the deepest.
		for (const int32 Index : Chosen)
		{
			CAPTURE(Index);
			CHECK(Contacts[static_cast<std::size_t>(Index)].Distance == 0.0);
			const FVector& Point = Contacts[static_cast<std::size_t>(Index)].Point;
			CHECK(std::max(std::abs(Point.x), std::abs(Point.z)) == 1.0);
		}
		CHECK(Chosen.front() == 1);
		CHECK(Chosen.size() >= 5);

		// Within a millimetre, they bear.
		for (const std::size_t Corner : {0u, 4u, 20u, 24u})
		{
			Contacts[Corner].Distance = 0.0009;
		}
		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 1, 4, 20, 24});
	}

	TEST_CASE("Measures bearing from touching where no contact touches yet")
	{
		std::vector<FMeshContact> Contacts = MakeGridContacts();
		for (FMeshContact& Contact : Contacts)
		{
			Contact.Distance = 0.01;
		}
		// The middle is the nearest, 9.5 millimetres away; the corners are 1 centimetre away, so within a millimetre
		// of it, and bear as they would if the middle touched.
		Contacts[12].Distance = 0.0095;

		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0, 4, 12, 20, 24});
	}

	TEST_CASE("Gives a tie of depth to the first of the contacts")
	{
		const std::vector<FMeshContact> Contacts = {MakeContact(0.0, 0.0, -0.001), MakeContact(0.0, 0.0, -0.001)};

		CHECK(FMeshContactChoice::Choose(Contacts) == std::vector<int32>{0});
	}
}
