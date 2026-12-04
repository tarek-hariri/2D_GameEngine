#include "PokemonServer.h"
#include "SampleTeams.h"

#include <chrono>
#include <regex>



void PokemonServer::OnMessage(std::shared_ptr<olc::net::connection<GameMsg>> client, olc::net::message<GameMsg>& msg){
	if (!garbageIDs.empty()) {
		for (auto pid : garbageIDs) {
			olc::net::message<GameMsg> msg;
			msg.header.id = GameMsg::Game_RemovePlayer;
			msg << pid;
			std::cout << "Removing " << pid << "\n";
			MessageAllClients(msg);
		}
		garbageIDs.clear();
	}
	
	
	switch (msg.header.id) {
	case GameMsg::Client_RegisterWithServer: {

		// Set player's initial position to 0,0
		sPlayerDescription desc = sPlayerDescription{ client->GetID(), 0, 0 };
		playerRoster.insert_or_assign(desc.nUniqueID, desc);

		olc::net::message<GameMsg> msgSendID;
		msgSendID.header.id = GameMsg::Client_AssignID;
		msgSendID << desc.nUniqueID;
		MessageClient(client, msgSendID);

		olc::net::message<GameMsg> msgAddPlayer;
		msgAddPlayer.header.id = GameMsg::Game_AddPlayer;
		msgAddPlayer << desc;
		MessageAllClients(msgAddPlayer);

		for (const auto& player : playerRoster) {
			olc::net::message<GameMsg> msgAddOtherPlayers;
			msgAddOtherPlayers.header.id = GameMsg::Game_AddPlayer;
			msgAddOtherPlayers << player.second;
			MessageClient(client, msgAddOtherPlayers);
		}
		break;
	}

	case GameMsg::Client_UnregisterWithServer: {
		break;
	}
	case GameMsg::Game_UpdatePlayer:{
		MessageAllClients(msg, client);
		break;
	}
	case GameMsg::Client_BeginEncounter:{
		break;
	}
	case GameMsg::Client_BeginBattle: {
		uint32_t opponentID = 0;
		msg >> opponentID;
		StartBattle(client->GetID(), opponentID);
		break;
	}
	case GameMsg::Client_MakeMove: {
		MakeBattleChoice(client->GetID(), PopString(msg));
		break;
	}

	}



}


void PokemonServer::MakeBattleChoice(uint32_t playerID, const std::string& choice) {
	const auto inBattle = playerBattles.find(playerID);
	if (inBattle == playerBattles.end()) return;
	const int battleID = inBattle->second;
	const std::string side = battles[battleID].players[0] == playerID ? "p1" : "p2";

	if (choice == "forfeit") {
		std::cout << "[battle " << battleID << "] Player " << playerID << " forfeited\n";
		showdown.sendToShowdown(battleID, { ">forcelose " + side }); // Showdown answers with |win| and "end"
		return;
	}

	// Only exact choices reach the simulator: a line starting with '>' is a command to it
	// (including ">eval", which runs arbitrary JavaScript), so client text must never pass through as-is.
	static const std::regex validChoice(R"(move [1-4]( terastallize)?|switch [1-6]|undo)");
	if (!std::regex_match(choice, validChoice)) {
		std::cout << "[battle " << battleID << "] Ignoring invalid choice from player " << playerID << "\n";
		return;
	}
	// Showdown replies with the turn's events once both sides have chosen, or "|error|..." to this player.
	showdown.sendToShowdown(battleID, { ">" + side + " " + choice });
}


// Showdown loads its Pokedex and compiles the simulator lazily, which made the first battle after a restart
// take seconds to start. Pay that at startup instead: import the teams and play a throwaway battle's first
// turn (battle ID 0 is never handed out, and OnBattleOutput ignores battles it doesn't know).
void PokemonServer::WarmUpBattles() {
	if (!showdown.isReady()) return;
	const auto start = std::chrono::steady_clock::now();
	std::string teams[2];
	for (size_t i = 0; i < kSampleTeams.size(); i++) teams[i % 2] = showdown.importTeam(kSampleTeams[i].exportText);
	showdown.startBattle(0, {
		R"(>start {"format": {"mod": "cobblemon","gameType": "singles","gen": 9,"ruleset": [],"effectType": "Format"}})",
		">player p1 {\"name\":\"A\",\"team\":" + teams[0] + "}",
		">player p2 {\"name\":\"B\",\"team\":" + teams[1] + "}",
	});
	showdown.sendToShowdown(0, { ">p1 move 1", ">p2 move 1" });
	showdown.endBattle(0);
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	std::cout << "[showdown] Warmed up in " << ms << " ms" << std::endl;
}

