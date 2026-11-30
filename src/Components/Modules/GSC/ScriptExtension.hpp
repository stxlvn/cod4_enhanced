#pragma once

namespace Components
{
	class ScriptExtension : public Component
	{
	public:
		ScriptExtension();
		~ScriptExtension();

		static const char* GetCodePosForParam(int index);
		// the function at code position `what` runs the one at `with` instead, as ReplaceFunc(what, with) does (co-op:
		// CoopScripts' @replace lines)
		static void Replace(const char* what, const char* with) { ReplacedFunctions[what] = with; }
	private:
		static std::unordered_map<const char*, const char*> ReplacedFunctions;
		static const char* ReplacedPos;

		static void GetReplacedPos(const char* pos);
		static void SetReplacedPos(const char* what, const char* with);
		static void VMExecuteInternalStub();
	};
}