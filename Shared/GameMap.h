#pragma once

// A map made in the Tiled editor (https://www.mapeditor.org): the map saved as JSON (.tmj), its tilesets as
// separate JSON files (.tsj). The server and the game load the same files. The server checks every step
// against the map; the game draws the layers and predicts its own steps with the same TryStep, so our client
// always agrees with the server and only a tampered one gets corrected.
//
// The conventions a map must follow (custom properties, the spawn point) are in docs/MAPS.md. Loading is
// strict: anything unexpected is an error, so an authoring mistake stops the server at startup instead of
// quietly making tiles walkable.

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Json.h"

// The gameplay rules of one cell, combined from the tiles of every layer at that position.
struct MapCell {
	bool blocked = false; // a tile here has "blocked": nothing can step onto it
};

class GameMap {
public:
	struct Tileset {
		uint32_t firstGid = 0;
		uint32_t tileCount = 0;
		int columns = 0, margin = 0, spacing = 0;
		std::string image;              // path to the tileset image, as the game should open it
		std::vector<MapCell> tileRules; // per tile in the set, from its custom properties
	};
	struct TileLayer {
		std::string name;
		std::vector<uint32_t> gids; // width * height, row by row; 0 = no tile here
	};

	// Returns false and says why in `error` if the map can't be used.
	bool Load(const std::filesystem::path& file, std::string& error) {
		*this = GameMap();
		const Json map = ReadJson(file, error);
		if (!error.empty()) return false;
		const std::filesystem::path dir = file.parent_path();

		if (map["orientation"].asString() != "orthogonal") return Fail(error, "only orthogonal maps are supported");
		if (map["infinite"].asBool()) return Fail(error, "infinite maps aren't supported (Map > Map Properties > Infinite)");
		width = map["width"].asInt();
		height = map["height"].asInt();
		tileWidth = map["tilewidth"].asInt();
		tileHeight = map["tileheight"].asInt();
		if (width < 1 || height < 1 || width > MAX_SIZE || height > MAX_SIZE)
			return Fail(error, "the map must be 1 to " + std::to_string(MAX_SIZE) + " tiles on each side");
		if (tileWidth < 1 || tileHeight < 1) return Fail(error, "missing tile size");

		for (const Json& entry : map["tilesets"].items())
			if (!LoadTileset(entry, dir, error)) return false;
		if (tilesets.empty()) return Fail(error, "the map has no tileset");

		cells.assign(size_t(width) * height, MapCell{});
		bool haveSpawn = false;
		for (const Json& layer : map["layers"].items()) {
			const std::string type = layer["type"].asString();
			const std::string name = layer["name"].asString();
			if (type == "tilelayer") {
				if (!LoadTileLayer(layer, error)) return Fail(error, "layer \"" + name + "\": " + error);
			}
			else if (type == "objectgroup") {
				for (const Json& object : layer["objects"].items()) {
					if (object["name"].asString() != "spawn") continue;
					if (haveSpawn) return Fail(error, "more than one \"spawn\" object");
					haveSpawn = true;
					spawnX = static_cast<int>(object["x"].asNumber(-1) / tileWidth);
					spawnY = static_cast<int>(object["y"].asNumber(-1) / tileHeight);
				}
			}
			else return Fail(error, "layer \"" + name + "\": " + type + " layers aren't supported");
		}

		if (!haveSpawn) return Fail(error, "no \"spawn\" object (a point named spawn in an object layer)");
		if (!InBounds(spawnX, spawnY) || Cell(spawnX, spawnY).blocked)
			return Fail(error, "the spawn point is off the map or on a blocked tile");
		return true;
	}

	int Width() const { return width; }
	int Height() const { return height; }
	int TileWidth() const { return tileWidth; }
	int TileHeight() const { return tileHeight; }
	int SpawnX() const { return spawnX; }
	int SpawnY() const { return spawnY; }
	const std::vector<Tileset>& Tilesets() const { return tilesets; }
	const std::vector<TileLayer>& Layers() const { return layers; }

