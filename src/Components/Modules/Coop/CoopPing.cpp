#include "STDInc.hpp"
#include "Coop.hpp"
#include "CoopNet.hpp"
#include "CoopLobby.hpp"
#include "CoopTexts.hpp"
#include "CoopPing.hpp"
#include "CoopSplit.hpp"

// Markers for the partner (MW2 Enhanced's "pings": its src/ping.c, src/markers.c and maps\_mw2coop_ping.gsc; the model there was
// Apex Legends' ping and its wheel). The key is Z (+coop_ping; bound once, on a PC whose config binds Z to nothing else):
// - a tap (let go within 250 ms): this PC's player sends the client command "mr -1 coop_ping_tap". The lockstep frames run a
//   player's client commands on both PCs at one tick (CoopNet Execute -> ClientCommand -> Cmd_MenuResponse_f: the notify
//   "menuresponse" on his entity), so maps/_coop_ping.gsc on both PCs picks the same thing he looks at and publishes the same
//   marker with coopmarkset();
// - held 250 ms: the wheel opens on this PC only (drawn here); the mouse moves its cursor while the view stays (RawMouse asks
//   WheelMouse); letting go sends "mr -1 coop_ping_w_<n>" for the sector under the cursor, nothing when the cursor is in the middle.
// On a gamepad the button is Back, and its look stick picks the sector (MW2 Enhanced's ping_pad); in single player Back stays what
// it was. In the split screen each player has his own key, wheel and view: player 2's commands go to the server in his think
// (CoopSplit::Player2Command), and each half draws the markers for its own player with its own placement (DrawView).
// The script keeps the markers' rules (what is marked, how long, how many); this file only draws them, each PC for its own view:
// the game's own icons (the ones the death screen and the HUD load on every level), the distance in metres under the icon (MW2
// Enhanced's markers.c), an arrow at the edge of the view when the marker is off it, and a line "<nick>: <what>" at the left of
// the view (coopmarkline). Nothing drawn here touches the simulation.
//
// The partner's own marker (MW2 Enhanced's: the Spec Ops partner icon with the distance, maps\_mw2coop_partner.gsc): DrawPartner.
//
// Script functions (both PCs call them alike, from the simulation):
//   coopmarkset( slot, kind, owner, entnum, pos [, title] )  slot 0..15; kind "enemy", "place", ...; owner 0 / 1 (the colour);
//                                                             entnum >= 0: follows that entity, pos is then the offset over its
//                                                             origin; entnum -1: pos is the place
//   coopmarkclear( slot )
//   coopmarkline( owner, kind [, title] )                     the line "<owner's nick>: <what>" on both PCs (5 s); title: a
//                                                             weapon's name (ASCII, the same in every language)

namespace Components
{
	namespace
	{
		constexpr int MAX_MARKS = 16;
		constexpr ULONGLONG HOLD_MS = 250;
		constexpr ULONGLONG LINE_MS = 5000;
		constexpr size_t MAX_LINES = 4;
		constexpr int WHEEL_SECTORS = 10; // (9 until 21 December: "need ammo" came over from MW2 Enhanced, as its 9th)
		constexpr float WHEEL_DEAD = 28.0f;   // virtual units from the middle: no choice inside
		constexpr float WHEEL_MAX = 150.0f;   // the cursor goes no farther
		constexpr float UNITS_TO_METRES = 0.0254f;

		const char* const WHEEL_KEYS[WHEEL_SECTORS] = { "T_PING_W_ENEMY", "T_PING_W_ATTACK", "T_PING_W_GO", "T_PING_W_WAIT",
			"T_PING_W_DANGER", "T_PING_W_FALLBACK", "T_PING_W_WATCH", "T_PING_W_COVER", "T_PING_W_NEEDAMMO", "T_PING_W_COME" };
		const char* const WHEEL_KINDS[WHEEL_SECTORS] = { "enemy", "attack", "go", "wait", "danger", "fallback", "watch", "cover", "needammo", "come" };

		struct Mark
		{
			bool used = false;
			std::string kind;
			int owner = 0;
			int ent = -1;
			float pos[3] = {};
			std::string title;
			float shown[3] = {};   // the drawn place: follows the entity's 20 Hz origin smoothly
			bool haveShown = false;
		};
		Mark marks[MAX_MARKS];

		struct Line
		{
			std::string text;
			ULONGLONG at = 0;
			float color[3] = {};
		};
		std::deque<Line> lines;

