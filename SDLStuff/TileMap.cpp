#include "TileMap.h"
#include "TextureManager.h"

bool TileMap::Load(const std::string& file, std::string& error) {
	if (!map.Load(file, error)) return false;
	if (map.TileWidth() != TILE_SIZE || map.TileHeight() != TILE_SIZE) {
		error = "the game draws " + std::to_string(TILE_SIZE) + "px tiles";
		return false;
	}
	for (const GameMap::Tileset& set : map.Tilesets()) {
		SDL_Texture* texture = TextureManager::LoadTexture(set.image);
		if (!texture) {
			error = "can't load the tileset image " + set.image;
			return false;
		}
		textures.push_back(texture);
	}
	return true;
}

void TileMap::Render(Camera* camera) {
	SDL_Rect srcRect{ 0, 0, TILE_SIZE, TILE_SIZE };
	SDL_Rect destRect{ 0, 0, int(SCALED_TILE_SIZE), int(SCALED_TILE_SIZE) };
	const std::vector<GameMap::Tileset>& tilesets = map.Tilesets();

	// Layers in Tiled's order: bottom to top.
	for (const GameMap::TileLayer& layer : map.Layers()) {
		for (int y = 0; y < map.Height(); y++) {
			for (int x = 0; x < map.Width(); x++) {
				const uint32_t gid = layer.gids[size_t(y) * map.Width() + x];
				const GameMap::Tileset* set = map.TilesetFor(gid);
				if (!set) continue; // no tile here
				const uint32_t tile = gid - set->firstGid;
				srcRect.x = set->margin + int(tile % set->columns) * (TILE_SIZE + set->spacing);
				srcRect.y = set->margin + int(tile / set->columns) * (TILE_SIZE + set->spacing);
				destRect.x = int(camera->getWorldStartX() + x * SCALED_TILE_SIZE);
				destRect.y = int(camera->getWorldStartY() + y * SCALED_TILE_SIZE);
				TextureManager::Draw(textures[set - tilesets.data()], srcRect, destRect);
			}
		}
	}
}
