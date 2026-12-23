#include "STDInc.hpp"
#include "CoopScripts.hpp"
#include "CoopMapCheck.hpp"
#include "CoopScriptStack.hpp"
#include <map>
#include <set>

// Load-time patches of the game's own scripts (no game script is shipped): the text of a rawfile is changed when the script
// compiler asks for it. Scr_ReadFile_FastFile 0x54A620 looks the script up with DB_FindXAssetHeader(ASSET_TYPE_RAWFILE 0x1F, name)
// at 0x54A653 and parses rawfile->buffer in place; the hook returns a patched copy instead.
// Two kinds: a few rules for patterns all over the game (getent of the player, attacker == level.player, the player's threat
// bias group, the developer scripts' stubs) are code below; the text patches of single places are data, in
// cod4coop/patches/<script>.patch (LoadTextPatches).
// Only for a level with two players (Coop::LoadingTwoPlayers): alone the game runs its own scripts, so its saves keep the
// stock script checksum (a save made with other scripts is refused: "Save game saved with different script files"; the
// owner's plain-game save did not load under the mod, 2026-11-27).

namespace Components
{
	namespace
	{
		struct RawFile
		{
			const char* name;
			int len;
			const char* buffer;
		};

		struct Patched
		{
			std::string name;
			std::string text;
			RawFile raw;
		};

		std::unordered_map<std::string, std::unique_ptr<Patched>> cache;

		bool IsSpace(char c)
		{
			return c == ' ' || c == '\t' || c == '\r' || c == '\n';
		}

		// Matches lit (a token sequence where ' ' means optional whitespace) at s[i]; returns the end or npos.
		size_t MatchLoose(const std::string& s, size_t i, const char* lit)
		{
			for (const char* p = lit; *p; p++)
			{
				if (*p == ' ')
				{
					while (i < s.size() && IsSpace(s[i]))
						i++;
					continue;
				}
				if (i >= s.size() || std::tolower(static_cast<unsigned char>(s[i])) != *p)
					return std::string::npos;
				i++;
			}
			return i;
		}