void PokemonServer::StartBattle(uint32_t challengerID, uint32_t opponentID) {
	auto reject = [&](const std::string& reason) {
		std::cout << "[battle] Player " << challengerID << " can't battle " << opponentID << ": " << reason << "\n";
		olc::net::message<GameMsg> msg;
		msg.header.id = GameMsg::Server_BattleRejected;
		PushString(msg, reason);
		SendToPlayer(challengerID, msg);
	};
	if (!showdown.isReady()) return reject("the battle simulator isn't running");
	if (opponentID == challengerID) return reject("you can't battle yourself");
	if (!playerRoster.contains(opponentID)) return reject("that player isn't here");
	if (playerBattles.contains(challengerID)) return reject("you're already in a battle");
	if (playerBattles.contains(opponentID)) return reject("they're already in a battle");

	// Until players have their own Pokemon, each side gets a random Smogon sample team.
	std::uniform_int_distribution<size_t> pickTeam(0, kSampleTeams.size() - 1);
	const SampleTeam& team1 = kSampleTeams[pickTeam(rng)];
	const SampleTeam& team2 = kSampleTeams[pickTeam(rng)];
	const std::string team1Json = showdown.importTeam(team1.exportText);
	const std::string team2Json = showdown.importTeam(team2.exportText);
	if (team1Json.empty() || team2Json.empty()) return reject("couldn't load the teams");

	const int battleID = nextBattleID++;
	const ActiveBattle battle{ { challengerID, opponentID } };
	battles[battleID] = battle;
	playerBattles[challengerID] = battleID;
	playerBattles[opponentID] = battleID;
	std::cout << "[battle " << battleID << "] Player " << challengerID << " (" << team1.name << ") vs Player "
	          << opponentID << " (" << team2.name << ")\n";

	// Tell both players before starting: the simulator's first output arrives during startBattle().
	for (int side = 0; side < 2; side++) {
		olc::net::message<GameMsg> msg;
		msg.header.id = GameMsg::Server_InitializedBattle;
		msg << sBattleInfo{ battleID, battle.players[1 - side], static_cast<uint8_t>(side + 1) };
		SendToPlayer(battle.players[side], msg);
	}

	showdown.startBattle(battleID, {
		R"(>start {"format": {"mod": "cobblemon","gameType": "singles","gen": 9,"ruleset": [],"effectType": "Format"}})",
		">player p1 {\"name\":\"Player " + std::to_string(challengerID) + "\",\"team\":" + team1Json + "}",
		">player p2 {\"name\":\"Player " + std::to_string(opponentID) + "\",\"team\":" + team2Json + "}",
	});
}

