# Pokemon MMO (working title)

## What we're building
An MMO for ~1,000 concurrent players per server. Each player has their own "island" (a private map), plus a
shared overworld hub. Map specifics don't matter yet: the current focus is **core mechanics and server
infrastructure**. Players will sink hundreds of hours into this, so **game integrity is the top priority**.

Battles run on Pokemon Showdown (the Cobblemon fork, `cobblemon-showdown`) embedded in the server. Plan for
**as many simultaneous battles as players**: PvP, wild encounters and trainer battles all run on the server
(the last two have one human player; the server decides the other side's moves).

## Non-negotiables
- **Server-authoritative. Assume every client is malicious.** Validate every client message: sizes, bounds,
  ownership, current state. Clients send intents ("move 2", "walk north"), never results. Clients never talk to
  Showdown, and nothing a client sends reaches Showdown except the whitelisted choices in
  `PokemonServer::MakeBattleChoice` (a raw `>` line can run `>eval`, i.e. arbitrary JavaScript).
  Every client message's layout is checked before it's read (`IsWellFormedClientMessage` in
  `PokemonServer.cpp`); a malformed or unexpected message disconnects the client. **Each new client message
  type needs an entry there**, or it'll be rejected.
- **Rate limits, in two layers.** Per connection (`PokemonServer::CLIENT_LIMITS`, enforced in olc on the
  network thread): 1 KiB max body, 20 messages/s with bursts of 40; going over disconnects. Per action, in
  game logic, refusals are just ignored: walking speed (`HandleStep`), one battle start per 2 s, and battle
  choices only while Showdown is waiting for one (`ChoiceState`). Give new expensive actions their own limit.
- **Built for ~1,000 players and ~1,000 battles.** No per-tick or periodic work that scales with player or
  battle count. React to events (messages, disconnects) or sleep until the next deadline. Mind per-battle
  memory and CPU.
- **Follow Cobblemon's lead.** Where cobblemon-showdown already has a mechanism (team format with uuid/HP/
  status/PP, `pp_update`, bag items, captures, species registration), use it rather than inventing our own.
- **Don't modify `cobblemon-showdown` (for now).** Add behaviour through the JS helpers embedded in
  `Server/ShowdownService.cpp` (`kHelpers`), which run alongside its `index.js`.
- **`Server/olcPGEX_Network.h` may be modified.** It's the base we build the server architecture on.

## How we work
- **Iterative, one change at a time.** Propose before anything substantial, then implement one focused piece,
  verify it, and stop for review. No bulk rewrites, no drive-by refactors of working code.
- **No AI slop.** No speculative abstractions, unused code, or "for later" scaffolding. Match the surrounding
  style. Comments explain *why*, not *what*. Small diffs.
- **Every new or changed player action goes through `docs/SERVER_CHECKS.md`**: answer its checklist, add the
  action and any new check to its tables, and test the malicious version. Keep that file current.
- **Run `tools\run-server-checks.ps1` after any server or protocol change**; it must pass (see
  `docs/SERVER_CHECKS.md`).
- **Verify before calling it done.** Build Release|x64 and exercise the real thing (server + clients), not just
  "it compiles". Say plainly what wasn't tested.
- **Git:** commit or push only when asked. Never add Claude as a co-author or any AI attribution.
- Ask when a decision is the owner's to make (design, scope, trade-offs); don't guess.

