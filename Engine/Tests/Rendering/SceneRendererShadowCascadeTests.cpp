#include "Assets/TestAssets.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Rendering/CameraView.h"
#include "Rendering/DirectionalLightComponent.h"
#include "Rendering/Image.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/SceneRenderer.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/ShadowCascades.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/TestRendering.h"
#include "Rendering/TestSceneLighting.h"
#include "Rendering/TestSceneRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <memory>
#include <numbers>
#include <ostream>
#include <string>

// The view mode that shows which shadow map of a sun reaches each surface. The sun of these tests shines straight
// along the way the camera looks, onto squares that face both: a square is then in the sun's light all over, and
// in the shadow only of what stands straight between it and the camera's side of the scene.
//
// A square as far from the camera as it is wide twice over is 16 pixels wide in the picture of 64 by 64, and one
// that is so many of its distances to the side has its middle 32 pixels times that many from the middle column.

namespace
{
	const FColor Yellow(255, 255, 0);
	const FQuat NoRotation(1.0f, 0.0f, 0.0f, 0.0f);

	/** A scene renderer that shows shadow cascades, on a ground that no cascade has the colour of. */
	struct FCascadeViewTest : FSceneRenderTest
	{
		FCascadeViewTest()
			: FSceneRenderTest(ESceneViewMode::ShadowCascades)
		{
			Renderer->BackgroundColor = LinearMagenta;
		}

		/** Returns the cascades of the test camera's view. Where each ends is the same however a sun is turned. */
		FShadowCascades FindCascades() const
		{
			return FShadowCascades::Compute(
				MakeWideView(), 1.0f, NoRotation, Renderer->ShadowDistance, Renderer->ShadowMapSize);
		}

		/**
		 * Returns how far from the camera, along the way it looks, the middle of each cascade of a sun is, and then
		 * a distance half as far again as shadows reach.
		 */
		std::array<double, FShadowCascades::CascadeCount + 1> FindDepths() const
		{
			const FShadowCascades Cascades = FindCascades();
			std::array<double, FShadowCascades::CascadeCount + 1> Depths{};
			double Near = 0.0;
			for (std::size_t Index = 0; Index < Cascades.Cascades.size(); ++Index)
			{
				const double Far = static_cast<double>(Cascades.Cascades[Index].FarDistance);
				Depths[Index] = (Near + Far) * 0.5;
				Near = Far;
			}
			Depths.back() = static_cast<double>(Renderer->ShadowDistance) * 1.5;
			return Depths;
		}

		/**
		 * Adds a square that faces the camera, 16 pixels wide in the picture whatever its distance.
		 *
		 * @param Depth How far from the camera it is, along the way the camera looks.
		 * @param Across How far to the right its middle is, in depths: a quarter is 8 pixels.
		 * @param Upwards How far up its middle is, in depths.
		 * @param Parent The entity that the square is below, which is where the camera is and turned as it is. None
		 * for a camera that looks along -Z from the world's origin.
		 */
		WStaticMeshComponent* AddSquareAt(double Depth, double Across, double Upwards, WEntity* Parent = nullptr)
		{
			const FVector Location(Depth * Across, Depth * Upwards, -Depth);
			const FVector3f Size(static_cast<float>(Depth * 0.5));
			return AddSquare(*Scene.Get(), MakeTransform(Location, NoRotation, Size), LinearBlack, Parent);
		}
	};

	/**
	 * Returns the colour of a cascade as a surface shows it that a share of the sun's light falls on: half as bright
	 * with none of the light, whole with all of it, and between the two by the share.
	 *
	 * @param Whole The colour of the cascade, whose channels are all or nothing.
	 * @param Light The share of the light, from 0 to 1.
	 */
	FColor ShadeCascadeColor(FColor Whole, double Light)
	{
		// As a display encodes it: 188 of 255 for half the brightness.
		const uint8 Shaded = EncodeSrgb(0.5 + 0.5 * Light);
		const auto ShadeChannel = [Shaded](uint8 Channel) -> uint8
		{
			return Channel == 0 ? Channel : Shaded;
		};
		return FColor(ShadeChannel(Whole.R), ShadeChannel(Whole.G), ShadeChannel(Whole.B));
	}
}

