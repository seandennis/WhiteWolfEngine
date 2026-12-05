#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Rendering/SceneRenderer.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/StaticMeshVertex.h"
#include "Rendering/TestRendering.h"
#include "Rendering/TestSceneLighting.h"
#include "Rendering/TestSceneRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <vector>

// With the wide test camera, a pixel of the picture of 64 by 64 is a sixteenth of a metre two metres ahead. The test
// square of one metre there, moved half a pixel to the right and up, has its edges through the middles of pixels,
// where every way of drawing a line draws it: the columns 24 and 40 and the rows 23 and 39. Its two triangles meet in
// the diagonal from its bottom left to its top right, which is the pixels whose column and row add up to 63.

namespace
{
	constexpr double HalfPixel = 1.0 / 32.0;
	const FVector SquarePlace(HalfPixel, HalfPixel, -2.0);

	/** A scene renderer that draws edges, on a ground that no square has the colour of. */
	struct FWireframeTest : FSceneRenderTest
	{
		FWireframeTest()
			: FSceneRenderTest(ESceneViewMode::Wireframe)
		{
			Renderer->BackgroundColor = LinearMagenta;
		}
	};

	/** Returns how many pixels of a picture have a colour. */
	int32 CountPixels(const FImage& Image, FColor Color)
	{
		int32 Count = 0;
		for (int32 Y = 0; Y < Image.GetHeight(); ++Y)
		{
			for (int32 X = 0; X < Image.GetWidth(); ++X)
			{
				Count += Image.GetPixel(X, Y) == Color ? 1 : 0;
			}
		}
		return Count;
	}
}

