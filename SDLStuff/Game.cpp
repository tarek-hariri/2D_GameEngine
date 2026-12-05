#include "Game.h"
#include "EncounterTile.h"
#include "Player.h"
#include "TextureManager.h"

#include <climits>
#include <cstdlib>

// How close (in tiles) another player must be for B to challenge them.
constexpr int BATTLE_RANGE = 3;


TileMap* tileMap;
SDL_Renderer* Game::renderer = nullptr;
std::unordered_map<Uint32, Player*> players;
Camera* Game::camera = new Camera;

std::vector<EncounterTile*> game_objects;


Game::Game() {
}
Game::~Game() {

}

bool Game::init(const char* title, int xpos, int ypos, int width, int height, bool fullscreen){
	int flags = 0;
	if (fullscreen) flags = SDL_WINDOW_FULLSCREEN;

	if (!(SDL_Init(SDL_INIT_EVERYTHING) == 0))
		return false;
	if (TTF_Init() != 0) {
		std::cout << "SDL_ttf failed to start: " << TTF_GetError() << std::endl;
		return false;
	}

	std::cout << "Subsystems Initialized" << std::endl;
	window = SDL_CreateWindow(title, xpos, ypos, width, height, flags);

	if (!window)
		return false;

	std::cout << "Window created!" << std::endl;
	renderer = SDL_CreateRenderer(window, -1, 0);
	
	if (!renderer)
		return false;

	SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
	std::cout << "Renderer created!" << std::endl;

	// The same map file the server loads: it checks our steps against it.
	tileMap = new TileMap;
	std::string mapError;
	if (!tileMap->Load("maps/hub.tmj", mapError)) {
		std::cout << "Can't load the map: " << mapError << std::endl;
		return false;
	}

	if (!Connect()) {
		std::cout << "Could not connect." << std::endl;
		return false;
	}
	std::cout << "Connected to server!" << std::endl;

	queuedMovements = std::unordered_map<uint32_t, sPlayerDescription>();
	isRunning = true; // tentatively

	game_objects.push_back(new EncounterTile("assets/tallgrass.png", 2, 3, 16, 16));

	return true;
}

bool Game::Connect(){
	if (client.Connect("127.0.0.1", 60000)) {
		return true;
	}

	return false;
}

void Game::RequestBattle() {
	if (battleID != 0) {
		std::cout << "You're already in battle " << battleID << "\n";
		return;
	}

	// Find the nearest other player.
	const int x = players[nPlayerID]->getX();
	const int y = players[nPlayerID]->getY();
	uint32_t nearestID = 0;
	int nearestDistance = INT_MAX;
	for (auto& [id, player] : players) {
		if (id == nPlayerID) continue;
		const int distance = std::abs(player->getX() - x) + std::abs(player->getY() - y);
		if (distance < nearestDistance) {
			nearestDistance = distance;
			nearestID = id;
		}
	}
	if (nearestDistance > BATTLE_RANGE) {
		std::cout << "Nobody to battle: walk within " << BATTLE_RANGE << " tiles of another player and press B\n";
		return;
	}

	// The server checks the request, picks teams and answers with Server_InitializedBattle (to both of us)
	// or Server_BattleRejected.
	olc::net::message<GameMsg> msg;
	msg.header.id = GameMsg::Client_BeginBattle;
	msg << nearestID;
	client.Send(msg);
	std::cout << "Challenging player " << nearestID << " to a battle...\n";
}