TEST_SUITE("FSceneRenderer shadow cascades")
{
	TEST_CASE("Each cascade of the sun has a colour of its own, and what is beyond the shadows' reach is white")
	{
		FCascadeViewTest Test;
		AddSun(*Test.Scene.Get());
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		// Placed so that none stands between the sun and another: to the left, to the right and above each other.
		Test.AddSquareAt(Depths[0], -0.75, 0.0);
		Test.AddSquareAt(Depths[1], 0.25, 0.0);
		Test.AddSquareAt(Depths[2], 0.75, 0.0);
		Test.AddSquareAt(Depths[3], -0.25, 0.5);
		Test.AddSquareAt(Depths[4], 0.25, 0.5);

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(8, 32) == Red);
		CHECK(Image.GetPixel(40, 32) == Green);
		CHECK(Image.GetPixel(56, 32) == Blue);
		CHECK(Image.GetPixel(24, 16) == Yellow);
		CHECK(Image.GetPixel(40, 16) == White);
		// Where no surface is, the ground shows.
		CHECK(Image.GetPixel(24, 48) == Magenta);
		// The sun's shadow maps are drawn, and nothing is lit by it.
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == FShadowCascades::CascadeCount);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 5);
		CHECK(Test.Renderer->GetStatistics().DirectionalLightCount == 0);
		CHECK(Test.Renderer->GetStatistics().AmbientOcclusionPassCount == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A colour gives way to the next where its cascade ends, and to white at the shadow distance")
	{
		FCascadeViewTest Test;
		// The camera, the sun that shines the way it looks and the squares that face both are all turned alike.
		FQuat Rotation = NoRotation;
		SUBCASE("Seen along -Z")
		{
		}
		SUBCASE("Seen along a way that is none of the world's axes")
		{
			Rotation = Turn(100.0f, AxisY) * Turn(-25.0f, AxisX);
		}
		WEntity* const Pivot = Test.Scene->CreateEntity("Pivot");
		REQUIRE(Pivot != nullptr);
		Pivot->SetRelativeTransform(MakeTransform(FVector(0.0), Rotation));
		AddSun(*Test.Scene.Get(), Rotation);
		const double CascadeEnd = static_cast<double>(Test.FindCascades().Cascades[1].FarDistance);
		const double Reach = static_cast<double>(Test.Renderer->ShadowDistance);
		// A twentieth short of each end and a twentieth beyond it, at the sides of the picture, where a surface is
		// further from the camera's place than it is along the way the camera looks, by more than that.
		Test.AddSquareAt(CascadeEnd * 0.95, -0.75, 0.0, Pivot);
		Test.AddSquareAt(CascadeEnd * 1.05, 0.75, 0.0, Pivot);
		Test.AddSquareAt(Reach * 0.95, -0.25, 0.5, Pivot);
		Test.AddSquareAt(Reach * 1.05, 0.25, 0.5, Pivot);
		FCameraView View = MakeWideView();
		View.Rotation = Rotation;

		const FImage Image = Test.Render(View);

		CHECK(Image.GetPixel(8, 32) == Green);
		CHECK(Image.GetPixel(56, 32) == Blue);
		CHECK(Image.GetPixel(24, 16) == Yellow);
		CHECK(Image.GetPixel(40, 16) == White);
		CHECK(Image.GetPixel(24, 48) == Magenta);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A surface in the sun's shadow, and one that faces away from the sun, has half the brightness")
	{
		FCascadeViewTest Test;
		AddSun(*Test.Scene.Get());
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		Test.AddSquareAt(Depths[0], -0.75, 0.0);
		Test.AddSquareAt(Depths[1], 0.25, 0.0);
		REQUIRE(Test.Render(MakeWideView()).GetPixel(8, 32) == Red);
		REQUIRE(Test.Render(MakeWideView()).GetPixel(40, 32) == Green);

		SUBCASE("Behind something that the sun shines on first")
		{
			// Behind the camera, which does not see it, and straight between the sun and the first square: twice as
			// wide as that square, which leaves it left of the view's middle and so of the second square.
			const FVector Between(Depths[0] * -0.75, 0.0, 5.0);
			const FVector3f Size(static_cast<float>(Depths[0]));
			AddSquare(*Test.Scene.Get(), MakeTransform(Between, NoRotation, Size), LinearBlack);

			const FImage Image = Test.Render(MakeWideView());

			CheckPixel(Image, 8, 32, ShadeCascadeColor(Red, 0.0));
			CHECK(Image.GetPixel(40, 32) == Green);
		}
		SUBCASE("Facing away from the sun")
		{
			// A wall to the right of the camera that faces left and a little away from it: the camera, well to its
			// left, still sees its front, and the sun shines on its back.
			const FVector Beside(Depths[1] * 0.75, 0.0, -Depths[1]);
			const FVector3f Size(static_cast<float>(Depths[1] * 0.5));
			AddSquare(*Test.Scene.Get(), MakeTransform(Beside, Turn(-100.0f, AxisY), Size), LinearBlack);

			const FImage Image = Test.Render(MakeWideView());

			// Three quarters of its depth to the right is 24 pixels right of the middle.
			CheckPixel(Image, 56, 32, ShadeCascadeColor(Green, 0.0));
			CHECK(Image.GetPixel(8, 32) == Red);
			CHECK(Image.GetPixel(40, 32) == Green);
		}
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A surface that the sun falls on at a slant is darker than one that faces it, and brighter than a shadow")
	{
		FCascadeViewTest Test;
		AddSun(*Test.Scene.Get());
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		// Tilted back by half a right angle: it still faces the camera, and the sun falls on it at that slant.
		const FVector Location(Depths[0] * -0.75, 0.0, -Depths[0]);
		const FVector3f Size(static_cast<float>(Depths[0] * 0.5));
		AddSquare(*Test.Scene.Get(), MakeTransform(Location, Turn(-45.0f, AxisX), Size), LinearBlack);

		const FImage Image = Test.Render(MakeWideView());

		// Seven tenths of the light, which is 238 of 255 on a display, where none of it is 188: the surface is not in
		// its own shadow, which a shadow map that is read at a slant would put it in.
		CheckPixel(Image, 8, 32, ShadeCascadeColor(Red, std::numbers::sqrt2 / 2.0));
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("Without a sun that casts shadows, and with shadows switched off, every surface is white")
	{
		FCascadeViewTest Test;
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		Test.AddSquareAt(Depths[0], -0.75, 0.0);
		Test.AddSquareAt(Depths[2], 0.75, 0.0);
		SUBCASE("No light at all")
		{
		}
		SUBCASE("A sun that casts no shadows")
		{
			AddSun(*Test.Scene.Get())->bCastShadows = false;
		}
		SUBCASE("Lamps, which cast none, and more of them than light a picture")
		{
			for (int32 Index = 0; Index < FSceneRenderer::MaxPointLights + 1; ++Index)
			{
				AddLamp(*Test.Scene.Get(), FVector(0.0, 0.0, 1.0), 5.0f);
			}
		}
		SUBCASE("A sun, and no distance for its shadows to reach")
		{
			AddSun(*Test.Scene.Get());
			Test.Renderer->ShadowDistance = 0.0f;
		}
		SUBCASE("A sun, and nothing that casts a shadow")
		{
			AddSun(*Test.Scene.Get());
			for (WStaticMeshComponent* const Component : Test.Scene->GetComponents<WStaticMeshComponent>())
			{
				Component->bCastShadows = false;
			}
		}

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(8, 32) == White);
		CHECK(Image.GetPixel(56, 32) == White);
		CHECK(Image.GetPixel(32, 32) == Magenta);
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == 0);
		// Such a picture reads no lamp: it counts none, and warns of none that a lit picture has no room for.
		CHECK(Test.Renderer->GetStatistics().PointLightCount == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The cascades are those of the first sun that casts shadows, whatever suns come before and after it")
	{
		FCascadeViewTest Test;
		// The first sun casts none. The second shines along the way the camera looks. The first and the third shine
		// the other way, onto the backs of the squares, which would be shown in their own shadow by either.
		AddSun(*Test.Scene.Get(), Turn(180.0f, AxisY))->bCastShadows = false;
		AddSun(*Test.Scene.Get());
		AddSun(*Test.Scene.Get(), Turn(180.0f, AxisY));
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		Test.AddSquareAt(Depths[0], -0.75, 0.0);
		Test.AddSquareAt(Depths[1], 0.25, 0.0);

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(8, 32) == Red);
		CHECK(Image.GetPixel(40, 32) == Green);
		// Only the shadow maps that are shown are drawn: a lit picture would have those of the third sun too.
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == FShadowCascades::CascadeCount);
		Test.Renderer->ViewMode = ESceneViewMode::Lit;
		Test.Render(MakeWideView());
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == 2 * FShadowCascades::CascadeCount);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A mirrored mesh is shown in the colour of its cascade like any other")
	{
		FCascadeViewTest Test;
		AddSun(*Test.Scene.Get());
		const std::array<double, FShadowCascades::CascadeCount + 1> Depths = Test.FindDepths();
		const WStaticMeshComponent* const Mirrored = Test.AddSquareAt(Depths[1], 0.25, 0.0);
		// Mirrored from left to right, it still faces the camera and the sun, with its corners the other way around.
		FTransform Transform = Mirrored->GetOwner()->GetRelativeTransform();
		Transform.Scale.x = -Transform.Scale.x;
		Mirrored->GetOwner()->SetRelativeTransform(Transform);

		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(40, 32) == Green);
		CHECK(Image.GetPixel(8, 32) == Magenta);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A lit picture after one of the cascades is lit as before, and so is one of the cascades after it")
	{
		FCascadeViewTest Test;
		const FLinearColor Grey(0.25f, 0.25f, 0.25f);
		// A wall that fills the picture two metres ahead, where a pixel is a sixteenth of a metre, and a square of
		// half a metre one metre ahead, right of the middle: the columns 40 to 55 of the rows 24 to 39.
		AddSquare(*Test.Scene.Get(), MakeTransform(FVector(0.0, 0.0, -2.0), NoRotation, FVector3f(6.0f)), Grey);
		AddSquare(*Test.Scene.Get(), MakeTransform(FVector(0.5, 0.0, -1.0), NoRotation, FVector3f(0.5f)), Grey);
		// The first sun shines the way the camera looks: its shadow of the square is the columns 36 to 43 of the wall,
		// of which the square hides all but four. The second shines from the right at a third of a right angle, which
		// takes its shadow of the square 0.58 metres to the left, to the columns 27 to 34. Both are the rows 28 to 35.
		AddSun(*Test.Scene.Get());
		AddSun(*Test.Scene.Get(), Turn(30.0f, AxisY));
		// A lamp half a metre before the wall's upper left, which is far brighter for it than the lower left is.
		AddLamp(*Test.Scene.Get(), FVector(-1.0, 1.0, -1.5), 0.5f);
		const std::unique_ptr<FRenderTarget> Target = CreateTestTarget(*Test.Device, 64, 64);
		const FCameraView View = MakeWideView();
		std::string Error;

		// The same target is drawn lit, then with the cascades, then with each again.
		Test.Renderer->ViewMode = ESceneViewMode::Lit;
		REQUIRE(Test.Renderer->Render(*Test.Scene.Get(), View, *Target, Error));
		const FImage Lit = ReadTestTarget(*Target);
		// What a picture of the cascades leaves out is all in the lit one: the shadows of both suns, each of which
		// leaves the other's light, and the light of the lamp.
		const FColor InBothSuns = Lit.GetPixel(16, 48);
		REQUIRE(Lit.GetPixel(37, 32) != InBothSuns);
		REQUIRE(Lit.GetPixel(30, 32) != InBothSuns);
		REQUIRE(Lit.GetPixel(30, 32) != Lit.GetPixel(37, 32));
		REQUIRE(Lit.GetPixel(16, 16) != InBothSuns);
		CHECK(Test.Renderer->GetStatistics().DirectionalLightCount == 2);
		CHECK(Test.Renderer->GetStatistics().PointLightCount == 1);
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == 2 * FShadowCascades::CascadeCount);

		// Of the two shadows the first sun's is shown, and nothing of the lamp.
		Test.Renderer->ViewMode = ESceneViewMode::ShadowCascades;
		REQUIRE(Test.Renderer->Render(*Test.Scene.Get(), View, *Target, Error));
		const FImage Cascades = ReadTestTarget(*Target);
		CHECK(Cascades.GetPixel(16, 48) == Red);
		CHECK(Cascades.GetPixel(16, 16) == Red);
		CHECK(Cascades.GetPixel(30, 32) == Red);
		CheckPixel(Cascades, 37, 32, ShadeCascadeColor(Red, 0.0));
		CHECK(Test.Renderer->GetStatistics().ShadowMapCount == FShadowCascades::CascadeCount);

		Test.Renderer->ViewMode = ESceneViewMode::Lit;
		REQUIRE(Test.Renderer->Render(*Test.Scene.Get(), View, *Target, Error));
		CHECK(ReadTestTarget(*Target) == Lit);
		Test.Renderer->ViewMode = ESceneViewMode::ShadowCascades;
		REQUIRE(Test.Renderer->Render(*Test.Scene.Get(), View, *Target, Error));
		CHECK(ReadTestTarget(*Target) == Cascades);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}
}