// Showdown sends one shared log per update. A "|split|pN" line means the next two lines are pN's
// private version (exact HP) and everyone else's public version (HP as a percentage): keep the right one.
// cobblemon-showdown also logs "|pp_update|pN: ..." with the PP of every move on a side's whole team;
// only pN gets those, or the opponent would see your entire team and moveset.
static std::string BattleLogForSide(const std::string& log, int side) {
	std::vector<std::string> lines;
	for (size_t start = 0;;) {
		const size_t end = log.find('\n', start);
		lines.push_back(log.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if (end == std::string::npos) break;
		start = end + 1;
	}

	std::string out;
	for (size_t i = 0; i < lines.size(); i++) {
		if (lines[i].rfind("|split|p", 0) == 0 && lines[i].size() > 8 && i + 2 < lines.size()) {
			const bool mine = lines[i][8] - '0' == side;
			out += lines[i + (mine ? 1 : 2)] + '\n';
			i += 2;
		}
		else if (lines[i].rfind("|pp_update|p", 0) == 0 && lines[i].size() > 12) {
			if (lines[i][12] - '0' == side) out += lines[i] + '\n';
		}
		else {
			out += lines[i] + '\n';
		}
	}
	if (!out.empty()) out.pop_back();
	return out;
}

// Every chunk the simulator produces for a battle, e.g.
//   "update\n|move|p1a: Dragonite|Outrage|p2a: Kyurem\n..."  - the battle log, for both players
//   "sideupdate\np1\n|request|{...}"                         - for one player: their move request, or |error|
//   "end\n{\"winner\":...}"                                  - the battle is over
void PokemonServer::OnBattleOutput(int battleID, const std::string& output) {
	const auto found = battles.find(battleID);
	if (found == battles.end()) return;
	const ActiveBattle battle = found->second; // a copy: FinishBattle() erases it

	const size_t newline = output.find('\n');
	const std::string type = output.substr(0, newline);
	const std::string body = newline == std::string::npos ? std::string() : output.substr(newline + 1);

	if (type == "update") {
		for (int side = 1; side <= 2; side++) {
			SendBattleText(battle.players[side - 1], battleID, BattleLogForSide(body, side));
		}
	}
	else if (type == "sideupdate") {
		const size_t sideEnd = body.find('\n');
		if (sideEnd == 2 && body[0] == 'p' && (body[1] == '1' || body[1] == '2')) {
			SendBattleText(battle.players[body[1] - '1'], battleID, body.substr(sideEnd + 1));
		}
	}
	else if (type == "end") {
		FinishBattle(battleID); // the |win| line already went out in the last update
	}
}

void PokemonServer::FinishBattle(int battleID) {
	const auto found = battles.find(battleID);
	if (found == battles.end()) return;
	for (uint32_t playerID : found->second.players) {
		playerBattles.erase(playerID);
		olc::net::message<GameMsg> msg;
		msg.header.id = GameMsg::Server_BattleEnded;
		msg << static_cast<int32_t>(battleID);
		SendToPlayer(playerID, msg);
	}
	battles.erase(found);
	showdown.endBattle(battleID);
	std::cout << "[battle " << battleID << "] Ended\n";
}

void PokemonServer::SendBattleText(uint32_t playerID, int battleID, const std::string& text) {
	olc::net::message<GameMsg> msg;
	msg.header.id = GameMsg::Server_BattleMessage;
	msg << static_cast<int32_t>(battleID);
	PushString(msg, text);
	SendToPlayer(playerID, msg);
}

// Sends straight to a connected player. Deliberately not MessageClient(): on a dead connection that
// erases from m_deqConnections, which breaks MessageAllClients() if it happens inside OnClientDisconnect().
void PokemonServer::SendToPlayer(uint32_t playerID, const olc::net::message<GameMsg>& msg) {
	for (auto& connection : m_deqConnections) {
		if (connection && connection->GetID() == playerID && connection->IsConnected()) {
			connection->Send(msg);
			return;
		}
	}
}


void PokemonServer::OnClientDisconnect(std::shared_ptr<olc::net::connection<GameMsg>> client) {
	if (client) {
		// Leaving mid-battle forfeits it. Showdown then sends the |win| update and "end" (which calls FinishBattle()).
		if (const auto inBattle = playerBattles.find(client->GetID()); inBattle != playerBattles.end()) {
			const int battleID = inBattle->second;
			const int side = battles[battleID].players[0] == client->GetID() ? 1 : 2;
			std::cout << "[battle " << battleID << "] Player " << client->GetID() << " left, forfeiting\n";
			showdown.sendToShowdown(battleID, { ">forcelose p" + std::to_string(side) });
			FinishBattle(battleID); // no-op if "end" already did it
		}

		if (playerRoster.find(client->GetID()) == playerRoster.end()) {
			// client never added to roster, so just let it disappear
		}
		else {
			auto& pd = playerRoster[client->GetID()];
			std::cout << "[UNGRACEFUL REMOVAL]:" + std::to_string(pd.nUniqueID) + "\n";
			playerRoster.erase(client->GetID());
			garbageIDs.push_back(client->GetID());
		}
	}
}


int main() {
	PokemonServer server(60000);
	server.Start();

	while (1) {
		server.Update(-1, true);
		server.UpdateBattles();
	}

	return 0;
}