		// the partner's marker, by the player who sees it (both in the split screen)
		Game::dvar_s* coop_partner_marker = nullptr;
		struct Partner
		{
			Mark mark;             // the drawn place (chases his 20 Hz origin as a marker on an entity does)
			float alpha = 0.0f;
			bool isNear = false;
			ULONGLONG unseenAt = 0;
			ULONGLONG hurtAt = 0;
			int health = -1;
			int logged = -1;
		};
		Partner partners[2];

		// the key and the wheel: 0 this PC's player (in the split screen player 1), 1 the split screen's player 2
		struct Wheel
		{
			bool held = false;
			bool pad = false;      // held on a gamepad
			bool padDown = false;  // its button, for the edges
			ULONGLONG pressAt = 0;
			bool open = false;
			float cursor[2] = {};
		};
		Wheel wheels[2];
		ULONGLONG lastDraw = 0;
		float frameTime = 0.016f;

		// the view being drawn: whose, where
		int viewer = 0;
		Game::ScreenPlacement* viewPlace = nullptr; // null: the whole screen's

		Game::ScreenPlacement* Place()
		{
			return viewPlace ? viewPlace : Game::ScrPlace_GetUnsafeFullPlacement();
		}

		bool LevelRunning()
		{
			const auto* running = Dvars::Functions::Dvar_FindVar("sv_running");
			return running && running->current.enabled;
		}

		bool Usable()
		{
			return Coop::Players() >= 2 && LevelRunning() && Coop::GameClient(0);
		}

		bool CatcherBusy()
		{
			return Game::Key_IsCatcherActive(Game::KEYCATCH_UI) || Game::Key_IsCatcherActive(Game::KEYCATCH_CONSOLE);
		}

		// a reliable client command of this PC's player (clc.reliableCommands, as CL_AddReliableCommand does): in a session the
		// frames run it on both PCs at one tick (CoopNet TakeLocalReliable / SendInput)
		void SendCommand(const char* text)
		{
			int& seq = *reinterpret_cast<int*>(0x819678);
			const int ack = *reinterpret_cast<int*>(0x81967C);
			if (seq - ack >= 255)
				return;
			seq++;
			char* slot = reinterpret_cast<char*>(0x819680 + ((seq & 0xFF) << 10));
			_snprintf_s(slot, 1024, _TRUNCATE, "%s", text);
			Coop::Log("ping: sent %s", text);
		}

		bool IsRed(const std::string& k)
		{
			return k == "enemy" || k == "enemy_vehicle" || k == "enemy_turret" || k == "danger" || k == "grenade" || k == "mine" ||
				k.find("explosive") != std::string::npos;
		}

		bool IsItem(const std::string& k)
		{
			return k == "weapon" || k == "ammo" || k == "needammo";
		}

		void ColorOf(const std::string& k, int owner, float* c)
		{
			if (IsRed(k))
			{
				c[0] = 1.0f; c[1] = 0.25f; c[2] = 0.2f;
			}
			else if (k == "attack" || k == "fallback")
			{
				c[0] = 1.0f; c[1] = 0.55f; c[2] = 0.1f;
			}
			else if (IsItem(k))
			{
				c[0] = 1.0f; c[1] = 1.0f; c[2] = 0.3f;
			}
			else if (owner == 1)
			{
				c[0] = 0.635f; c[1] = 0.929f; c[2] = 0.604f; // player 2: the partner green of the IW games
			}
			else
			{
				c[0] = 0.4f; c[1] = 0.75f; c[2] = 1.0f;      // player 1: blue
			}
		}

		// the icon: materials every SP level has (CG_RegisterGraphics' cgMedia, maps\_load's death screen icons)
		const char* MaterialOf(const std::string& k)
		{
			if (k == "grenade" || k == "mine")
				return "hud_grenadeicon";
			if (k == "explosive_car")
				return "hud_burningcaricon";
			if (k.find("explosive") != std::string::npos)
				return "hud_burningbarrelicon";
			if (IsItem(k))
				return "hint_usable";
			return "objective";
		}

		float IconSize(const std::string& k)
		{
			if (k == "grenade" || k == "mine" || k.find("explosive") != std::string::npos)
				return 22.0f;
			return 14.0f;
		}

		Game::Material* FindMaterial(const char* name)
		{
			static std::unordered_map<std::string, Game::Material*> cache;
			const auto it = cache.find(name);
			if (it != cache.end())
				return it->second;
			Game::Material* m = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_MATERIAL, name).material;
			cache[name] = m;
			return m;
		}

