#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopCinema.hpp"

// See CoopCinema.hpp.
//
// A colour grade over the world, never over the HUD, the menus or the movies: the game's own film effect, nudged. For every view
// R_SetFilmInfo (0x5D30D0) copies the film of the level's vision set (or the r_filmTweak* dvars) into the view, applies
// r_desaturation / r_contrast / r_brightness and jumps to R_UpdateColorManipulation (0x5D2EF0, ecx = the view), which makes the
// shader's constants of it. The film is copied anew in every frame, so the nudge never adds up. The picture only: nothing of the
// simulation reads it, each PC has its own setting.

namespace Components
{
	namespace
	{
		struct Film // GfxFilm, 0x2C bytes, at 0x5648 of the view (GfxViewInfo)
		{
			bool enabled;
			float brightness;
			float contrast; // around mid grey: the constant is brightness + 0.5 - contrast / 2
			float desaturation;
			bool invert;
			float tintDark[3];
			float tintLight[3];
		};
		static_assert(sizeof(Film) == 0x2C);

		Game::dvar_s* coop_cinematic = nullptr;
		int views = 0, graded = 0;

		// more contrast, a little less colour, cooler shadows, warmer highlights; s: 0..1
		void Grade(Film& film, float s)
		{
			if (!film.enabled) // (a level without film: the game's values that change nothing, then the same nudge)
				film = { true, 0.0f, 1.0f, 0.0f, false, { 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f } };
			film.brightness -= 0.012f * s;
			film.contrast *= 1.0f + 0.15f * s;
			film.desaturation += (1.0f - film.desaturation) * 0.18f * s; // (the contrast alone makes the colours stronger)
			film.tintDark[0] *= 1.0f - 0.08f * s;
			film.tintDark[1] *= 1.0f - 0.01f * s;
			film.tintDark[2] *= 1.0f + 0.08f * s;
			film.tintLight[0] *= 1.0f + 0.06f * s;
			film.tintLight[1] *= 1.0f + 0.015f * s;
			film.tintLight[2] *= 1.0f - 0.07f * s;
		}

		void __fastcall ColorManipulation_Hook(unsigned char* view)
		{
			views++;
			const int percent = coop_cinematic ? coop_cinematic->current.integer : 0;
			if (percent > 0)
			{
				graded++;
				Grade(*reinterpret_cast<Film*>(view + 0x5648), static_cast<float>(percent) / 100.0f);
			}
			reinterpret_cast<void(__fastcall*)(unsigned char*)>(0x5D2EF0)(view);
		}
	}

	void CoopCinema::Install()
	{
		Scheduler::Once([]
		{
			coop_cinematic = Dvars::Register::Dvar_RegisterInt("coop_cinematic", "A cinematic colour grade of the world's picture "
				"(0 = off, 100 = the strongest; only on this PC)", 0, 0, 100, Game::saved);
		}, Scheduler::Pipeline::MAIN);
		Utils::Hook(0x5D31E4, ColorManipulation_Hook, HOOK_JUMP).install()->quick();
		// QA: the views drawn since the last question, and how many of them were graded
		Command::Add("coop_qa_cinema", [](Command::Params*)
		{
			Coop::Log("cinema: coop_cinematic %d, %d views, %d graded", coop_cinematic ? coop_cinematic->current.integer : -1, views, graded);
			views = graded = 0;
		});
	}
}