		// getent( "player", "classname" ) -> getentarray( "player", "classname" )[0]: the same for one player, and no
		// "getent used with more than one entity" error once player 2 exists.
		int PatchGetEntPlayer(std::string& text)
		{
			int n = 0;
			size_t pos = 0;
			while ((pos = text.find("etent", pos)) != std::string::npos)
			{
				const size_t start = pos - 1;
				if (pos == 0 || std::tolower(static_cast<unsigned char>(text[start])) != 'g' ||
					(start > 0 && (std::isalnum(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '_')))
				{
					pos++;
					continue;
				}
				const size_t end = MatchLoose(text, start, "getent ( \"player\" , \"classname\" )");
				if (end == std::string::npos)
				{
					pos++;
					continue;
				}
				const std::string repl = "getentarray( \"player\", \"classname\" )[0]";
				text.replace(start, end - start, repl);
				pos = start + repl.size();
				n++;
			}
			return n;
		}

		// The GSC function around pos: the last line before it that starts (column 0) with an identifier followed by "(".
		std::string EnclosingFunction(const std::string& text, size_t pos)
		{
			size_t ls = text.rfind('\n', pos);
			while (ls != std::string::npos)
			{
				const size_t b = ls + 1;
				if (b < text.size() && (std::isalpha(static_cast<unsigned char>(text[b])) || text[b] == '_'))
				{
					size_t e = b;
					while (e < text.size() && (std::isalnum(static_cast<unsigned char>(text[e])) || text[e] == '_'))
						e++;
					size_t q = e;
					while (q < text.size() && (text[q] == ' ' || text[q] == '\t'))
						q++;
					if (q < text.size() && text[q] == '(')
						return text.substr(b, e - b);
				}
				if (ls == 0)
					break;
				ls = text.rfind('\n', ls - 1);
			}
			return "";
		}

		bool IsIdentChar(char c)
		{
			return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.';
		}

		// attacker == level.player / attacker != level.player -> isplayer( attacker ) (isplayer is 0 for anything but a player
		// entity, undefined included): player 2's damage counts like player 1's for progress counters (launchfacility_a's kills),
		// friendly-fire and hostage fails (killhouse, icbm Griggs, airplane VIP, village_assault air support), vehicles and parts
		// that take only the player's damage (launchfacility_a BMPs and truck, bog_a bridge BMP, destructibles, jeepride tires),
		// AI reactions to "the player" (_gameskill, _spawner, _vehicle_aianim). Left as player 1's: achievements and the arcade
		// score (the game's and IW3SP-MOD's stats are player 1's), and the files whose checks text patches handle already.
		int PatchAttackerChecks(const char* name, std::string& text)
		{
			static const char* const skipFiles[] = { "maps/_ac130.gsc", "maps/ac130_code.gsc", "maps/_friendlyfire.gsc",
				"maps/_damagefeedback.gsc" /* the hit marker HUD element is player 1's */,
				"scripts/_player_stats.gsc" /* IW3SP-MOD's career stats (kills, accuracy) are player 1's profile */ };
			for (const char* f : skipFiles)
			{
				if (!_stricmp(name, f))
					return 0;
			}
			static const char* const keepFunctions[] = { "achieve_three_of_kind", "achieve_four_of_kind",
				"achieve_enemy_killed_by_flash_banged", "achieve_carkilled_by_player", "player_score_think", "helicopter_crash",
				"achievement", "macmillan_proud_hook" };
			static const std::pair<const char*, const char*> patterns[] = {
				{ "attacker == level.player", "isplayer( attacker )" },
				{ "attacker != level.player", "!isplayer( attacker )" },
			};
			int n = 0;
			for (const auto& pattern : patterns)
			{
				const size_t len = std::strlen(pattern.first);
				size_t pos = 0;
				while ((pos = text.find(pattern.first, pos)) != std::string::npos)
				{
					// whole words only: not eAttacker / self.attacker, not level.player.foo / level.player_radio_emitter
					if ((pos > 0 && IsIdentChar(text[pos - 1])) || (pos + len < text.size() && IsIdentChar(text[pos + len])))
					{
						pos += len;
						continue;
					}
					const std::string fn = EnclosingFunction(text, pos);
					bool keep = false;
					for (const char* k : keepFunctions)
						keep = keep || fn == k;
					if (keep)
					{
						pos += len;
						continue;
					}
					text.replace(pos, len, pattern.second);
					pos += std::strlen(pattern.second);
					n++;
				}
			}
			return n;
		}

		// level.player setthreatbiasgroup( g ) -> every player (maps/_coop_common.gsc players_setthreatbiasgroup): the threat
		// relations a level sets for "the player" (bog_a, hunted, ambush's "oblivious", village_defend, ...) hold for player 2 too
		int PatchThreatBiasGroups(std::string& text)
		{
			static const char* const from = "level.player setthreatbiasgroup(";
			static const char* const to = "maps\\_coop_common::players_setthreatbiasgroup(";
			int n = 0;
			for (size_t pos = 0; (pos = text.find(from, pos)) != std::string::npos; pos += std::strlen(to))
			{
				text.replace(pos, std::strlen(from), to);
				n++;
			}
			return n;
		}

		// maps\_debug / _createfxmenu / _arcademode -> maps\_coop_stub_<name> (calls and #include, any case): two players push a
		// level's script compile over the VM's child-variable limit (65536 entries; sniperescape alone peaks within ~2500 of it, the
		// co-op scripts add more: "exceeded maximum number of script variables" while loading, QA 2026-11-29). These developer
		// scripts (debug drawing, the createfx editor's menu, arcade scoring) are not needed in co-op; their stubs
		// (tools/scripts/gen_stubs.py: same functions, empty bodies) cost far less to compile.
		int PatchDevScripts(std::string& text)
		{
			static const char* const names[] = { "_debug", "_createfxmenu", "_arcademode" };
			int n = 0;
			for (const char* nm : names)
			{
				const std::string from = std::string("maps\\") + nm;
				const std::string to = std::string("maps\\_coop_stub") + nm;
				size_t pos = 0;
				while (pos < text.size())
				{
					// case-insensitive find (the game writes maps\_arcadeMode:: too)
					auto it = std::search(text.begin() + pos, text.end(), from.begin(), from.end(),
						[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
					if (it == text.end())
						break;
					const size_t at = static_cast<size_t>(it - text.begin());
					const size_t end = at + from.size();
					// whole name only: followed by "::" or ";" (an include), after spaces
					size_t k = end;
					while (k < text.size() && (text[k] == ' ' || text[k] == '\t'))
						k++;
					const bool ok = k < text.size() && (text[k] == ';' || (text[k] == ':' && k + 1 < text.size() && text[k + 1] == ':'));
					if (!ok || (at > 0 && IsIdentChar(text[at - 1])))
					{
						pos = end;
						continue;
					}
					text.replace(at, from.size(), to);
					pos = at + to.size();
					n++;
				}
			}
			return n;
		}

		// Text patches of the game's scripts, read from cod4coop/patches/<script>.patch (e.g. maps/bog_a.gsc.patch for
		// maps/bog_a.gsc; the format is in cod4coop/patches/README.md):
		//   @find            the anchor must occur exactly once (else the patch is not applied and coop.log says so)
		//   @find all        every occurrence is replaced (at least one)
		//   <anchor lines>   a line break in an anchor matches the game's CR LF or a lone LF
		//   @with
		//   <replacement lines, joined with LF>
		//   @end
		// Lines outside the blocks are comments (#) or empty. The files are read once per process, in path order; the patches
		// of one script apply in their file order. tools/qa/check_patches.py applies the same patches to the game's scripts
		// without the game.
		struct TextPatch
		{
			std::string anchor;
			std::string replacement;
			bool all = false;
			std::string where; // <patch file>:<line of its @find>
		};

		std::map<std::string, std::vector<TextPatch>> textPatches;
		bool textPatchesLoaded = false;

		// Whole functions of the game's scripts replaced by co-op ones: "@replace <function> <maps\module::function>" in the
		// target script's .patch file (IW3SP-MOD's ReplaceFunc, registered from here by name after every script compile, so
		// a savegame load, which does not run the level's main, has them too). Only for the scripts this level loaded; after a
		// savegame load, every one whose game function exists.
		struct Replacement
		{
			std::string script;     // maps/_ac130.gsc
			std::string func;
			std::string withScript; // maps/_coop_ac130.gsc
			std::string withFunc;
			std::string where;
		};

		std::vector<Replacement> replacements;
		std::set<std::string> loadedScripts; // read through FindScriptRawfile since the last scripts shutdown (co-op only)

		bool ParseReplace(const std::string& line, const std::string& script, const std::string& where)
		{
			// "@replace func maps\module::func"
			std::istringstream in(line.substr(std::strlen("@replace ")));
			std::string func, with, extra;
			in >> func >> with >> extra;
			const size_t sep = with.find("::");
			if (func.empty() || sep == std::string::npos || !extra.empty())
				return false;
			Replacement r;
			r.script = script;
			r.func = func;
			r.withScript = with.substr(0, sep) + ".gsc";
			std::replace(r.withScript.begin(), r.withScript.end(), '\\', '/');
			r.withFunc = with.substr(sep + 2);
			r.where = where;
			replacements.push_back(std::move(r));
			return true;
		}


		void LoadTextPatches()
		{
			textPatchesLoaded = true;
			textPatches.clear();
			replacements.clear();
			const std::filesystem::path root = "cod4coop/patches";
			std::error_code ec;
			if (!std::filesystem::is_directory(root, ec))
			{
				Coop::Log("script patches: no folder %s: the game's scripts get no text patches", root.generic_string().c_str());
				return;
			}
			std::vector<std::filesystem::path> files;
			for (const auto& e : std::filesystem::recursive_directory_iterator(root, ec))
			{
				if (e.is_regular_file() && e.path().extension() == ".patch")
					files.push_back(e.path());
			}
			std::sort(files.begin(), files.end());
			int count = 0, errors = 0;
			for (const auto& path : files)
			{
				std::string script = std::filesystem::relative(path, root, ec).generic_string();
				script.resize(script.size() - std::strlen(".patch"));
				std::ifstream f(path, std::ios::binary);
				std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
				const std::string file = path.generic_string();
				enum { Outside, Anchor, With } mode = Outside;
				TextPatch cur;
				std::vector<std::string> anchorLines, withLines;
				int lineNo = 0;
				size_t pos = 0;
				while (pos <= data.size())
				{
					size_t eol = data.find('\n', pos);
					if (eol == std::string::npos)
						eol = data.size();
					std::string line = data.substr(pos, eol - pos);
					pos = eol + 1;
					lineNo++;
					if (!line.empty() && line.back() == '\r')
						line.pop_back();
					if (mode == Outside)
					{
						if (line == "@find" || line == "@find all")
						{
							cur = TextPatch{};
							cur.all = line == "@find all";
							cur.where = file + ":" + std::to_string(lineNo);
							anchorLines.clear();
							withLines.clear();
							mode = Anchor;
						}
						else if (line.rfind("@replace ", 0) == 0)
						{
							if (!ParseReplace(line, script, file + ":" + std::to_string(lineNo)))
							{
								Coop::Log("script patches: %s:%d: not \"@replace <function> <maps\\module::function>\"", file.c_str(), lineNo);
								errors++;
							}
						}
						else if (!line.empty() && line[0] != '#' && line.find_first_not_of(" \t") != std::string::npos)
						{
							Coop::Log("script patches: %s:%d: a line outside @find ... @end that is not a comment", file.c_str(), lineNo);
							errors++;
						}
					}
					else if (line == "@with" && mode == Anchor)
						mode = With;
					else if (line == "@end" && mode == With)
					{
						for (size_t i = 0; i < anchorLines.size(); i++)
							cur.anchor += (i ? "\n" : "") + anchorLines[i];
						for (size_t i = 0; i < withLines.size(); i++)
							cur.replacement += (i ? "\n" : "") + withLines[i];
						if (cur.anchor.empty())
						{
							Coop::Log("script patches: %s: an empty anchor, patch skipped", cur.where.c_str());
							errors++;
						}
						else
						{
							textPatches[script].push_back(std::move(cur));
							count++;
						}
						mode = Outside;
					}
					else if (!line.empty() && line[0] == '@')
					{
						Coop::Log("script patches: %s:%d: \"%s\" out of place, the patch from %s is skipped", file.c_str(), lineNo, line.c_str(), cur.where.c_str());
						errors++;
						mode = Outside;
					}
					else if (mode == Anchor)
						anchorLines.push_back(line);
					else if (mode == With)
						withLines.push_back(line);
				}
				if (mode != Outside)
				{
					Coop::Log("script patches: %s: the patch from %s has no @end, skipped", file.c_str(), cur.where.c_str());
					errors++;
				}
			}
			Coop::Log("script patches: %d text patch(es) for %zu game script(s), %zu function replacement(s) from %s%s", count, textPatches.size(), replacements.size(), root.generic_string().c_str(),
				errors ? " (WITH ERRORS, see above)" : "");
		}

		// Finds anchor in text from pos; a '\n' in the anchor matches "\r\n" or "\n". Returns npos or the start, *len = the matched length.
		size_t FindAnchor(const std::string& text, const std::string& anchor, size_t from, size_t* len)
		{
			const size_t nl = anchor.find('\n');
			const std::string first = anchor.substr(0, nl);
			for (size_t at = text.find(first, from); at != std::string::npos; at = text.find(first, at + 1))
			{
				size_t t = at + first.size();
				size_t a = first.size();
				bool ok = true;
				while (ok && a < anchor.size())
				{
					// anchor[a] == '\n' here
					if (t < text.size() && text[t] == '\r' && t + 1 < text.size() && text[t + 1] == '\n')
						t += 2;
					else if (t < text.size() && text[t] == '\n')
						t += 1;
					else
					{
						ok = false;
						break;
					}
					a++;
					const size_t next = anchor.find('\n', a);
					const size_t segLen = (next == std::string::npos ? anchor.size() : next) - a;
					if (text.compare(t, segLen, anchor, a, segLen) != 0)
						ok = false;
					t += segLen;
					a += segLen;
				}
				if (ok)
				{
					*len = t - at;
					return at;
				}
			}
			return std::string::npos;
		}

		// The mod's own scripts: cod4coop/scripts/<name> in the game folder (e.g. maps/_coop.gsc), served before the fastfiles.
		std::unordered_map<std::string, std::unique_ptr<Patched>> ownScripts;

		const RawFile* OwnScript(const char* name)
		{
			auto it = ownScripts.find(name);
			if (it != ownScripts.end())
				return it->second ? &it->second->raw : nullptr;
			std::ifstream f(std::string("cod4coop/scripts/") + name, std::ios::binary);
			if (!f)
			{
				ownScripts.emplace(name, nullptr);
				return nullptr;
			}
			auto p = std::make_unique<Patched>();
			p->name = name;
			p->text.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
			p->raw = RawFile{ p->name.c_str(), static_cast<int>(p->text.size()), p->text.c_str() };
			Coop::Log("own script %s (%zu bytes)", name, p->text.size());
			const RawFile* r = &p->raw;
			ownScripts.emplace(name, std::move(p));
			return r;
		}

		int ApplyTextPatches(const char* name, std::string& text)
		{
			if (!textPatchesLoaded)
				LoadTextPatches();
			const auto it = textPatches.find(name);
			if (it == textPatches.end())
				return 0;
			int n = 0;
			for (const auto& p : it->second)
			{
				size_t len = 0;
				const size_t at = FindAnchor(text, p.anchor, 0, &len);
				if (p.all && at != std::string::npos)
				{
					// (the next match is searched after the replacement, so a replacement that holds the anchor is not patched again)
					for (size_t pos = at; pos != std::string::npos; pos = FindAnchor(text, p.anchor, pos + p.replacement.size(), &len))
						text.replace(pos, len, p.replacement);
					n++;
					continue;
				}
				size_t len2 = 0;
				if (at == std::string::npos || FindAnchor(text, p.anchor, at + 1, &len2) != std::string::npos)
				{
					Coop::Log("script patch %s (%s): anchor \"%s\" %s, patch NOT applied", name, p.where.c_str(), p.anchor.c_str(),
						at == std::string::npos ? "not found" : "found twice");
					continue;
				}
				text.replace(at, len, p.replacement);
				n++;
			}
			return n;
		}

		void RegisterReplacements()
		{
			Coop::Log("script replace: scripts compiled (co-op %d, %zu script(s) read since the last shutdown)", Coop::LoadingTwoPlayers() ? 1 : 0,
				loadedScripts.size());
			if (!Coop::LoadingTwoPlayers())
				return;
			if (!textPatchesLoaded)
				LoadTextPatches();
			// A savegame load reads no script through FindScriptRawfile (the compiled scripts come back with the save, run
			// rf_resume: "0 script(s) read" and still the co-op scripts run): then every replacement is tried, and a handle of 0
			// means the script is not in this level.
			const bool fromSave = loadedScripts.empty();
			int n = 0;
			for (const auto& r : replacements)
			{
				if (!fromSave && !loadedScripts.contains(r.script))
					continue; // not in this level
				const std::string a = r.script.substr(0, r.script.size() - 4), b = r.withScript.substr(0, r.withScript.size() - 4);
				const int from = Game::Scr_GetFunctionHandle(a.c_str(), r.func.c_str());
				if (fromSave && !from)
					continue; // (not in this level)
				// The co-op module may be one that nothing else in this level calls (sniperescape: no patch of its scripts calls
				// maps\_coop_radiation, so the compiler never loaded it, run rework1): load it here, as IW3SP-MOD loads its own
				// scripts at this point (GSC::LoadScript). Its compiled code is then part of the level's scripts and of its saves.
				if (from && !fromSave && !loadedScripts.contains(r.withScript))
				{
					if (!Game::Scr_LoadScript(b.c_str()))
					{
						Coop::Log("script replace %s (%s): %s did not load, %s NOT replaced", r.script.c_str(), r.where.c_str(), r.withScript.c_str(), r.func.c_str());
						continue;
					}
					Coop::Log("script replace: loaded %s for %s::%s", r.withScript.c_str(), a.c_str(), r.func.c_str());
				}
				// (a savegame holds the compiled code of the level it was taken in, which loaded the module as above; a save from
				// another version of the mod's scripts is refused by the game: "saved with different script files")
				const int to = from ? Game::Scr_GetFunctionHandle(b.c_str(), r.withFunc.c_str()) : 0;
				if (!from || !to)
				{
					Coop::Log("script replace %s (%s): no function %s, NOT replaced", r.script.c_str(), r.where.c_str(),
						!from ? (a + "::" + r.func).c_str() : (b + "::" + r.withFunc).c_str());
					continue;
				}
				ScriptExtension::Replace(Game::scrVarPub->programBuffer + from, Game::scrVarPub->programBuffer + to);
				n++;
			}
			if (n)
				Coop::Log("script replace: %d function(s) of the game's scripts run co-op versions%s", n, fromSave ? " (scripts from the savegame)" : "");
		}

		int CountFreeVars(DWORD base);

		Game::XAssetHeader FindScript(Game::XAssetType type, const char* name)
		{
			// QA: COD4COOP_SCRVARS=1 logs the script VM's free variables at each script load (the compile's peak use)
			{
				char on[4] = {};
				if (name && GetEnvironmentVariableA("COD4COOP_SCRVARS", on, sizeof(on)) && on[0] == '1')
					Coop::Log("scrvars at %s: parent %d child %d", name, CountFreeVars(0x10E4990), CountFreeVars(0x11649A0));
			}
			// co-op saves apart from the profile's own (Coop::SetSaveFolder), decided with the scripts, before the level's first save
			Coop::SetSaveFolder(Coop::LoadingTwoPlayers());
			if (!Coop::LoadingTwoPlayers())
			{
				static int logged = -1;
				if (logged != 0)
				{
					logged = 0;
					Coop::Log("scripts: one player: the game's own scripts (no co-op patches)");
				}
				return Game::DB_FindXAssetHeader(type, name);
			}
			if (name)
				loadedScripts.insert(name);
			if (name)
			{
				if (const RawFile* own = OwnScript(name))
				{
					Game::XAssetHeader h;
					h.data = const_cast<RawFile*>(own);
					return h;
				}
			}
			Game::XAssetHeader header = Game::DB_FindXAssetHeader(type, name);
			if (!header.data || !name)
				return header;
			{
				// the game's own text of a mission's script, for the two PCs' check of the mission's files (CoopMapCheck)
				const auto* game = static_cast<const RawFile*>(header.data);
				CoopMapCheck::Script(name, game->buffer, game->len);
			}
			// QA bisection: COD4COOP_NOPATCH=<part>[,<part>...]: the scripts whose names contain a part get only the getent(player)
			// patch (without it two players stop every level at the first getent)
			bool onlyGetEnt = false;
			{
				char skip[512] = {};
				if (GetEnvironmentVariableA("COD4COOP_NOPATCH", skip, sizeof(skip)) && skip[0])
				{
					std::istringstream parts(skip);
					std::string part;
					while (std::getline(parts, part, ','))
					{
						if (!part.empty() && std::strstr(name, part.c_str()))
							onlyGetEnt = true;
					}
				}
			}
			auto it = cache.find(name);
			if (it != cache.end())
			{
				if (it->second)
					header.data = &it->second->raw;
				return header;
			}

			const auto* raw = static_cast<const RawFile*>(header.data);
			std::string text(raw->buffer ? raw->buffer : "");
			// QA: every script's text as the game loads it in cod4coop/original/<name> when COD4COOP_DUMP is set (the input of
			// tools/qa/check_patches.py, which checks the patches without the game; game code: it stays on this PC)
			{
				char dumpOrig[8] = {};
				if (GetEnvironmentVariableA("COD4COOP_DUMP", dumpOrig, sizeof(dumpOrig)) && dumpOrig[0] == '1')
				{
					const std::string out = std::string("cod4coop/original/") + name;
					std::filesystem::create_directories(std::filesystem::path(out).parent_path());
					std::ofstream(out, std::ios::binary) << text;
				}
			}
			const int n = PatchGetEntPlayer(text);
			// before the text patches: their replacements may hold player-1-only checks on purpose (killhouse station one)
			const int a = onlyGetEnt ? 0 : PatchAttackerChecks(name, text);
			const int b = onlyGetEnt ? 0 : PatchThreatBiasGroups(text);
			const int d = onlyGetEnt ? 0 : PatchDevScripts(text);
			const int t = onlyGetEnt ? 0 : ApplyTextPatches(name, text);
			if (onlyGetEnt)
				Coop::Log("script %s: only the getent(player) patch (COD4COOP_NOPATCH)", name);
			if (!n && !a && !b && !d && !t)
			{
				cache.emplace(name, nullptr);
				return header;
			}
			auto p = std::make_unique<Patched>();
			p->name = name;
			p->text = std::move(text);
			p->raw = RawFile{ p->name.c_str(), static_cast<int>(p->text.size()), p->text.c_str() };
			Coop::Log("script patch %s: %d getent(player) -> getentarray(player)[0], %d attacker check(s) -> isplayer, %d threat bias "
				"group(s) for every player, %d developer script(s) -> stub, %d text patch(es)", name, n, a, b, d, t);
			// QA: the patched text in cod4coop/patched/<name> when COD4COOP_DUMP is set
			char dump[8] = {};
			if (GetEnvironmentVariableA("COD4COOP_DUMP", dump, sizeof(dump)) && dump[0] == '1')
			{
				std::string out = std::string("cod4coop/patched/") + name;
				std::filesystem::create_directories(std::filesystem::path(out).parent_path());
				std::ofstream(out, std::ios::binary) << p->text;
			}
			header.data = &p->raw;
			cache.emplace(name, std::move(p));
			return header;
		}

		// 0x54A653: the text the compiler gets for a script; its functions' names are noted for the log (CoopScriptStack)
		Game::XAssetHeader __cdecl FindScriptRawfile(Game::XAssetType type, const char* name)
		{
			const Game::XAssetHeader header = FindScript(type, name);
			if (const auto* raw = static_cast<const RawFile*>(header.data))
				CoopScriptStack::NoteSource(name, raw->buffer, raw->len);
			return header;
		}
	}

	void CoopScripts::EachSource(void(*tell)(const char* name, const char* text, int len))
	{
		const bool coop = Coop::LoadingTwoPlayers();
		if (coop)
		{
			std::error_code ec;
			for (const auto& e : std::filesystem::recursive_directory_iterator("cod4coop/scripts", ec))
			{
				if (!e.is_regular_file())
					continue;
				const std::string name = std::filesystem::relative(e.path(), "cod4coop/scripts", ec).generic_string();
				if (const RawFile* own = OwnScript(name.c_str()))
					tell(name.c_str(), own->buffer, own->len);
			}
		}
		FastFiles::EnumAssets(Game::ASSET_TYPE_RAWFILE, [&](Game::XAssetHeader header)
		{
			const auto* raw = static_cast<const RawFile*>(header.data);
			if (!raw || !raw->name || !raw->buffer || !std::string_view(raw->name).ends_with(".gsc"))
				return;
			if (coop)
			{
				const auto own = ownScripts.find(raw->name);
				if (own != ownScripts.end() && own->second)
					return;
				const auto patched = cache.find(raw->name);
				if (patched != cache.end() && patched->second)
				{
					tell(raw->name, patched->second->raw.buffer, patched->second->raw.len);
					return;
				}
				if (patched == cache.end() && textPatches.contains(raw->name))
				{
					// (a game continued from the menu: this level's scripts were never read here; the patches may add functions)
					std::string text(raw->buffer);
					ApplyTextPatches(raw->name, text);
					tell(raw->name, text.c_str(), static_cast<int>(text.size()));
					return;
				}
			}
			tell(raw->name, raw->buffer, raw->len);
		}, false);
	}

	// Free entries of the script VM's two variable pools ("exceeded maximum number of script variables": the allocators at
	// 0x54E940 for the parent pool, entries of 16 bytes at 0x10E4990, and 0x54EA10 for the child pool at 0x11649A0). Each pool
	// keeps a free list: the head is the next-free field (+4) of entry 0; an entry's first ushort maps it to the entry that holds
	// its next-free field; 0 ends the list (the allocator fails when the head is 0).
	namespace
	{
		int CountFreeVars(DWORD base);
	}

	static int CountFree(DWORD base)
	{
		int n = 0;
		std::uint16_t idx = *reinterpret_cast<std::uint16_t*>(base + 4);
		while (idx && n < 70000)
		{
			n++;
			const std::uint16_t map = *reinterpret_cast<std::uint16_t*>(base + idx * 16);
			idx = *reinterpret_cast<std::uint16_t*>(base + 4 + map * 16);
		}
		return n;
	}

	const std::string& CoopScripts::FilesHash()
	{
		static std::string hash;
		if (!hash.empty())
			return hash;
		std::uint64_t h = 1469598103934665603ULL;
		auto mix = [&h](const char* data, size_t n)
		{
			for (size_t i = 0; i < n; i++)
			{
				h ^= static_cast<std::uint8_t>(data[i]);
				h *= 1099511628211ULL;
			}
		};
		// the four rules applied in code to every game script (PatchGetEntPlayer, PatchAttackerChecks, PatchThreatBiasGroups,
		// PatchDevScripts) change the compiled scripts too: bump this when one of them writes other text. The hash also names the
		// script version of a co-op checkpoint (progress.txt "scripts"), which the game loads only with the same scripts.
		constexpr int SCRIPT_RULES = 1;
		const std::string rules = "rules " + std::to_string(SCRIPT_RULES);
		mix(rules.c_str(), rules.size() + 1);
		int files = 0;
		for (const char* dir : { "cod4coop/scripts", "cod4coop/patches" })
		{
			std::error_code ec;
			std::vector<std::string> names;
			for (const auto& e : std::filesystem::recursive_directory_iterator(dir, ec))
			{
				if (!e.is_regular_file())
					continue;
				const std::string rel = std::string(dir) + "/" + std::filesystem::relative(e.path(), dir, ec).generic_string();
				if (std::string_view(dir) == "cod4coop/patches" && e.path().extension() != ".patch")
					continue; // (the README is not the mod's behaviour)
				names.push_back(rel);
			}
			std::sort(names.begin(), names.end());
			for (const auto& name : names)
			{
				std::ifstream f(name, std::ios::binary);
				std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
				// line ends do not count: a git checkout on Windows has CRLF where the repo and the release archives have LF, and
				// neither the script compiler nor the patch loader sees a difference
				data.erase(std::remove(data.begin(), data.end(), '\r'), data.end());
				mix(name.c_str(), name.size() + 1);
				mix(data.c_str(), data.size() + 1);
				files++;
			}
		}
		hash = Utils::String::VA("%016llx", static_cast<unsigned long long>(h));
		Coop::Log("co-op files: %d script and patch file(s), hash %s", files, hash.c_str());
		return hash;
	}

	void CoopScripts::Install()
	{
		Utils::Hook(0x54A653, FindScriptRawfile, HOOK_CALL).install()->quick();

		// @replace lines: registered after each compile of a level's scripts (GSC::LoadScriptsFromFastFiles runs at the end of
		// GScr_LoadScripts, for a new level and a savegame load alike); IW3SP-MOD clears its map at a scripts shutdown
		GSC::OnScriptsLoaded(RegisterReplacements);
		Events::OnScriptsShutdown([](int clearScripts)
		{
			Coop::Log("script replace: scripts shutdown (clear %d, %zu script(s) read)", clearScripts, loadedScripts.size());
			if (clearScripts)
				loadedScripts.clear();
		});

		// QA: how close a level is to the script VM's variable limits (sniperescape in co-op stopped loading on them)
		Command::Add("coop_scrvars", []
		{
			Coop::Log("script variables free: parent %d of 32767, child %d of 65535", CountFree(0x10E4990), CountFree(0x11649A0));
		});
	}

	namespace
	{
		int CountFreeVars(DWORD base)
		{
			return CountFree(base);
		}
	}
}