		// what was marked, in this game's language ("enemy!", "M4A1 here"; T_PING_<KIND> of cod4coop.str)
		std::string LineText(const std::string& kind, const std::string& title)
		{
			std::string key = "T_PING_" + Utils::String::ToUpper(kind);
			if (kind == "explosive_barrel" || kind == "explosive_car")
				key = "T_PING_EXPLOSIVE";
			std::string f = CoopLobby::Tr(key.c_str());
			if (f == key)
				f = CoopLobby::Tr("T_PING_PLACE");
			const size_t at = f.find("%s");
			if (at != std::string::npos)
				f.replace(at, 2, title.empty() ? "?" : title);
			return f;
		}

		void AddLine(int owner, const std::string& kind, const std::string& title)
		{
			Line l;
			l.text = CoopNet::NickForDraw(owner) + ": " + LineText(kind, title);
			l.at = GetTickCount64();
			ColorOf(kind, owner, l.color);
			if (!IsRed(kind) && kind != "attack" && kind != "fallback" && !IsItem(kind))
				ColorOf("place", owner, l.color);
			lines.push_back(l);
			while (lines.size() > MAX_LINES)
				lines.pop_front();
		}

		// world -> this placement's virtual units (the engine's own mapping, as the name tags do: CoopNet DrawNameTags); false when
		// behind the view. dir: the point's direction on the screen from the middle (for the edge arrow), also when behind.
		bool Project(const float* world, float& sx, float& sy, float& dirX, float& dirY)
		{
			const auto& rd = Game::cgs->refdef;
			const float d[3] = { world[0] - rd.vieworg[0], world[1] - rd.vieworg[1], world[2] - rd.vieworg[2] };
			float proj[3];
			for (int i = 0; i < 3; i++)
				proj[i] = d[0] * rd.viewaxis[i][0] + d[1] * rd.viewaxis[i][1] + d[2] * rd.viewaxis[i][2];
			dirX = -proj[1]; // right of the view: +
			dirY = proj[2];  // above it: + (the edge pointer draws y up; it had the sign turned, QA ping3: a marker at the feet
			                 // pointed up)
			if (proj[0] < 1.0f || rd.tanHalfFovX <= 0.0f || rd.tanHalfFovY <= 0.0f)
				return false;
			auto* const placement = Place();
			const float realX = placement->realViewportSize[0] * 0.5f * (1.0f - proj[1] / rd.tanHalfFovX / proj[0]);
			const float realY = placement->realViewportSize[1] * 0.5f * (1.0f - proj[2] / rd.tanHalfFovY / proj[0]);
			sx = (realX - placement->realViewableMin[0]) / placement->scaleVirtualToReal[0];
			sy = (realY - placement->realViewableMin[1]) / placement->scaleVirtualToReal[1];
			return true;
		}

		void DrawText(const char* text, float x, float y, float scale, const float* color, bool centred)
		{
			auto* const placement = Place();
			Game::Font_s* font = Game::R_RegisterFont("fonts/normalFont", sizeof("fonts/normalFont"));
			const float glow[4] = { 0.0f, 0.0f, 0.0f, color[3] * 0.7f };
			if (centred)
				x -= static_cast<float>(Game::UI_TextWidth(text, 0, font, scale)) / 2.0f;
			Game::UI_DrawTextWithGlow(1, 1, placement, text, font, x, y, scale, color, 3, glow, 0, 0);
		}

		void DrawPic(const char* material, float x, float y, float w, float h, const float* color)
		{
			Game::Material* m = FindMaterial(material);
			if (!m)
				return;
			Game::UI_DrawHandlePic(color, Place(), x, y, w, h, 1, 1, m);
		}

		// CL_DrawStretchPicPhysicalRotateXY 0x437BF0: the colour in ECX, ten stack arguments (x, y, w, h, s0, t0, s1, t1, angle in
		// degrees, material), real pixels (Game::CL_DrawStretchPicPhysicalRotateXY's typedef has the colour on the stack: unused
		// upstream, and wrong: its first use read the colour from the material pointer's place, QA ping1)
		void DrawRotated(float x, float y, float w, float h, float angle, const float* color, Game::Material* material)
		{
			const float s0 = 0.0f, t0 = 0.0f, s1 = 1.0f, t1 = 1.0f;
			__asm
			{
				push material
				push angle
				push t1
				push s1
				push t0
				push s0
				push h
				push w
				push y
				push x
				mov ecx, color
				mov eax, 0x437BF0
				call eax
				add esp, 0x28
			}
		}