TEST_SUITE("FSceneRenderer wireframe")
{
	TEST_CASE("In the wireframe view mode a mesh is the edges of its triangles, in its base colour, and nothing else")
	{
		FWireframeTest Test;
		AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);

		const FImage Image = Test.Render(MakeWideView());

		// The four sides, at their middles, and the edge that the two triangles share.
		CHECK(Image.GetPixel(24, 31) == Red);
		CHECK(Image.GetPixel(40, 31) == Red);
		CHECK(Image.GetPixel(32, 23) == Red);
		CHECK(Image.GetPixel(32, 39) == Red);
		CHECK(Image.GetPixel(28, 35) == Red);
		CHECK(Image.GetPixel(36, 27) == Red);
		// Between the edges, and outside them, is the ground.
		CHECK(Image.GetPixel(28, 27) == Magenta);
		CHECK(Image.GetPixel(36, 35) == Magenta);
		CHECK(Image.GetPixel(22, 31) == Magenta);
		CHECK(Image.GetPixel(42, 31) == Magenta);
		CHECK(Image.GetPixel(32, 21) == Magenta);
		CHECK(Image.GetPixel(32, 41) == Magenta);

		// Five lines of sixteen pixels or so, a pixel wide: where two of them end, a pixel may be drawn or not. The
		// square drawn whole would be 256 pixels.
		const int32 EdgePixelCount = CountPixels(Image, Red);
		CHECK(EdgePixelCount >= 70);
		CHECK(EdgePixelCount <= 90);
		CHECK(CountPixels(Image, Magenta) == 64 * 64 - EdgePixelCount);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 1);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 1);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 1);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("What is behind a mesh is seen through it, and of two edges that cross the nearer is seen")
	{
		FWireframeTest Test;
		AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		// A square of two metres four metres ahead, where a pixel is an eighth of a metre: its left side is the column
		// 28, inside the red square, its top the row 23, which is the red square's too, and its diagonal the pixels
		// whose column and row add up to 67.
		const FVector BehindPlace(0.5625, 0.0625, -4.0);
		AddSquare(
			*Test.Scene.Get(), MakeTransform(BehindPlace, FQuat(1.0f, 0.0f, 0.0f, 0.0f), FVector3f(2.0f)), LinearGreen);

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(28, 27) == Green);
		CHECK(Image.GetPixel(30, 37) == Green);
		CHECK(Image.GetPixel(44, 31) == Green);
		// Where the two tops lie on each other, and where the green side crosses the red diagonal.
		CHECK(Image.GetPixel(32, 23) == Red);
		CHECK(Image.GetPixel(28, 35) == Red);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 2);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The edges of triangles that face away are drawn like the others, and so are those of a mirrored mesh")
	{
		FWireframeTest Test;
		FTransform Transform = MakeTransform(SquarePlace);
		SUBCASE("Turned away from the camera")
		{
			Transform.Rotation = Turn(180.0f, AxisY);
		}
		SUBCASE("Mirrored from left to right")
		{
			Transform.Scale = FVector3f(-1.0f, 1.0f, 1.0f);
		}
		AddSquare(*Test.Scene.Get(), Transform, LinearRed);

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(24, 31) == Red);
		CHECK(Image.GetPixel(40, 31) == Red);
		CHECK(Image.GetPixel(32, 23) == Red);
		CHECK(Image.GetPixel(32, 39) == Red);
		// The shared edge now runs from the bottom right to the top left: the column is one more than the row.
		CHECK(Image.GetPixel(28, 27) == Red);
		CHECK(Image.GetPixel(36, 35) == Red);
		CHECK(Image.GetPixel(28, 35) == Magenta);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A mesh that is drawn as surfaces and as edges by turns is drawn right each time, and copied once")
	{
		FWireframeTest Test;
		AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);

		// As surfaces, a mesh needs no edges, and none are made for it.
		Test.Renderer->ViewMode = ESceneViewMode::Unlit;
		const FImage Filled = Test.Render(MakeWideView());
		CHECK(Filled.GetPixel(28, 27) == Red);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 1);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);

		// Its edges are made for the first picture of them, and kept.
		Test.Renderer->ViewMode = ESceneViewMode::Wireframe;
		const FImage Edges = Test.Render(MakeWideView());
		CHECK(Edges.GetPixel(28, 27) == Magenta);
		CHECK(Edges.GetPixel(24, 31) == Red);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 0);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 1);
		CHECK(Test.Render(MakeWideView()) == Edges);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);

		Test.Renderer->ViewMode = ESceneViewMode::Unlit;
		CHECK(Test.Render(MakeWideView()) == Filled);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 0);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);
		CHECK(Test.Renderer->GetStatistics().CachedMeshCount == 1);

		Test.Renderer->ViewMode = ESceneViewMode::Wireframe;
		CHECK(Test.Render(MakeWideView()) == Edges);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A mesh that is given other triangles is drawn by the edges of those")
	{
		FWireframeTest Test;
		const WStaticMeshComponent* const Square = AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		const FImage Before = Test.Render(MakeWideView());
		REQUIRE(Before.GetPixel(28, 35) == Red);
		REQUIRE(Before.GetPixel(28, 27) == Magenta);

		// The same square, cut into two triangles along its other diagonal.
		WStaticMesh* const Mesh = Square->Mesh.Get();
		const std::vector<FStaticMeshVertex> Vertices = Mesh->GetVertices();
		std::string Error;
		REQUIRE(Mesh->SetGeometry(Vertices, {0, 1, 3, 1, 2, 3}, Error));
		int32 ExpectedMeshUploads = 1;
		SUBCASE("Drawn by its edges at once")
		{
		}
		SUBCASE("Drawn as surfaces first, which copies the mesh and makes no edges")
		{
			Test.Renderer->ViewMode = ESceneViewMode::Unlit;
			CHECK(Test.Render(MakeWideView()).GetPixel(28, 27) == Red);
			CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 1);
			CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);
			Test.Renderer->ViewMode = ESceneViewMode::Wireframe;
			ExpectedMeshUploads = 0;
		}
		const FImage After = Test.Render(MakeWideView());

		CHECK(After.GetPixel(28, 35) == Magenta);
		CHECK(After.GetPixel(28, 27) == Red);
		CHECK(After.GetPixel(24, 31) == Red);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == ExpectedMeshUploads);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 1);
		CHECK(Test.Renderer->GetStatistics().CachedMeshCount == 1);
		CHECK(Test.Render(MakeWideView()) == After);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("Two components that show one mesh are both drawn by its edges")
	{
		FWireframeTest Test;
		const WStaticMeshComponent* const First = AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		// A metre and a quarter to the right, which is twenty pixels.
		const FVector BesidePlace(HalfPixel + 1.25, HalfPixel, -2.0);
		WStaticMeshComponent* const Second = AddSquare(*Test.Scene.Get(), MakeTransform(BesidePlace), LinearGreen);
		Second->Mesh = First->Mesh;

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(24, 31) == Red);
		CHECK(Image.GetPixel(28, 35) == Red);
		CHECK(Image.GetPixel(44, 31) == Green);
		CHECK(Image.GetPixel(48, 35) == Green);
		CHECK(Image.GetPixel(48, 27) == Magenta);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 2);
		CHECK(Test.Renderer->GetStatistics().UploadedMeshCount == 1);
		CHECK(Test.Renderer->GetStatistics().UploadedEdgeListCount == 1);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The wireframe view mode reads no lights, and draws no shadows and no ambient occlusion")
	{
		FWireframeTest Test;
		AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		const FImage Unlit = Test.Render(MakeWideView());

		AddSun(*Test.Scene.Get());
		AddLamp(*Test.Scene.Get(), FVector(0.0, 0.0, -1.0), 5.0f);
		const FImage WithLights = Test.Render(MakeWideView());

		CHECK(WithLights == Unlit);
		CHECK(Test.Renderer->GetStatistics().DirectionalLightCount == 0);
		CHECK(Test.Renderer->GetStatistics().PointLightCount == 0);
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == 0);
		CHECK(Test.Renderer->GetStatistics().AmbientOcclusionPassCount == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The line around an outlined entity goes around its shape, which the wireframe view mode leaves open")
	{
		FWireframeTest Test;
		const WStaticMeshComponent* const Square = AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		Test.Renderer->OutlinedEntities = {Square->GetOwner()->GetId()};
		Test.Renderer->OutlineColor = LinearBlue;

		const FImage Image = Test.Render(MakeWideView());

		// The line begins where the square drawn whole would end. Of the sides that go through the middles of pixels,
		// a square drawn whole has the pixels of its left side and of its top, as every graphics card draws it, and
		// not those of its right side and its bottom: the line is beside the first two, and over the other two.
		CHECK(Image.GetPixel(23, 31) == Blue);
		CHECK(Image.GetPixel(24, 31) == Red);
		CHECK(Image.GetPixel(32, 22) == Blue);
		CHECK(Image.GetPixel(32, 23) == Red);
		CHECK(Image.GetPixel(40, 31) == Blue);
		CHECK(Image.GetPixel(32, 39) == Blue);
		// Between its edges the square is open, and has no line: the edge that its triangles share is as it was.
		CHECK(Image.GetPixel(28, 27) == Magenta);
		CHECK(Image.GetPixel(28, 35) == Red);
		CHECK(Test.Renderer->GetStatistics().OutlinedMeshCount == 1);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}
}