	bool InBounds(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
	// Only for positions that are InBounds.
	const MapCell& Cell(int x, int y) const { return cells[size_t(y) * width + x]; }

	// The tileset a gid (a tile layer entry) belongs to; nullptr for 0 (no tile). Load checked every gid.
	const Tileset* TilesetFor(uint32_t gid) const {
		const Tileset* found = nullptr;
		for (const Tileset& set : tilesets)
			if (gid >= set.firstGid) found = &set;
		return gid != 0 && found && gid - found->firstGid < found->tileCount ? found : nullptr;
	}

private:
	// A size that catches a typo'd or hostile file before it allocates gigabytes.
	static constexpr int MAX_SIZE = 4096;

	int width = 0, height = 0;
	int tileWidth = 0, tileHeight = 0;
	int spawnX = -1, spawnY = -1;
	std::vector<Tileset> tilesets;
	std::vector<TileLayer> layers;
	std::vector<MapCell> cells;

	static bool Fail(std::string& error, const std::string& why) { error = why; return false; }

	static Json ReadJson(const std::filesystem::path& file, std::string& error) {
		std::ifstream in(file, std::ios::binary);
		if (!in) { error = "can't open " + file.string(); return Json(); }
		std::stringstream text;
		text << in.rdbuf();
		const Json json = Json::Parse(text.str());
		if (json.type() != Json::Type::Object) error = file.string() + " isn't valid JSON (save the map as .tmj)";
		return json;
	}

	bool LoadTileset(const Json& entry, const std::filesystem::path& mapDir, std::string& error) {
		Tileset set;
		set.firstGid = static_cast<uint32_t>(entry["firstgid"].asNumber());
		if (set.firstGid < 1 || (!tilesets.empty() && set.firstGid <= tilesets.back().firstGid))
			return Fail(error, "tilesets must have increasing firstgids");
		if (!entry.has("source")) return Fail(error, "embedded tilesets aren't supported: export the tileset as .tsj");

		const std::filesystem::path file = mapDir / entry["source"].asString();
		const Json json = ReadJson(file, error);
		if (!error.empty()) return false;
		const std::string where = file.filename().string() + ": ";
		if (json["tilewidth"].asInt() != tileWidth || json["tileheight"].asInt() != tileHeight)
			return Fail(error, where + "its tile size differs from the map's");
		if (!json.has("image")) return Fail(error, where + "only single-image tilesets are supported");

		set.tileCount = static_cast<uint32_t>(json["tilecount"].asNumber());
		set.columns = json["columns"].asInt();
		set.margin = json["margin"].asInt();
		set.spacing = json["spacing"].asInt();
		set.image = (file.parent_path() / json["image"].asString()).lexically_normal().string();
		if (set.tileCount < 1 || set.tileCount > uint32_t(MAX_SIZE) * MAX_SIZE || set.columns < 1)
			return Fail(error, where + "bad tilecount or columns");
		set.tileRules.assign(set.tileCount, MapCell{});

		for (const Json& tile : json["tiles"].items()) {
			const int id = tile["id"].asInt(-1);
			if (id < 0 || uint32_t(id) >= set.tileCount) return Fail(error, where + "tile id out of range");
			for (const Json& property : tile["properties"].items()) {
				const std::string name = property["name"].asString();
				if (name == "blocked" && property["type"].asString() == "bool")
					set.tileRules[id].blocked = property["value"].asBool();
				else return Fail(error, where + "tile " + std::to_string(id) + " has an unknown property \"" + name
				                 + "\" (see docs/MAPS.md)");
			}
		}
		tilesets.push_back(std::move(set));
		return true;
	}

	bool LoadTileLayer(const Json& layer, std::string& error) {
		if (layer.has("encoding") && layer["encoding"].asString() != "csv")
			return Fail(error, "set the layer format to CSV (Map > Map Properties > Tile Layer Format)");
		if (layer["width"].asInt() != width || layer["height"].asInt() != height)
			return Fail(error, "its size differs from the map's");
		const Json& data = layer["data"];
		if (data.size() != cells.size()) return Fail(error, "wrong number of tiles");

		// Tiled keeps flip/rotation in a gid's top bits.
		constexpr uint32_t FLIP_FLAGS = 0xF0000000;
		TileLayer tiles{ layer["name"].asString(), std::vector<uint32_t>(cells.size()) };
		for (size_t i = 0; i < cells.size(); i++) {
			const double value = data.at(i).asNumber(-1);
			if (value < 0 || value > double(UINT32_MAX)) return Fail(error, "bad tile value");
			const uint32_t gid = static_cast<uint32_t>(value);
			const std::string at = " at " + std::to_string(i % width) + "," + std::to_string(i / width);
			if (gid & FLIP_FLAGS) return Fail(error, "flipped or rotated tiles aren't supported yet" + at);
			if (gid == 0) continue;
			const Tileset* set = TilesetFor(gid);
			if (!set) return Fail(error, "a tile that isn't in any tileset" + at);
			if (set->tileRules[gid - set->firstGid].blocked) cells[i].blocked = true;
			tiles.gids[i] = gid;
		}
		layers.push_back(std::move(tiles));
		return true;
	}
};

// Where a one-tile step from (x, y) by (dx, dy) ends up. This is the one place that decides how tiles affect
// movement, run by the server (to decide) and the game (to predict): new tile rules (ledges, elevation,
// water) belong here.
struct StepResult {
	bool moved = false;
	int x = 0, y = 0;
};

inline StepResult TryStep(const GameMap& map, int x, int y, int dx, int dy) {
	const int toX = x + dx, toY = y + dy;
	if (!map.InBounds(toX, toY) || map.Cell(toX, toY).blocked) return {};
	return { true, toX, toY };
}