		void MarkPlace(Mark& m, float* out, float dt)
		{
			float target[3] = { m.pos[0], m.pos[1], m.pos[2] };
			if (m.ent >= 0)
			{
				const float* o = reinterpret_cast<const float*>(Coop::Entity(m.ent) + 0xE0); // r.currentOrigin
				for (int i = 0; i < 3; i++)
					target[i] = o[i] + m.pos[i];
			}
			if (!m.haveShown || m.ent < 0)
			{
				for (int i = 0; i < 3; i++)
					m.shown[i] = target[i];
				m.haveShown = true;
			}
			else
			{
				// the server's origin moves in 50 ms steps: chase it (time constant 50 ms), jump when it went far (a teleport)
				const float dx = target[0] - m.shown[0], dy = target[1] - m.shown[1], dz = target[2] - m.shown[2];
				const float k = dx * dx + dy * dy + dz * dz > 300.0f * 300.0f ? 1.0f : std::min(1.0f, dt / 0.05f);
				for (int i = 0; i < 3; i++)
					m.shown[i] += (target[i] - m.shown[i]) * k;
			}
			for (int i = 0; i < 3; i++)
				out[i] = m.shown[i];
		}

		// where a marker of the world goes in this view: its place, or the edge of the view towards it (dir: out of the view)
		struct Spot
		{
			bool onScreen = false;
			float x = 0, y = 0;
			float dirX = 0, dirY = 0;
			int metres = 0;
		};

		bool Locate(const float* world, Spot& s)
		{
			auto* const placement = Place();
			if (!placement || placement->scaleVirtualToReal[0] <= 0.0f || placement->scaleVirtualToReal[1] <= 0.0f)
				return false;
			const float vw = placement->realViewportSize[0] / placement->scaleVirtualToReal[0];
			const float vh = placement->realViewportSize[1] / placement->scaleVirtualToReal[1];
			const auto& rd = Game::cgs->refdef;
			const float d[3] = { world[0] - rd.vieworg[0], world[1] - rd.vieworg[1], world[2] - rd.vieworg[2] };
			s.metres = static_cast<int>(std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * UNITS_TO_METRES + 0.5f);
			float dirX = 0, dirY = 0;
			const bool front = Project(world, s.x, s.y, dirX, dirY);
			const float margin = 24.0f;
			s.onScreen = front && s.x >= margin && s.x <= vw - margin && s.y >= margin && s.y <= vh - margin;
			if (s.onScreen)
				return true;
			// at the edge, towards it: on an ellipse inside the view (the IW games' offscreen pointers)
			float len = std::sqrt(dirX * dirX + dirY * dirY);
			if (len < 0.0001f)
			{
				dirX = 0.0f;
				dirY = -1.0f;
				len = 1.0f;
			}
			s.dirX = dirX / len;
			s.dirY = dirY / len;
			// (further from the bottom edge: the compass)
			const float rx = vw * 0.5f - margin - 8.0f, ry = vh * 0.5f - margin - (dirY < 0.0f ? 56.0f : 8.0f);
			const float t = 1.0f / std::sqrt((s.dirX * s.dirX) / (rx * rx) + (s.dirY * s.dirY) / (ry * ry));
			s.x = vw * 0.5f + s.dirX * t;
			s.y = vh * 0.5f - s.dirY * t;
			return true;
		}

		// a picture turned round its middle: (x, y) its middle and its size in virtual units, the angle in degrees clockwise
		void DrawTurned(const char* material, float x, float y, float size, float angle, const float* color)
		{
			Game::Material* m = FindMaterial(material);
			if (!m)
				return;
			auto* const placement = Place();
			const float px = x * placement->scaleVirtualToReal[0] + placement->realViewableMin[0];
			const float py = y * placement->scaleVirtualToReal[1] + placement->realViewableMin[1];
			const float w = size * placement->scaleVirtualToReal[0], h = size * placement->scaleVirtualToReal[1];
			DrawRotated(px - w / 2.0f, py - h / 2.0f, w, h, angle, color, m);
		}

		// the pointer beyond an icon at the edge of the view, pointing out
		void DrawEdgePointer(const Spot& s, float iconSize, const float* color)
		{
			DrawTurned("hud_offscreenobjectivepointer", s.x + s.dirX * (iconSize * 0.5f + 9.0f), s.y - s.dirY * (iconSize * 0.5f + 9.0f), 12.0f,
				std::atan2(s.dirX, s.dirY) * 57.2957795f, color); // 0 = up, clockwise
		}

		void DrawDistance(const Spot& s, float iconSize, float alpha)
		{
			char dist[32];
			snprintf(dist, sizeof(dist), CoopTexts::GameFormat("T_PING_METRES", "d").c_str(), s.metres);
			const float tc[4] = { 1.0f, 1.0f, 1.0f, alpha };
			DrawText(dist, s.x, s.y + iconSize / 2.0f + 11.0f, 0.25f, tc, true);
		}

