# Server checks

Every player action is untrusted input. This file is the list of checks the server applies, and the checklist
every new action must pass before it's done. **Update it whenever a check or an action is added or changed.**

## Checklist for a new player action

Answer each one for the new client message. "Not applicable" is a fine answer; "didn't think about it" isn't.

1. **Layout**: added to `IsWellFormedClientMessage` with its exact size (or string rule)? Anything else
   disconnects the sender.
2. **Size**: fits well under `CLIENT_LIMITS.maxBodySize` (1 KiB)? If it needs more, raise the limit deliberately.
3. **Identity**: the acting player comes from the connection (`client->GetID()`), never from message contents?
4. **Registration**: refused for connections that haven't registered (`playerRoster`)?
5. **State**: only allowed in the states where it makes sense (e.g. not while in a battle, only while Showdown
   awaits a choice)? Repeats and out-of-order sends do nothing harmful?
6. **Bounds**: every value from the client range-checked or whitelisted (directions, indexes, choice strings)?
   Nothing client-supplied reaches Showdown except whitelisted choices (`>eval` exists).
7. **Rate**: is it more expensive than a step (V8 work, allocation, broadcasts to many players)? Then it needs
   its own limit on top of the 20 msg/s connection budget, refused quietly.
8. **Ownership / targets**: if it names another player, item or Pokemon, does the actor own it or is the target
   allowed (in range, consenting, exists)?
9. **Broadcast**: does it fan out to many clients? Don't let one client's message cost O(players) unless
   limited, and never relay client bytes as-is; send the server's own data.
10. **Disconnect**: if the player leaves mid-action, is it cleaned up (`OnClientDisconnect`) with no
    leftover state or stuck opponent?
11. **Tested**: add a scenario to `tools/testclient/test_client.cpp` for the malicious version (and the normal
    path), wire it into `tools/run-server-checks.ps1`, and make sure the whole suite passes.
12. **Legitimate clients stay under the limits**: our own game client must never trip a check (e.g. it used to
    send `Client_BeginEncounter` every frame while standing in grass, which the rate limit would punish).

## Checks in place

"Suite check" names are the `CHECK` lines printed by `tools/run-server-checks.ps1`.

| Check | Where | Guards against | Suite check |
|---|---|---|---|
| Max message body 1 KiB, checked before allocating | olc `connection` (`CLIENT_LIMITS`) | Huge `header.size` reserving GBs per connection | `oversize-*`, `size-1024-bytes-accepted` |
| 20 msg/s per connection, burst 40; over = disconnect | olc `AddToIncomingMessageQueue` (`CLIENT_LIMITS`) | Message floods filling the server queue | `flood-200-messages` |
| Exact layout per message type; unknown/server-only types rejected; violation = disconnect | `IsWellFormedClientMessage` | Out-of-bounds reads (crashed the server), wrong-type messages | `malformed-*` |
| Bodyless messages don't inherit the previous message's body | olc `ReadHeader` | Legit clients failing the layout check | `empty-message-after-body` |
| Short reads return an empty value instead of reading out of bounds | olc `message::operator>>`, `PopString` | Memory corruption if a handler misses a size check | (backstop) |
| Disconnect reported as an event; leaving = forfeit | olc `CloseAndReport`, `OnClientDisconnect` | Stuck battles, ghost players | `opponent-leaves-forfeits` |
| Register once per connection | `Client_RegisterWithServer` | Re-register to teleport to spawn | `register-only-once` |
| Movement: one-tile step requests, server owns positions, ID from connection | `HandleStep` | Teleporting, moving other players | `malformed-client-sent-position` |
| Walking speed: 1 step / 0.25 s, burst 3; refused = position correction | `HandleStep` (`StepBudget`) | Speed hacks | `speed-limit-burst`, `walking-speed-accepted`, `invalid-direction-corrected` |
| Steps follow the map: not off its edge, not onto blocked tiles; refused = position correction | `HandleStep` → `TryStep` (`Shared/GameMap.h`) | Walking through water/walls, leaving the map | `blocked-tile-corrected`, `map-edge-corrected` |
| Players spawn at the map's spawn point | `Client_RegisterWithServer` | Spawning on a blocked tile (the map loader refuses such maps) | `blocked-tile-corrected` |
| No movement while in a battle | `HandleStep` | Walking away mid-battle | (manual) |
| Unknown player IDs ignored (client) | `Game::Update` (`Game_UpdatePlayer`) | Null-pointer crash on bad updates | (manual) |
| Battle request: valid opponent, not self, neither in a battle | `StartBattle` | Invalid or double battles | (manual) |
| One battle start per 2 s per challenger | `StartBattle` (`lastBattleStart`) | Start/forfeit loops burning simulator time | `battle-start-cooldown` |
| Battle choices whitelisted (`move 1-4 [terastallize]`, `switch 1-6`, `undo`, `forfeit`) | `MakeBattleChoice` | Raw Showdown commands (`>eval` runs JavaScript) | (manual) |
| Choices only while Showdown awaits one; undo only after choosing | `MakeBattleChoice`, `ChoiceState` | Choice spam, out-of-turn choices | `undo-then-rechoose` |
| Per-player battle output: `|split|` resolved, opponent's `|pp_update|` dropped | `OnBattleOutput` | Seeing the opponent's exact HP, team and moves | (manual) |
| Server stays up and memory stays bounded through all of the above | | | `server-survived`, `server-memory` |

## Actions and the checks they go through

| Client message | Layout | Registered | State | Values | Rate | Notes |
|---|---|---|---|---|---|---|
| `Client_RegisterWithServer` | empty | once only | | | budget | |
| `Client_Step` | 1 byte | yes | not in battle | direction 0-3; `TryStep` on the map | 1 per 0.25 s | |
| `Client_BeginBattle` | `uint32` | via roster | neither in battle | opponent exists, not self | 1 start per 2 s | **no consent, no range check yet** |
| `Client_MakeMove` | string | in a battle | awaited choice / made (undo) | whitelist | budget | |
| `Client_BeginEncounter` | empty | | | | budget | ignored for now |
| `Client_UnregisterWithServer` | empty | | | | budget | ignored for now |

## Testing

```powershell
powershell -ExecutionPolicy Bypass -File tools\run-server-checks.ps1
```

Builds the headless test client (`tools/testclient`), starts a local `x64\Release\Server.exe` on the test map
(`tools/testclient/test-map.tmj`, whose layout the movement checks rely on), runs every
scenario, and prints PASS/FAIL per check (exit code 0 = all passed). Logs go to `tools/testclient/build/logs`.
It refuses to run if anything is already on port 60000: the scenarios are malicious, and one once crashed a
real session. Build the server (Release|x64) first.

Checks marked "(manual)" above aren't in the suite yet. The battle UI was checked by hand (screenshots).
