#pragma once

#include "SDL.h"
#undef main
#include "SDL_image.h"
#include "SDL_ttf.h"
#include <iostream>
#include <memory>
#include <unordered_map>
#include "BattleScreen.h"
#include "TileMap.h"
#include "Settings.h"
#include "../Client/PokemonClient.h"
#include "Camera.h"
#include "DIRECTION.h"


class Game {
public:
	Game();
	~Game();

	// Initializes game screen stuff
	bool init(const char* title, int xpos, int ypos, int width, int height, bool fullscreen);

	void HandleEvents();
	void Update(float deltaTime);
	void Render();
	void Clean();
	bool running() { return isRunning; }

	static SDL_Renderer* renderer;
	static Camera* camera;

private:
	// Connects to server and initiailizes player
	bool Connect();

	// Asks the server to start a battle with the nearest other player (B key).
	void RequestBattle();

	// Asks the server to confirm the one-tile step the player just started.
	void SendStep();
	// The last tile we told the server we were on (or that it put us on). Steps are sent relative to it.
	int reportedX = 0, reportedY = 0;
	// The tile the encounter check last ran for, so it runs once per tile stepped onto.
	int encounterCheckedX = -1, encounterCheckedY = -1;

	// The battle we're in, if any (battleID 0 = none). Set by the server's Server_InitializedBattle and
	// cleared when the player closes the battle window. While it's open the overworld is locked.
	int32_t battleID = 0;
	uint8_t battleSide = 0; // 1 = we're "p1" in the battle log, 2 = "p2"
	uint32_t battleOpponentID = 0;
	std::unique_ptr<BattleScreen> battleScreen;


	std::unordered_map<uint32_t, sPlayerDescription> queuedMovements;

	bool isRunning;
	bool waitingForConnection = true;
	
	PokemonClient client;
	SDL_Window* window;

	int frameCount, timerFPS, lastFrame;
	uint32_t nPlayerID = 0;

};