#pragma once


#include <iostream>
#include <random>
#include <unordered_map>

#include "NetCommon.h"
#include "ShowdownService.h"



class PokemonServer : public olc::net::server_interface<GameMsg> {
public:
	PokemonServer(uint16_t nPort) : olc::net::server_interface<GameMsg>(nPort) {
		showdown.onBattleOutput = [this](int battleID, const std::string& output) { OnBattleOutput(battleID, output); };
		WarmUpBattles();
	}

	// Lets the battle simulator run its timers/promise jobs. Call every server loop iteration.
	void UpdateBattles() { showdown.pump(); }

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
	struct ActiveBattle {
		uint32_t players[2]; // player IDs of p1 and p2
	};

	void WarmUpBattles();
	void StartBattle(uint32_t challengerID, uint32_t opponentID);
	void MakeBattleChoice(uint32_t playerID, const std::string& choice);
	void OnBattleOutput(int battleID, const std::string& output);
	void FinishBattle(int battleID);
	void SendBattleText(uint32_t playerID, int battleID, const std::string& text);
	void SendToPlayer(uint32_t playerID, const olc::net::message<GameMsg>& msg);

	ShowdownService showdown;
	std::unordered_map<int, ActiveBattle> battles;
	std::unordered_map<uint32_t, int> playerBattles; // player ID -> the battle they're in
	int nextBattleID = 1;
	std::mt19937 rng{ std::random_device{}() };
};
