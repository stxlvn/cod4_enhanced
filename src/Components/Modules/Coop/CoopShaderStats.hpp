#pragma once

namespace Components
{
	// QA: how many Direct3D shaders the game makes and how many of them it made before (MW2 Enhanced's shader cache check;
	// see CoopShaderStats.cpp).
	struct CoopShaderStats
	{
		static void Install();
	};
}
