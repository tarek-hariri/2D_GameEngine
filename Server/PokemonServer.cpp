#include "PokemonServer.h"
#include "SampleTeams.h"

#include <algorithm>
#include <chrono>
#include <regex>



// Tells everyone about players who have left (collected in garbageIDs by OnClientDisconnect, which can run
// in the middle of MessageAllClients() and so can't broadcast itself).
void PokemonServer::AnnounceRemovedPlayers() {
	if (!garbageIDs.empty()) {
		const std::vector<uint32_t> removed = std::move(garbageIDs);
		garbageIDs.clear();
		for (auto pid : removed) {
			olc::net::message<GameMsg> msg;
			msg.header.id = GameMsg::Game_RemovePlayer;
			msg << pid;
			std::cout << "Removing " << pid << "\n";
			MessageAllClients(msg);
		}
	}
}

// Whether a message from a client has exactly the layout its type should have. Only these message types may
// come from clients at all.
static bool IsWellFormedClientMessage(const olc::net::message<GameMsg>& msg) {
	const size_t size = msg.body.size();
	switch (msg.header.id) {
	case GameMsg::Client_RegisterWithServer:
	case GameMsg::Client_UnregisterWithServer:
	case GameMsg::Client_BeginEncounter:
		return size == 0;
	case GameMsg::Client_BeginBattle:
		return size == sizeof(uint32_t);
	case GameMsg::Client_Step:
		return size == sizeof(uint8_t);
	case GameMsg::Client_MakeMove: { // a string: its bytes, then a uint32_t length (see PushString)
		uint32_t length = 0;
		if (size < sizeof(length)) return false;
		std::memcpy(&length, msg.body.data() + size - sizeof(length), sizeof(length));
		return length == size - sizeof(length);
	}
	default:
		return false;
	}
}