		void DrawMarks(float dt)
		{
			for (Mark& m : marks)
			{
				if (!m.used)
					continue;
				// "need ammo" over a player's own head is for his partner only (MW2 Enhanced's make(): viewer == self is skipped)
				if (m.kind == "needammo" && m.owner == viewer)
					continue;
				float world[3];
				MarkPlace(m, world, dt);
				Spot s;
				if (!Locate(world, s))
					return;
				float c3[3];
				ColorOf(m.kind, m.owner, c3);
				const float color[4] = { c3[0], c3[1], c3[2], 0.95f };
				const float size = IconSize(m.kind);
				DrawPic(MaterialOf(m.kind), s.x - size / 2.0f, s.y - size / 2.0f, size, size, color);
				if (!s.onScreen)
					DrawEdgePointer(s, size, color);
				DrawDistance(s, size, 0.85f);
			}
		}

		int DvarInt(const char* name)
		{
			const auto* d = Dvars::Functions::Dvar_FindVar(name);
			if (!d)
				return 0;
			switch (d->type)
			{
			case Game::dvar_type::string: return d->current.string ? std::atoi(d->current.string) : 0;
			case Game::dvar_type::boolean: return d->current.enabled ? 1 : 0;
			default: return d->current.integer;
			}
		}

		// The partner's marker, as MW2's Spec Ops and MW2 Enhanced show him (maps\_coop.gsc friendlyIcon: the green diamond pinned to
		// the edge of the view while he is off it, orange for half a second when he is hit; maps\_mw2coop_partner.gsc: the distance
		// on it, gone while he is nearer than 5 m; src/markers.c). Here also while he is in the view with his head out of sight, behind
		// a wall (his nickname is over his head only in sight: CoopNet DrawNameTags). While he is down: the health icon on him and at
		// the edge at any distance, yellow, then orange and red as his bleed-out time runs out, white while he is being revived.
		// Not where a scene hides his body (coop_tag<n>), while this PC watches his camera, or with the HUD gone (the compass dvar
		// is 0 in a scene). In the split screen in both views, as the game's own waypoints do there in MW2.
		void DrawPartner(float dt)
		{
			const int me = viewer;
			const int other = 1 - me;
			Partner& p = partners[me];
			const bool allowed = coop_partner_marker && coop_partner_marker->current.enabled && !CatcherBusy() &&
				!CoopNet::Watching(me) && DvarInt(other ? "coop_tag1" : "coop_tag0");
			if (!allowed)
			{
				p.alpha = 0.0f;
				p.mark.haveShown = false;
				return;
			}
			const ULONGLONG now = GetTickCount64();
			const auto* ent = reinterpret_cast<const Game::gentity_s*>(Coop::Entity(other));
			const bool down = Coop::Downed(other);
			const float* origin = reinterpret_cast<const float*>(Coop::GameClient(other) + 0x1C); // ps.origin
			p.mark.ent = other;
			p.mark.pos[0] = p.mark.pos[1] = 0.0f;
			p.mark.pos[2] = down ? 24.0f : 48.0f;
			float world[3];
			MarkPlace(p.mark, world, dt);
			Spot s;
			if (!Locate(world, s))
				return;

			const float* eye = Game::cgs->refdef.vieworg;
			const float d[3] = { origin[0] - eye[0], origin[1] - eye[1], origin[2] + 56.0f - eye[2] };
			const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * UNITS_TO_METRES;
			p.isNear = dist < 5.0f || (p.isNear && dist < 5.3f);
			if (DvarInt(other ? "coop_tagvis1" : "coop_tagvis0"))
				p.unseenAt = 0;
			else if (!p.unseenAt)
				p.unseenAt = now;
			const bool unseen = p.unseenAt && now - p.unseenAt > 700;
			if (p.health >= 0 && ent->health < p.health)
				p.hurtAt = now;
			p.health = ent->health;

			const bool show = down || (ent->health > 0 && !p.isNear && DvarInt("compass") && (!s.onScreen || unseen));
			const float step = dt / 0.25f;
			p.alpha = show ? std::min(1.0f, p.alpha + step) : std::max(0.0f, p.alpha - step);
			{
				// (the log: what is shown, as it changes)
				const int state = !show ? 0 : (down ? 4 : 0) + (s.onScreen ? 2 : 1);
				if (state != p.logged)
				{
					p.logged = state;
					const char* const names[] = { "off", "at the edge", "on him, out of sight", "", "", "down, at the edge", "down, on him" };
					Coop::LogQuiet("partner marker%s: %s, %d m", CoopSplit::TwoViews() || viewPlace ? (me ? " (player 2's view)" : " (player 1's view)") : "",
						names[state], s.metres);
				}
			}
			if (p.alpha <= 0.0f)
				return;
			if (down)
			{
				const int left = DvarInt(other ? "coop_downtime1" : "coop_downtime0");
				const bool revived = DvarInt(other ? "coop_revive1" : "coop_revive0") > 0;
				const float pulse = revived ? 1.0f : 0.75f + 0.25f * std::sin(static_cast<float>(now % 6283) * 0.006f);
				float color[4] = { 1.0f, 1.0f, 1.0f, p.alpha * pulse };
				if (!revived)
				{
					color[1] = left > 20 ? 1.0f : left > 10 ? 0.65f : 0.2f; // (MW2's level.coop_icon_yellow, _orange, _red)
					color[2] = 0.2f;
				}
				const float size = 22.0f;
				DrawPic("hint_health", s.x - size / 2.0f, s.y - size / 2.0f, size, size, color);
				if (!s.onScreen)
					DrawEdgePointer(s, size, color);
				DrawDistance(s, size, 0.85f * p.alpha);
				return;
			}
			const bool hurt = p.hurtAt && now - p.hurtAt < 500;
			const float a = p.alpha * (s.onScreen ? 0.6f : 0.9f);
			const float back[4] = { 0.0f, 0.0f, 0.0f, a * 0.6f };
			const float color[4] = { hurt ? 1.0f : 0.635f, hurt ? 0.65f : 0.929f, hurt ? 0.2f : 0.604f, a };
			const float size = 8.0f;
			DrawTurned("white", s.x, s.y, size + 2.5f, 45.0f, back);
			DrawTurned("white", s.x, s.y, size, 45.0f, color);
			if (!s.onScreen)
				DrawEdgePointer(s, size + 3.0f, color);
			DrawDistance(s, size + 3.0f, a);
		}

