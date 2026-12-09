#pragma once

namespace Components
{
	// "Report a bug" (MW2 Enhanced's src/report.c): the pause menu's button and the console command coop_report make
	// cod4coop\reports\cod4coop-report-<date>-<time>.zip with both PCs' logs (the other's over the network), a screenshot and the
	// newest crash dump, private paths replaced.
	struct CoopReport
	{
		static void Install();
		static void OnPacket(const std::string& cmd, const std::string& text); // CoopNet: "coopReportReq/Again/Part ..." (whole text)
	};
}
