# Maps

Maps are made in [Tiled](https://www.mapeditor.org) and live in `Maps/`. The server and the game load the same
files (`Shared/GameMap.h`): the server checks every step against the map, the game draws it and predicts its
own steps with the same rules (`TryStep`). Post-build steps copy `Maps/` to `x64/Release/maps`.

The hub is `Maps/hub.tmj`. The check suite uses its own `tools/testclient/test-map.tmj`; the scenarios rely on
its layout, so don't edit it for looks.

## Rules a map must follow

The loader is strict: anything it doesn't understand stops the server with a message saying what and where.
That's on purpose, so a typo can't quietly make water walkable.

- **Formats**: save maps as JSON (`.tmj`) and tilesets as separate JSON files (`.tsj`), not Tiled's default
  `.tmx`/`.tsx`. Embedded tilesets aren't supported (use "Export As" on a tileset, or create it as `.tsj`).
- **Map settings**: orthogonal, not infinite, 16x16 px tiles, tile layer format CSV.
- **Tilesets**: one image per tileset ("Based on Tileset Image"), 16x16 tiles. Margin and spacing are fine.
- **Layers**: tile layers are drawn bottom to top. Object layers hold markers. Group and image layers aren't
  supported yet.
- **Tiles**: no flipped or rotated tiles yet.
- **Spawn**: one point object named `spawn` in an object layer, on a tile that isn't blocked.

## Tile properties

Set on tiles in the tileset (select a tile, then Custom Properties), so every use of that tile gets it.
A cell takes the rules of every tile stacked on it, across all layers.

| Property | Type | Meaning |
|---|---|---|
| `blocked` | bool | Nothing can step onto this cell (water, walls, tree trunks). |

Unknown properties are errors. A new property means new behaviour: add it to `GameMap::LoadTileset`, handle it
in `TryStep`, document it here, and add a check for it to the suite (`docs/SERVER_CHECKS.md`).

## Planned

How the features we know are coming fit this model (not built yet):

- **Overhead layers** (canopies, roofs): tile layers drawn above the player. Drawing only; no rules.
- **Elevation and bridges**: an elevation per cell; you can step between cells of the same elevation or onto a
  transition cell. Bridge cells keep your elevation, so you can cross over or pass under.
- **Ledges**: a direction property. Stepping onto the ledge in that direction jumps you past it; any other
  direction is blocked. `TryStep` already returns where a step ends up, which may be two tiles away.
- **Wild encounters**: an encounter kind per tile (grass, water, cave), encounter tables per map area. The server
  rolls for an encounter when it accepts a step; clients won't ask for encounters.
- **Doors and warps**: objects in an object layer, like `spawn`.

## Editable maps (planned)

Players will change their islands: harvest resources (a tree becomes a stump), till ground, place things
(chests, fences, crops, machines). None of this is built yet. Each piece lands with the first feature that needs
it, but map work before then must not contradict this design.

### Templates and instances

- A **template** is a Tiled file: immutable, loaded once. That's what `GameMap` is today.
- An **instance** is a live map that players are on. The hub is one instance of its template, not editable.
- An **island** is an instance copied from the island template when the player's island is created. From then on
  it's the player's own map. Islands don't follow later template changes (that would overwrite what players
  built). A template change applies to new islands, or to old ones through a migration we write deliberately.
- A player's position includes which instance they're on. Position updates and edits go only to players on
  that instance.
- An instance is in memory only while someone is on it. It's saved when it changes and unloaded when empty.

### Two kinds of edit

| | Tile change | Placed object |
|---|---|---|
| Examples | tree → stump, grass → farmland, ore rock → rubble | chest, fence, crafting bench, crop, machine |
| What it is | a different tile at (layer, x, y) | a thing with its own identity and data, covering one or more cells |
| Stored as | the cell's tile | type, position, its own data (contents, owner, timestamps) |
| Affects movement through | the new tile's properties | the object type's properties (e.g. `blocked`) |

The rule of thumb: if it needs its own data, it's an object.

### Stable tile names

Tiled's gids depend on tileset order, so they're never saved or sent. Every tile gets a permanent name as a tile
property (`tree_oak`, `stump`, `farmland`). Saves and network messages use names, and gids stay internal to
loading and drawing. Game rules attach to names too ("harvesting `tree_oak` gives wood and leaves `stump`"),
kept as server data, apart from the map files.

### Rules per cell

Today every cell's rules (`MapCell`) are combined from its layers once, at load. With edits, a cell's rules are
recombined from its current tiles and objects whenever one of them changes. That's one cell, a few layers: cheap.
`TryStep` doesn't change.

### Edits are predicted, like movement

Edits must feel instant, so the client applies them immediately and the server verifies them, the same model as
movement:

1. **One shared rule.** A `TryEdit` in `Shared/` (next to `TryStep`) decides whether an action is allowed and
   what it changes: range and facing, the tile's type, the tool, whether the instance and cell may be edited.
   The client predicts with it and the server decides with it, so our client is only ever corrected when
   something changed that it couldn't know about (another player got to the tree first, the tile changed).
2. **The client sends the intent, not the result**: "use the held axe on the tile I'm facing", "place item from
   slot 3 at x,y", tagged with a per-connection sequence number. It applies the predicted change right away (new
   tile, recombined cell rules, the expected inventory change) and remembers it as pending.
3. **The server checks everything** with `TryEdit` against its own state, plus what the client can't be trusted
   with: inventory and tool ownership, permission to edit this island, a rate limit. It applies accepted edits,
   saves the instance and sends the change to everyone else on the instance.
4. **The server answers every edit** with its sequence number and the authoritative state of the affected cells
   (and inventory). The client overwrites those cells with it, then re-applies any later pending edits to them.
   An accepted edit therefore changes nothing on screen; a refused one snaps back.
5. **Only the server decides anything random** (drop amounts, rare drops). The client shows the certain part
   right away (the tree becomes a stump) and the random part when the answer arrives.
6. **Placed objects** get a temporary client-side ID while pending; the server's answer gives the real one.
7. **Steps and edits go in one ordered stream per connection.** The server handles them in the order sent, so an
   edit predicted right after a predicted step is checked from the same position the client predicted from.

Every edit action goes through `docs/SERVER_CHECKS.md` like any other player action, including a suite scenario
for the malicious version (editing someone else's island, out of range, without the tool, too fast).

### Saving

An island save is its palette of tile names, one grid of palette indexes per layer, and its objects. A 64x64
island with 3 layers is about 25 KB, so 1,000 islands are about 25 MB. Saving whole islands is simpler than
saving changes against the template, and fits islands not following template updates.

### No ticking

Crops, regrowing trees and machines store timestamps ("planted at T"), not timers. Their state is computed
from the time when someone looks or interacts, so idle islands cost nothing. That's the "no per-tick work that
scales with players" rule in `CLAUDE.md`.

### When to send what

- **Entering an instance**: the full snapshot (a few KB).
- **After that**: only the cells and objects that change.
- **The hub** stays in the client's own files, since it never changes.