		void DrawLines()
		{
			const ULONGLONG now = GetTickCount64();
			while (!lines.empty() && now - lines.front().at >= LINE_MS)
				lines.pop_front();
			const auto* const placement = Place();
			const float vh = placement->realViewportSize[1] / placement->scaleVirtualToReal[1];
			// (270 of the whole screen's 480; in a half with the larger HUD above a pad player's action slots)
			float y = vh * (vh < 400.0f ? 0.36f : 0.5625f);
			for (const Line& l : lines)
			{
				const ULONGLONG age = now - l.at;
				const float a = age > LINE_MS - 1000 ? static_cast<float>(LINE_MS - age) / 1000.0f : 1.0f;
				const float color[4] = { l.color[0], l.color[1], l.color[2], a };
				DrawText(l.text.c_str(), 14.0f, y, 0.3f, color, false);
				y += 16.0f;
			}
		}

		int WheelSector(const Wheel& w)
		{
			const float* const cursor = w.cursor;
			const float len = std::sqrt(cursor[0] * cursor[0] + cursor[1] * cursor[1]);
			if (len < WHEEL_DEAD)
				return -1;
			float a = std::atan2(cursor[0], -cursor[1]) * 57.2957795f; // 0 = up, clockwise
			if (a < 0.0f)
				a += 360.0f;
			const float step = 360.0f / WHEEL_SECTORS;
			return static_cast<int>((a + step / 2.0f) / step) % WHEEL_SECTORS;
		}

