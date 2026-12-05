#pragma once

#include "SDL.h"
#include <string>
#include <vector>
#include "Camera.h"
#include "../Shared/GameMap.h"

// Draws a map made in Tiled. What the tiles do (blocking, ...) is in the GameMap, which the server loads too.
class TileMap {
public:
	// Loads the map and its tileset images. False, with the reason in `error`, if anything is missing.
	bool Load(const std::string& file, std::string& error);

	void Render(Camera* camera);

	const GameMap& Map() const { return map; }

private:
	GameMap map;
	std::vector<SDL_Texture*> textures; // one per tileset, in map.Tilesets() order
};