void Game::HandleEvents() {

	// Maybe you'll want to allow some inputs while connecting in the future -- do that here
	if (waitingForConnection) {
		return;
	}
	SDL_Event event;
	const Uint8* keystates = SDL_GetKeyboardState(NULL);

	while (SDL_PollEvent(&event)) {
		if (event.type == SDL_QUIT) {
			isRunning = false;
		}
		else if (battleScreen) {
			battleScreen->HandleEvent(event); // the battle window gets all input while it's open
		}
		else if (event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_B && !event.key.repeat) {
			RequestBattle();
		}
	}

	// In battle: no walking or interacting with the world.
	if (battleScreen) {
		queuedMovements.erase(nPlayerID);
		return;
	}

	bool moving = false;

	// Might want to change logic to prioritize direction that aligns with last move?
	if (keystates[SDL_SCANCODE_UP]) {
		moving = players[nPlayerID]->Move(0, -1);
		if (!moving) {
			sPlayerDescription desc = sPlayerDescription{ nPlayerID, players[nPlayerID]->getX(), players[nPlayerID]->getY() - 1 };
			queuedMovements.insert_or_assign(nPlayerID, desc);

		}
	}
	else if (keystates[SDL_SCANCODE_DOWN]) {
		moving = players[nPlayerID]->Move(0, 1);

		if (!moving) {
			sPlayerDescription desc = sPlayerDescription{ nPlayerID, players[nPlayerID]->getX(), players[nPlayerID]->getY() + 1 };
			queuedMovements.insert_or_assign(nPlayerID, desc);
		}
	}
	else if (keystates[SDL_SCANCODE_RIGHT]) {
		moving = players[nPlayerID]->Move(1, 0);

		if (!moving) {
			sPlayerDescription desc = sPlayerDescription{ nPlayerID, players[nPlayerID]->getX() + 1, players[nPlayerID]->getY()};
			queuedMovements.insert_or_assign(nPlayerID, desc);
		}
	}
	else if (keystates[SDL_SCANCODE_LEFT]) {
		if (!moving) {
			sPlayerDescription desc = sPlayerDescription{ nPlayerID, players[nPlayerID]->getX() - 1, players[nPlayerID]->getY()};
			queuedMovements.insert_or_assign(nPlayerID, desc);
		}
		moving = players[nPlayerID]->Move(-1, 0);
	}
	// No movements, empty da queue
	else {
		queuedMovements.erase(nPlayerID);
	}
	


	// A step started this frame, either from a key press or a queued move that just ran.
	if (moving || players[nPlayerID]->getExecutedQueuedMove()) {
		players[nPlayerID]->resetExecutedQueuedMove();
		SendStep();
	}

}

// Asks the server to confirm the step the player just started. The player walks right away; if the server
// refuses, Server_CorrectPosition puts them back on the server's tile.
void Game::SendStep() {
	Player* me = players[nPlayerID];
	const int dx = me->getX() - reportedX;
	const int dy = me->getY() - reportedY;
	StepDirection direction;
	if (dx == 0 && dy == -1) direction = StepDirection::North;
	else if (dx == 1 && dy == 0) direction = StepDirection::East;
	else if (dx == 0 && dy == 1) direction = StepDirection::South;
	else if (dx == -1 && dy == 0) direction = StepDirection::West;
	else {
		// Not a one-tile step: nothing moved (e.g. a queued step that was blocked), or we're out of step with
		// what we told the server. Either way, go back to the last tile the server knows about.
		if (dx != 0 || dy != 0) me->SnapTo(reportedX, reportedY);
		return;
	}
	reportedX = me->getX();
	reportedY = me->getY();

	olc::net::message<GameMsg> msg;
	msg.header.id = GameMsg::Client_Step;
	msg << static_cast<uint8_t>(direction);
	client.Send(msg);
}