		void DrawWheel(const Wheel& w)
		{
			auto* const placement = Place();
			const float vw = placement->realViewportSize[0] / placement->scaleVirtualToReal[0];
			const float vh = placement->realViewportSize[1] / placement->scaleVirtualToReal[1];
			const float cx = vw * 0.5f, cy = vh * 0.5f;
			const float k = std::min(1.0f, vh / 400.0f); // (a half with a larger HUD has fewer units: the wheel still fits)
			const int sel = WheelSector(w);
			const int me = viewer;
			const float step = 6.2831853f / WHEEL_SECTORS;
			for (int i = 0; i < WHEEL_SECTORS; i++)
			{
				const float x = cx + std::sin(i * step) * 200.0f * k; // (10 boxes of 116 x 24 round an ellipse this big do not touch)
				const float y = cy - std::cos(i * step) * 130.0f * k;
				float box[4] = { 0.0f, 0.0f, 0.0f, 0.55f };
				if (i == sel)
				{
					float c3[3];
					ColorOf(WHEEL_KINDS[i], me, c3);
					box[0] = c3[0] * 0.7f;
					box[1] = c3[1] * 0.7f;
					box[2] = c3[2] * 0.7f;
					box[3] = 0.9f;
				}
				DrawPic("white", x - 58.0f * k, y - 12.0f * k, 116.0f * k, 24.0f * k, box);
				const float tc[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
				DrawText(CoopLobby::Tr(WHEEL_KEYS[i]).c_str(), x, y + 6.0f * k, 0.3f * k, tc, true);
			}
			const float dot[4] = { 1.0f, 1.0f, 1.0f, 0.9f };
			DrawPic("white", cx + w.cursor[0] * k - 3.0f, cy + w.cursor[1] * k - 3.0f, 6.0f, 6.0f, dot);
			const float hc[4] = { 1.0f, 1.0f, 1.0f, 0.8f };
			DrawText(CoopLobby::Tr("T_PING_W_HINT").c_str(), cx, cy + 160.0f * k, 0.3f * k, hc, true);
		}

		void Send(int local, const char* text)
		{
			if (local)
				CoopSplit::Player2Command(text);
			else
				SendCommand(text);
		}

		void Press(int local, bool pad)
		{
			Wheel& w = wheels[local];
			if (!Usable() || CatcherBusy() || w.held)
				return;
			w.held = true;
			w.pad = pad;
			w.pressAt = GetTickCount64();
			w.open = false;
		}

		void Release(int local)
		{
			Wheel& w = wheels[local];
			if (!w.held)
				return;
			const bool open = w.open;
			w.held = w.open = false;
			if (!Usable())
				return;
			if (!open)
			{
				Send(local, "mr -1 coop_ping_tap");
				return;
			}
			const int sel = WheelSector(w);
			if (sel >= 0)
				Send(local, Utils::String::VA("mr -1 coop_ping_w_%s", WHEEL_KINDS[sel]));
			else
				Coop::Log("ping: wheel closed with no choice");
		}

		// the markers of one view (viewer, viewPlace), the markers' own time going on by dt
		void DrawAll(int local, float dt)
		{
			if (*reinterpret_cast<int*>(0xE19904)) // the mission failed screen is up
				return;
			DrawPartner(frameTime);
			DrawMarks(dt);
			DrawLines();
			if (wheels[local].open && !CatcherBusy())
				DrawWheel(wheels[local]);
		}

		int ArgInt(unsigned int i, int def)
		{
			return static_cast<unsigned int>(Game::Scr_GetNumParam()) > i ? Game::Scr_GetInt(i) : def;
		}

		void ArgVector(unsigned int i, float* dst)
		{
			__asm
			{
				mov eax, i
				mov ecx, dst
				mov edx, 0x558720 // Scr_GetVector( index in EAX, out in ECX )
				call edx
				ASM_CALL_LOSES_SSE
			}
		}
	}

	bool CoopPing::WheelMouse(int dx, int dy, int local)
	{
		Wheel& w = wheels[local];
		if (!w.open)
			return false;
		w.cursor[0] += static_cast<float>(dx) * 0.6f;
		w.cursor[1] += static_cast<float>(dy) * 0.6f;
		const float len = std::sqrt(w.cursor[0] * w.cursor[0] + w.cursor[1] * w.cursor[1]);
		if (len > WHEEL_MAX)
		{
			w.cursor[0] *= WHEEL_MAX / len;
			w.cursor[1] *= WHEEL_MAX / len;
		}
		return true;
	}

	void CoopPing::Key(int local, bool down)
	{
		if (down)
			Press(local, false);
		else if (!wheels[local].pad)
			Release(local);
	}

	bool CoopPing::PadButton(int local, bool down)
	{
		Wheel& w = wheels[local];
		if (down == w.padDown)
			return w.held && w.pad;
		w.padDown = down;
		if (down)
		{
			Press(local, true);
			return w.held && w.pad;
		}
		if (!w.held || !w.pad)
			return false;
		Release(local);
		return true;
	}

	bool CoopPing::PadStick(int local, float x, float y)
	{
		Wheel& w = wheels[local];
		if (!w.held || !w.pad || !w.open)
			return false;
		const float len = std::sqrt(x * x + y * y);
		if (len > 0.5f) // (pushed half way: its direction; let go to the middle, the sector stays)
		{
			w.cursor[0] = x / len * 100.0f;
			w.cursor[1] = -y / len * 100.0f;
		}
		return true;
	}

	void CoopPing::OnLevelStart()
	{
		for (Mark& m : marks)
			m = Mark();
		lines.clear();
		for (int i = 0; i < 2; i++)
		{
			wheels[i].held = wheels[i].open = false;
			partners[i] = Partner();
		}
	}

