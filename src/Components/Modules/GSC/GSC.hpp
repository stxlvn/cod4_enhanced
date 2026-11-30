#pragma once

namespace Components
{
	class GSC : public Component
	{
	public:
		static void AddFunction(const char*, Game::xfunction_t, int = 0);
		static void AddMethod(const char*, Game::xmethod_t, int = 0);
		// after the game compiled a level's scripts (a new level and a savegame load alike), before its scripts run
		static void OnScriptsLoaded(const std::function<void()>& callback) { ScriptsLoadedCallbacks.push_back(callback); }
		GSC();
		~GSC();
	private:
		static inline std::vector<std::function<void()>> ScriptsLoadedCallbacks;
		static std::unordered_map<std::string, int> ScriptMainHandles;
		static std::unordered_map<std::string, int> ScriptInitHandles;
		static std::unordered_map<std::string, Game::scr_function_t> CustomScrFunctions;
		static std::unordered_map<std::string, Game::scr_method_t> CustomScrMethods;
		static Game::xmethod_t Player_GetMethod_Stub(const char**);
		static Game::xfunction_t Scr_GetFunction_Stub(const char**, int*);
		static void AddFunctions();
		static void AddMethods();
		//new
		static void GScr_LoadScripts_Stub();
		static void G_RunFrame_Stub(int extent, int timeCap);
		static void Scr_LoadLevel_Stub();
		static void LoadScriptsFromFastFiles();
		static void LoadScript(const std::string& path);
	};
}