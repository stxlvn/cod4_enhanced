#pragma once

namespace Components
{
	class FileSystem : public Component
	{
	public:
		static std::vector<std::string> GetSysFileList(const std::string& path, const std::string& extension, bool folders = false);

		static void FS_AddSearchPath(Game::searchpath_s* search);
		static void FS_AddFolder(const std::string& path);
		// a folder the game only reads from: added before the others, because the game writes (screenshots, console.log,
		// configs) into the last game directory added (fs_gamedir), which must stay iw3sp_data
		static void FS_AddReadOnlyFolder(const std::string& path);
		static void FS_LoadedIwds(const char** names);

		FileSystem();
		~FileSystem();
	private:
		static std::vector<std::string> FS_Folders;
		static void FS_DisplayPath_Stub();
	};
}