void Game::Update(float deltaTime) {
	if (client.IsConnected()) {
		while (!client.Incoming().empty()) {
			auto msg = client.Incoming().pop_front().msg;

			switch (msg.header.id) {
			case(GameMsg::Client_Accepted): {
				std::cout << "Server accepted client - you're in!\n";
				olc::net::message<GameMsg> msg;
				msg.header.id = GameMsg::Client_RegisterWithServer;
				
				// Send whatever info about the player you want client to know...
				// I think position should be sent by server to client

				client.Send(msg);
				break;
			}
			case(GameMsg::Client_AssignID): {
				msg >> nPlayerID;
				std::cout << "Assigned Client ID = " << nPlayerID << "\n";
				break;
			}
			case(GameMsg::Game_AddPlayer): {
				sPlayerDescription desc;
				msg >> desc;

				players.insert_or_assign(desc.nUniqueID, new Player(std::string("assets/redsinglesprite.png"), desc.xPos, desc.yPos, tileMap, 16, 24, &queuedMovements, desc.nUniqueID, std::string("assets/red_sprites/")));

				if (desc.nUniqueID == nPlayerID) {
					reportedX = desc.xPos; // the server placed us here
					reportedY = desc.yPos;
				}
				if (waitingForConnection && desc.nUniqueID == nPlayerID) {
					// Our player is in!
					// If you were waiting to render the world or something until you were in, do that here.
					waitingForConnection = false;
				}

				break;
			}
			case(GameMsg::Game_RemovePlayer): {
				uint32_t nRemovalID = 0;
				msg >> nRemovalID;
				players.erase(nRemovalID);
				break;
			}
			case(GameMsg::Game_UpdatePlayer): {
				sPlayerDescription desc;
				msg >> desc;

				// Only other players: we move ourselves locally. Ignore IDs we don't know (players[] would
				// create a null entry and crash).
				const auto other = players.find(desc.nUniqueID);
				if (other == players.end() || desc.nUniqueID == nPlayerID) break;

				// Move player (process server input)
				int currentX = other->second->getX();
				int currentY = other->second->getY();
				bool test = other->second->Move(desc.xPos - currentX, desc.yPos - currentY);
				
				// Player still finishing previous movement, can't process update yet so let's store it and execute it when we can
				// queuedMovement holds the latest movement update for each player, so if one is already stored it will overwrite it (although you really shouldn't get that congested)
				if (!test) {
					queuedMovements.insert_or_assign(desc.nUniqueID, desc);
				}
				break;
			}
			case(GameMsg::Server_CorrectPosition): {
				// The server refused a step: go back to where it says we are.
				sPlayerDescription desc;
				msg >> desc;
				const auto me = players.find(nPlayerID);
				if (me == players.end()) break;
				me->second->SnapTo(desc.xPos, desc.yPos);
				reportedX = desc.xPos;
				reportedY = desc.yPos;
				std::cout << "Server corrected our position to (" << desc.xPos << ", " << desc.yPos << ")" << std::endl;
				break;
			}
			case(GameMsg::Server_InitializedBattle): {
				sBattleInfo info;
				msg >> info;
				battleID = info.battleID;
				battleSide = info.side;
				battleOpponentID = info.opponentID;
				std::cout << "=== Battle " << battleID << " started against player " << battleOpponentID
				          << " (you are p" << int(battleSide) << ") ===\n";
				// Open the battle window; whatever the player picks in it goes to the server as Client_MakeMove.
				battleScreen = std::make_unique<BattleScreen>(renderer, battleID, battleSide, [this](const std::string& choice) {
					olc::net::message<GameMsg> choiceMsg;
					choiceMsg.header.id = GameMsg::Client_MakeMove;
					PushString(choiceMsg, choice);
					client.Send(choiceMsg);
				});
				break;
			}
			case(GameMsg::Server_BattleMessage): {
				// Showdown protocol lines meant for us: the battle log (|move|, |-damage|, ...) and our
				// |request| (the JSON of what we can do this turn).
				std::string text = PopString(msg);
				int32_t id = 0;
				msg >> id;
				if (battleScreen && battleScreen->ID() == id) battleScreen->ReceiveProtocol(text);
				break;
			}
			case(GameMsg::Server_BattleEnded): {
				int32_t id = 0;
				msg >> id;
				// The window stays open until the player has read the last messages and closes it.
				if (battleScreen && battleScreen->ID() == id) battleScreen->BattleEnded();
				std::cout << "=== Battle " << id << " is over ===\n";
				break;
			}
			case(GameMsg::Server_BattleRejected): {
				std::cout << "Battle request rejected: " << PopString(msg) << "\n";
				break;
			}

			}
		}
	}

	if (waitingForConnection) {
		return;
	}

	// The player closed the battle window after the battle ended: back to the overworld.
	if (battleScreen && battleScreen->Closed()) {
		battleScreen.reset();
		battleID = 0;
		battleSide = 0;
		battleOpponentID = 0;
	}

	// TO DO: THIS IS NOT GOOD WHEN YOU HAVE A BIG MAP!!!!!! Figure out a way to check the "tile" the player is standing on, once you implement a World/consolidate the map and stuff into one entity.
	// Only once per tile stepped onto, not every frame we stand on it: the server disconnects clients that send
	// more than 20 messages a second.
	const int tileX = players[nPlayerID]->getX(), tileY = players[nPlayerID]->getY();
	const bool newTile = tileX != encounterCheckedX || tileY != encounterCheckedY;
	encounterCheckedX = tileX;
	encounterCheckedY = tileY;
	for (auto tile : game_objects) {
		if (battleScreen || !newTile) break; // no world interaction while battling
		if (tileX == tile->getX() && tileY == tile->getY()) {
			if (tile->checkEncounter()) {
				// Send message to server requesting an encounter for the given tile
				olc::net::message<GameMsg> msg;
				msg.header.id = GameMsg::Client_BeginEncounter;
				client.Send(msg);
			}
		}
	}

	// Update camera position
	camera->update(players[nPlayerID]->getWorldX(), players[nPlayerID]->getWorldY());
	
	// Update each world object
	for (auto it : game_objects)
		it->Update(deltaTime, camera);

	// Update each player
	for (auto it : players)
		it.second->Update(deltaTime, camera);

}

void Game::Render() {
	SDL_RenderClear(renderer);

	// Draw the map
	tileMap->Render(camera);

	for (auto it : game_objects)
		it->Render();

	for (auto it : players)
		it.second->Render();

	// The battle window floats over the world.
	if (battleScreen)
		battleScreen->Render();

	// okay the issue is that camera... figure out how to pupt game objects into the tilemap/world
	SDL_RenderPresent(renderer);
}

void Game::Clean() {
	battleScreen.reset(); // frees its textures and fonts before the renderer and SDL_ttf go away
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	TTF_Quit();
	SDL_Quit();
	std::cout << "Game cleaned. So sanitary." << std::endl;
}