	void CoopPing::Draw()
	{
		const ULONGLONG now = GetTickCount64();
		frameTime = lastDraw && now > lastDraw ? std::min(0.2f, static_cast<float>(now - lastDraw) / 1000.0f) : 0.016f;
		lastDraw = now;
		const bool usable = Usable() && Game::cgs;
		for (int i = 0; i < 2; i++)
		{
			Wheel& w = wheels[i];
			if (!usable || CatcherBusy()) // (a menu or the console came up: nothing is marked)
				w.held = w.open = false;
			else if (w.held && !w.open && now - w.pressAt >= HOLD_MS)
			{
				w.open = true;
				w.cursor[0] = w.cursor[1] = 0.0f;
				Coop::Log("ping: wheel open%s", i ? " (player 2)" : "");
			}
		}
		if (!usable || CoopSplit::TwoViews())
			return;
		viewer = CoopNet::Active() ? CoopNet::LocalClient() : 0;
		viewPlace = nullptr;
		DrawAll(0, frameTime);
	}

	void CoopPing::DrawView(int player, Game::ScreenPlacement* placement)
	{
		if (!Usable() || !Game::cgs || !placement)
			return;
		viewer = player ? 1 : 0;
		viewPlace = placement;
		DrawAll(viewer, viewer ? 0.0f : frameTime); // (the markers move once a frame, for both views)
		viewPlace = nullptr;
	}

	void CoopPing::Install()
	{
		Command::Add("+coop_ping", [](Command::Params*) { CoopPing::Key(0, true); });
		Command::Add("-coop_ping", [](Command::Params*) { CoopPing::Key(0, false); });
		// QA: the open wheel's cursor on sector n (0 = the top, clockwise), as a mouse move there would put it
		Command::Add("coop_ping_qa_cursor", [](Command::Params* params)
		{
			Wheel& w = wheels[0];
			if (!w.open || params->size() < 2)
				return;
			const int s = std::atoi(params->get(1));
			const float a = 6.2831853f * static_cast<float>(s) / WHEEL_SECTORS;
			w.cursor[0] = std::sin(a) * 100.0f;
			w.cursor[1] = -std::cos(a) * 100.0f;
			Coop::Log("ping: QA cursor on sector %d (%s)", WheelSector(w), WheelSector(w) >= 0 ? WHEEL_KINDS[WheelSector(w)] : "none");
		});

		// Z for the markers, once: where this PC's config binds Z to nothing (coop_ping_bound remembers it was done; a player who
		// unbinds it later keeps his choice)
		Events::OnDvarInit([]
		{
			Dvars::Register::Dvar_RegisterBool("coop_ping_bound", "Co-op: the marker key (Z) was bound once", false, Game::saved);
			coop_partner_marker = Dvars::Register::Dvar_RegisterBool("coop_partner_marker",
				"Co-op: the marker that shows where your partner is, with the distance", true, Game::saved);
		});
		Scheduler::Loop([]
		{
			static bool done = false;
			if (done)
				return;
			const auto* bound = Dvars::Functions::Dvar_FindVar("coop_ping_bound");
			if (!bound)
				return;
			done = true;
			if (bound->current.enabled)
				return;
			const Game::KeyState& z = Game::playerKeys[0].keys['z'];
			if (!z.binding || !*z.binding)
				Command::Execute("bind z +coop_ping", false);
			Command::Execute("seta coop_ping_bound 1", false);
			Coop::Log("ping: Z %s", (!z.binding || !*z.binding) ? "bound to +coop_ping" : "already bound: left as it is");
		}, Scheduler::Pipeline::MAIN, 2000ms);

		GSC::AddFunction("coopmarkset", []()
		{
			const int slot = ArgInt(0, -1);
			if (slot < 0 || slot >= MAX_MARKS || Game::Scr_GetNumParam() < 5)
				return;
			Mark& m = marks[slot];
			m = Mark();
			m.used = true;
			m.kind = Game::Scr_GetString(1);
			m.owner = ArgInt(2, 0) ? 1 : 0;
			m.ent = ArgInt(3, -1);
			if (m.ent >= 0x880)
				m.ent = -1;
			ArgVector(4, m.pos);
			if (Game::Scr_GetNumParam() > 5)
				m.title = Game::Scr_GetString(5);
		}, false);
		GSC::AddFunction("coopmarkclear", []()
		{
			const int slot = ArgInt(0, -1);
			if (slot >= 0 && slot < MAX_MARKS)
				marks[slot] = Mark();
		}, false);
		GSC::AddFunction("coopmarkline", []()
		{
			if (Game::Scr_GetNumParam() < 2)
				return;
			const int owner = ArgInt(0, 0) ? 1 : 0;
			const std::string kind = Game::Scr_GetString(1);
			const std::string title = Game::Scr_GetNumParam() > 2 ? Game::Scr_GetString(2) : "";
			AddLine(owner, kind, title);
		}, false);
	}
}