## Layout
- `Server/`: the authoritative server.
  - `PokemonServer.*`: network message handling, battle lifecycle (start, routing output to players, forfeit on disconnect).
  - `ShowdownService.*`: embeds V8 and runs cobblemon-showdown. Contains the JS prelude (CommonJS `require`,
    console, timers, the stand-in for GraalJS's `js.commonjs-require` that Cobblemon uses) and helpers
    (`importTeam`, `endBattle`, move types on requests, cancel support).
  - `NetCommon.h`: message IDs and structs shared with the client. `PushString`/`PopString` for strings.
  - `SampleTeams.h`: placeholder Smogon teams until players own Pokemon.
  - `olcPGEX_Network.h`: networking (asio). Disconnects are reported as events (`CloseAndReport`).
- `Shared/`: code compiled into both the server and the game. `GameMap.h` loads Tiled maps and holds `TryStep`,
  the one function that decides where a step ends up (the server decides with it, the game predicts with it).
- `Maps/`: maps and tilesets made in Tiled (JSON). How to author them: `docs/MAPS.md`.
- `SDLStuff/`: the game client (SDL2). `TileMap.*` draws the map. Battle sprites are Showdown's, in
  `SDLStuff/assets/sprites/`: animated `gen5ani*` where it exists, else the still `gen5*` PNGs, the same
  fallback Showdown uses (many newer Pokemon have no gen5ani sprite, or no animated back sprite).
  `AnimatedSprite.*` plays them. `BattleScreen.*` is the battle UI (Showdown protocol to readable
  text, menus); `TextRenderer.*` draws text with SDL_ttf; `Json.h` parses `|request|` messages.
- `Client/`: client networking (`PokemonClient`).
- `x64/Release/cobblemon-showdown/cobblemon-showdown/src`: the Showdown build the server loads (not in git).

## Build and run
- Visual Studio 2022, **Release|x64 only** (Debug|x64 lacks the V8 defines). MSBuild from the command line:
  `MSBuild Server\Server.vcxproj -p:Configuration=Release -p:Platform=x64 "-p:SolutionDir=<repo>\\"`, same
  for `SDLStuff\SDLStuff.vcxproj`.
- Dependencies (outside the repo): V8 13.0 monolith at `C:\v8\v8` (`out.gn\x64.release`), SDL2 at
  `C:\SDL2-2.28.5`, SDL2_image at `C:\SDL2_image-2.8.1`, SDL2_ttf at `C:\SDL2_ttf-2.22.0`, asio at
  `C:\asio-1.18.0\include`.
- Pokemon sprites aren't in git (too big): copy Showdown's sprite folders (https://play.pokemonshowdown.com/sprites/)
  `gen5ani`, `gen5ani-back`, `gen5ani-shiny`, `gen5ani-back-shiny`, `gen5`, `gen5-back`, `gen5-shiny`,
  `gen5-back-shiny` into `SDLStuff/assets/sprites/`. Without them battles show names instead of sprites.
- `PreferredToolArchitecture=x64` is required: the 32-bit linker runs out of memory on `v8_monolith.lib`.
- Post-build steps copy `icudtl.dat` (V8), `SDL2_ttf.dll` + `SDLStuff\assets`, and `Maps` (to `maps`) next to
  the exes.
- Run from `x64\Release`: `Server.exe` first (optional argument: a map file, default `maps/hub.tmj`), then
  `2D_GameEngine.exe`. Press B near another player to battle.

## Decisions (and why)
- **Embedded V8, not a Node subprocess:** one process, no IPC; mirrors Cobblemon embedding Showdown in GraalJS.
- **Unbundled Showdown + our own `require`:** Showdown loads data with computed `require` paths that bundlers
  can't follow (an esbuild bundle silently loaded an empty Pokedex).
- **Teams go to Showdown as JSON sets**, with the Cobblemon fields (`uuid`, `movesInfo`) added by `importTeam`;
  `currentHealth`/`status`/`statusDuration` are supported for persistent state.
- **Per-player battle output:** the server resolves `|split|` (exact HP only to the owner) and drops the
  opponent's `|pp_update|` lines (they'd reveal the opponent's whole team and movesets).
- **Disconnect = forfeit**, detected as an event from the network thread (not polled).
- **Server warms Showdown up at startup**, so the first battle doesn't stall for seconds.
- **Maps are made in Tiled; gameplay rules are tile properties.** Rules (what a cell does) are kept apart from
  graphics (layers the game draws), and every rule goes through `TryStep`. New tile features (elevation,
  bridges, ledges, encounters) are a property + a case in `TryStep` + a suite check; see the plan in
  `docs/MAPS.md`. The loader rejects anything it doesn't understand.
- **Islands are editable** (harvesting changes tiles, players place objects). Each island is the player's own
  copy of a template; edits are predicted by the client and verified by the server, like movement. The design
  is in `docs/MAPS.md` ("Editable maps"); map work must stay compatible with it.

## Known gaps (not yet handled)
- One map for everyone (the hub). No islands or map instances yet; positions don't say which map they're on.
- The client trusts its own copy of the map files. A mismatched copy only causes position corrections (the
  server decides), but there's no version check yet.
- Encounters are still client-triggered (`Client_BeginEncounter`, from a hardcoded tall-grass tile) and the server
  ignores them; they should become server-rolled from tile properties (`docs/MAPS.md`).
- No turn/inactivity timer: a connected player who never chooses stalls their battle.
- No cap on connections per IP: rate limits are per connection, so many connections multiply them.
- Challenges need no consent: pressing B starts a battle with the target immediately (anyone within 3 tiles,
  as often as every 2 s), so a player can be dragged into battles repeatedly.
- One V8 isolate on the main thread; scaling to ~1,000 battles will need sharding across worker isolates.
- Teams are sample teams; there's no player-owned Pokemon or persistence yet.
- Some checks in `docs/SERVER_CHECKS.md` are marked "(manual)": not yet covered by the automated suite.
