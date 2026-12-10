#pragma once

namespace Components
{
	// The host's checkpoint to a partner who does not have it, in the lobby (see CoopSaveShare.cpp). Main thread.
	struct CoopSaveShare
	{
		using Send = std::function<void(const std::string&)>; // to the other PC
		static void Reset(); // the lobby is left
		// host: a "coopSave..." packet of the partner; the checkpoint the lobby is on ("" = none the game can load)
		static void OnPartnerPacket(const std::string& packet, const std::string& token, const Coop::Progress& save, const Send& send);
		static int Sent(); // percent of the save the partner has, -1 = it is not getting one
		// partner: every tick in the host's lobby; lacks = this PC has not the checkpoint (token) that lobby is on
		static void Tick(const std::string& token, bool lacks, const std::string& nick, const Send& send);
		static void OnHostPacket(const std::string& packet);
		static bool TakeOffer(); // once for a checkpoint: ask the player
		static bool CanGet();    // there is one to get
		static void Start();     // the player agreed
		static int Got();        // percent, -1 = not getting one
		static bool TakeDone();
		static bool TakeFailed();
	};
}
