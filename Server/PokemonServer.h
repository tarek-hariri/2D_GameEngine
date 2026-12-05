#pragma once


#include <chrono>
#include <iostream>
#include <random>
#include <unordered_map>

#include "NetCommon.h"
#include "ShowdownService.h"
#include "../Shared/GameMap.h"



class PokemonServer : public olc::net::server_interface<GameMsg> {
public:
	// What a client may send before it's disconnected (enforced in olc, on the network thread):
	// - Bodies of at most 1 KiB. Client messages are tiny (the biggest today is a ~25-byte battle choice), so
	//   anything bigger is an attack, refused before the server allocates it.
	// - 20 messages/s, with bursts of up to 40. A real player sends ~3-4/s while walking plus the occasional
	//   battle action, so this only trips on floods.
	static constexpr olc::net::connection_limits CLIENT_LIMITS{ 1024, 20.0, 40.0 };

	PokemonServer(uint16_t nPort, GameMap world) : olc::net::server_interface<GameMsg>(nPort, CLIENT_LIMITS), map(std::move(world)) {
		showdown.onBattleOutput = [this](int battleID, const std::string& output) { OnBattleOutput(battleID, output); };
		WarmUpBattles();
	}

	// Lets the battle simulator run its timers/promise jobs. Call every server loop iteration.
	void UpdateBattles() { showdown.pump(); }

	// Tells clients about players who left since the last call. Call after Update().
	void AnnounceRemovedPlayers();

	std::unordered_map<uint32_t, sPlayerDescription> playerRoster;
	std::vector<uint32_t> garbageIDs;

protected:
	bool OnClientConnect(std::shared_ptr < olc::net::connection<GameMsg>> client) override {
		return true;
	}

	void OnClientValidated(std::shared_ptr<olc::net::connection<GameMsg>> client) override {
		olc::net::message<GameMsg> msg;
		msg.header.id = GameMsg::Client_Accepted;
		client->Send(msg);
	}

	void OnClientDisconnect(std::shared_ptr<olc::net::connection<GameMsg>> client) override;

	void OnMessage(std::shared_ptr<olc::net::connection<GameMsg>> client, olc::net::message<GameMsg>& msg) override;

private:
	// Whether Showdown is waiting for a player's choice, so choices it isn't waiting for never reach it.
	enum class ChoiceState : uint8_t {
		NotNeeded, // no request open (between turns, or the opponent must act first)
		Awaited,   // a |request| is open: a move/switch is expected
		Made,      // chosen; waiting for the opponent (only "undo" is expected)
	};

	struct ActiveBattle {
		uint32_t players[2]; // player IDs of p1 and p2
		ChoiceState choice[2] = { ChoiceState::NotNeeded, ChoiceState::NotNeeded };
	};

	// Walking speed limit: steps earn back "credit" over time and each step spends one.
	struct StepBudget {
		double credit = 0;
		std::chrono::steady_clock::time_point lastStep{};
	};

	void HandleStep(std::shared_ptr<olc::net::connection<GameMsg>> client, uint8_t direction);

	void WarmUpBattles();
	void StartBattle(uint32_t challengerID, uint32_t opponentID);
	void MakeBattleChoice(uint32_t playerID, const std::string& choice);
	void OnBattleOutput(int battleID, const std::string& output);
	void FinishBattle(int battleID);
	void SendBattleText(uint32_t playerID, int battleID, const std::string& text);
	void SendToPlayer(uint32_t playerID, const olc::net::message<GameMsg>& msg);

	GameMap map; // the one map everyone is on, until there are islands
	ShowdownService showdown;
	std::unordered_map<int, ActiveBattle> battles;
	std::unordered_map<uint32_t, int> playerBattles; // player ID -> the battle they're in
	std::unordered_map<uint32_t, StepBudget> stepBudgets;
	std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> lastBattleStart; // per challenger
	int nextBattleID = 1;
	std::mt19937 rng{ std::random_device{}() };
};
