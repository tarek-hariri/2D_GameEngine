#pragma once
#include <cstring>
#include <string>

#include "olcPGEX_Network.h"

enum class GameMsg : uint32_t {
	Server_GetStatus,
	Server_GetPing,

	Client_Accepted,
	Client_AssignID,
	Client_RegisterWithServer,
	Client_UnregisterWithServer,

	Game_AddPlayer,
	Game_RemovePlayer,
	Game_UpdatePlayer,

	Client_BeginEncounter,
	Client_BeginBattle,       // client -> server: uint32_t ID of the player to battle
	Client_MakeMove,          // client -> server: string choice: "move 1".."move 4" (+ " terastallize"), "switch 1".."switch 6", "undo", "forfeit"

	Server_InitializedBattle, // server -> both players: sBattleInfo
	Server_BattleMessage,     // server -> one player: int32_t battle ID, then a string of Showdown protocol lines for that player
	Server_BattleEnded,       // server -> both players: int32_t battle ID
	Server_BattleRejected,    // server -> challenger: string reason
};

struct sPlayerDescription {
	uint32_t nUniqueID;
	int xPos;
	int yPos;
};

struct sBattleInfo {
	int32_t battleID;
	uint32_t opponentID;
	uint8_t side; // 1 = you're p1 in the battle protocol, 2 = p2
};

// olc messages only carry plain-old-data and are read back last-in-first-out, so a string goes in as
// its bytes followed by its length, and comes back out length first. Pop fields in reverse push order.
inline void PushString(olc::net::message<GameMsg>& msg, const std::string& s) {
	const size_t start = msg.body.size();
	msg.body.resize(start + s.size());
	std::memcpy(msg.body.data() + start, s.data(), s.size());
	msg << static_cast<uint32_t>(s.size()); // also updates header.size
}

inline std::string PopString(olc::net::message<GameMsg>& msg) {
	uint32_t length = 0;
	msg >> length;
	if (length > msg.body.size()) length = static_cast<uint32_t>(msg.body.size()); // malformed message
	const size_t start = msg.body.size() - length;
	std::string s(reinterpret_cast<const char*>(msg.body.data() + start), length);
	msg.body.resize(start);
	msg.header.size = static_cast<uint32_t>(msg.size());
	return s;
}
