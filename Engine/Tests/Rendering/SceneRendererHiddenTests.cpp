#include "Rendering/SceneRenderer.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/TestRendering.h"
#include "Rendering/TestSceneRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <doctest/doctest.h>

#include <ostream>

// With the wide test camera, a square of one metre two metres ahead covers the pixels 24 to 39 of 64 each way, and
// one 1.25 metres to its right the pixels 44 to 59 across, of the same rows.

namespace
{
	const FVector SquarePlace(0.0, 0.0, -2.0);
	const FVector BesidePlace(1.25, 0.0, -2.0);
}

TEST_SUITE("FSceneRenderer hidden entities")
{
	TEST_CASE("A hidden entity is not drawn, and an identifier that no entity has hides nothing")
	{
		FSceneRenderTest Test;
		const WStaticMeshComponent* const Square = AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		const FImage Shown = Test.Render(MakeWideView());
		REQUIRE(Shown.GetPixel(32, 32) == Red);

		Test.Renderer->HiddenEntities = {Square->GetOwner()->GetId()};
		const FImage Hidden = Test.Render(MakeWideView());
		CHECK(Hidden.GetPixel(32, 32) == Magenta);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 0);

		Test.Renderer->HiddenEntities = {123456789};
		CHECK(Test.Render(MakeWideView()) == Shown);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 1);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("What is below a hidden entity is hidden with it, and what is beside it is not")
	{
		FSceneRenderTest Test;
		WEntity* const Cart = Test.Scene->CreateEntity("Cart");
		REQUIRE(Cart != nullptr);
		WEntity* const Axle = Test.Scene->CreateEntity("Axle", Cart);
		REQUIRE(Axle != nullptr);
		AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed, Axle);
		AddSquare(*Test.Scene.Get(), MakeTransform(BesidePlace), LinearGreen);

		Test.Renderer->HiddenEntities = {Cart->GetId()};
		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(32, 32) == Magenta);
		CHECK(Image.GetPixel(52, 32) == Green);
		CHECK(Test.Renderer->GetStatistics().DrawnMeshCount == 1);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("A hidden entity has no line around it, also where it is outlined")
	{
		FSceneRenderTest Test;
		const WStaticMeshComponent* const Square = AddSquare(*Test.Scene.Get(), MakeTransform(SquarePlace), LinearRed);
		Test.Renderer->OutlinedEntities = {Square->GetOwner()->GetId()};
		Test.Renderer->OutlineColor = LinearBlue;
		REQUIRE(Test.Render(MakeWideView()).GetPixel(23, 32) == Blue);

		Test.Renderer->HiddenEntities = {Square->GetOwner()->GetId()};
		const FImage Image = Test.Render(MakeWideView());

		CHECK(Image.GetPixel(23, 32) == Magenta);
		CHECK(Image.GetPixel(32, 32) == Magenta);
		CHECK(Test.Renderer->GetStatistics().OutlinedMeshCount == 0);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}
}