void PokemonServer::OnMessage(std::shared_ptr<olc::net::connection<GameMsg>> client, olc::net::message<GameMsg>& msg){
	// Check the layout before anything reads it: reading a field from a body that's too short reads outside
	// the buffer. A well-behaved client never sends a malformed or server-only message, so this one is broken
	// or malicious: drop it and disconnect (which goes through OnClientDisconnect, forfeiting any battle).
	if (!IsWellFormedClientMessage(msg)) {
		std::cout << "[" << client->GetID() << "] Malformed message (type " << static_cast<uint32_t>(msg.header.id)
		          << ", " << msg.body.size() << " bytes), disconnecting" << std::endl;
		client->Disconnect();
		return;
	}

	switch (msg.header.id) {
	case GameMsg::Client_RegisterWithServer: {
		// Once per connection: registering again would reset the player to the spawn point (a free teleport).
		if (playerRoster.contains(client->GetID())) break;

		sPlayerDescription desc = sPlayerDescription{ client->GetID(), map.SpawnX(), map.SpawnY() };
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
	case GameMsg::Client_Step: {
		uint8_t direction = 0;
		msg >> direction;
		HandleStep(client, direction);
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


// The client walks immediately and asks the server to confirm each one-tile step. The server's position is the
// real one: an accepted step is sent to everyone else; a refused one sends the mover back to the server's tile.
void PokemonServer::HandleStep(std::shared_ptr<olc::net::connection<GameMsg>> client, uint8_t direction) {
	// The client animates one tile per 0.3 s. The server allows one per 0.25 s, plus a burst of a few steps,
	// so network jitter (steps arriving bunched together) never refuses a legitimate player.
	constexpr double SECONDS_PER_STEP = 0.25;
	constexpr double MAX_STEP_BURST = 3.0;

	const uint32_t playerID = client->GetID();
	const auto player = playerRoster.find(playerID);
	if (player == playerRoster.end()) return; // not registered yet
	sPlayerDescription& position = player->second;

	int dx = 0, dy = 0;
	bool allowed = StepDelta(direction, dx, dy) && !playerBattles.contains(playerID);
	if (allowed) {
		StepBudget& budget = stepBudgets.try_emplace(playerID, StepBudget{ MAX_STEP_BURST }).first->second;
		const auto now = std::chrono::steady_clock::now();
		const double earned = std::chrono::duration<double>(now - budget.lastStep).count() / SECONDS_PER_STEP;
		budget.credit = std::min(MAX_STEP_BURST, budget.credit + earned);
		budget.lastStep = now;
		allowed = budget.credit >= 1.0;
		if (allowed) budget.credit -= 1.0;
	}
	// The map decides where the step ends up (or that it can't happen): off the edge, onto a blocked tile.
	StepResult step;
	if (allowed) {
		step = TryStep(map, position.xPos, position.yPos, dx, dy);
		allowed = step.moved;
	}

	olc::net::message<GameMsg> msg;
	if (!allowed) {
		msg.header.id = GameMsg::Server_CorrectPosition;
		msg << position;
		SendToPlayer(playerID, msg);
		return;
	}
	position.xPos = step.x;
	position.yPos = step.y;
	msg.header.id = GameMsg::Game_UpdatePlayer;
	msg << position;
	MessageAllClients(msg, client);
}

void PokemonServer::MakeBattleChoice(uint32_t playerID, const std::string& choice) {
	const auto inBattle = playerBattles.find(playerID);
	if (inBattle == playerBattles.end()) return;
	const int battleID = inBattle->second;
	ActiveBattle& battle = battles[battleID];
	const int sideIndex = battle.players[0] == playerID ? 0 : 1;
	const std::string side = sideIndex == 0 ? "p1" : "p2";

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

	// Only pass on what Showdown is waiting for; anything else (repeats, spam) is dropped here for free.
	// The state changes before sending: once both sides have chosen, the turn runs inside sendToShowdown and
	// the next request (which sets it again) arrives before it returns.
	ChoiceState& state = battle.choice[sideIndex];
	if (choice == "undo") {
		if (state != ChoiceState::Made) return;
		state = ChoiceState::Awaited;
	}
	else {
		if (state != ChoiceState::Awaited) return;
		state = ChoiceState::Made;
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

	// Starting a battle is the most expensive thing a client can ask for (two teams imported, a simulator battle
	// created), so each player can start at most one every couple of seconds.
	constexpr auto BATTLE_START_COOLDOWN = std::chrono::seconds(2);
	const auto now = std::chrono::steady_clock::now();
	if (const auto last = lastBattleStart.find(challengerID); last != lastBattleStart.end() && now - last->second < BATTLE_START_COOLDOWN) {
		return reject("you're starting battles too quickly");
	}
	lastBattleStart[challengerID] = now;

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
			const int sideIndex = body[1] - '1';
			const std::string text = body.substr(sideEnd + 1);
			// Keep track of whether Showdown is waiting for this player's choice (see MakeBattleChoice).
			ChoiceState& state = found->second.choice[sideIndex];
			for (size_t start = 0; start < text.size();) {
				const size_t end = std::min(text.find('\n', start), text.size());
				const std::string_view line(text.data() + start, end - start);
				if (line.starts_with("|request|")) {
					state = line.find("\"wait\":true") == std::string_view::npos ? ChoiceState::Awaited : ChoiceState::NotNeeded;
				}
				else if (line.starts_with("|error|")) {
					state = ChoiceState::Awaited; // a rejected choice leaves the request open
				}
				start = end + 1;
			}
			SendBattleText(battle.players[sideIndex], battleID, text);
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
			const ActiveBattle& battle = battles[battleID];
			const int side = battle.players[0] == client->GetID() ? 1 : 2;
			std::cout << "[battle " << battleID << "] Player " << client->GetID() << " left, forfeiting" << std::endl;
			// Shown to the opponent just before Showdown's "Player X won the battle!".
			SendBattleText(battle.players[side == 1 ? 1 : 0], battleID, "|message|Player " + std::to_string(client->GetID()) + " left the battle.");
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
			stepBudgets.erase(client->GetID());
			lastBattleStart.erase(client->GetID());
			garbageIDs.push_back(client->GetID());
		}
	}
}


// usage: Server.exe [map.tmj]   (default maps/hub.tmj; the check suite passes its own test map)
int main(int argc, char** argv) {
	const std::string mapFile = argc > 1 ? argv[1] : "maps/hub.tmj";
	GameMap map;
	std::string error;
	if (!map.Load(mapFile, error)) {
		std::cout << "Can't load the map " << mapFile << ": " << error << std::endl;
		return 1;
	}
	std::cout << "Loaded " << mapFile << " (" << map.Width() << "x" << map.Height() << ")" << std::endl;

	PokemonServer server(60000, std::move(map));
	server.Start();

	// Sleeps until there's something to do: a message, or a "disconnected" notice from the network thread
	// (olcPGEX_Network's CloseAndReport), so a player quitting mid-battle forfeits immediately at no idle cost.
	while (1) {
		server.Update(-1, true);
		server.AnnounceRemovedPlayers();
		server.UpdateBattles();
	}

	return 0;
}
