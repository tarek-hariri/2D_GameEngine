#pragma once

#include <array>

// Gen 9 OU sample teams from Smogon: https://www.smogon.com/forums/threads/sv-ou-sample-teams.3712513/
// They're in Showdown's export format (what Smogon, pokepast.es and the Showdown teambuilder give you),
// so you can paste more in as-is. ShowdownService::importTeam() converts them for the simulator.
struct SampleTeam {
	const char* name;
	const char* exportText;
};

inline constexpr std::array<SampleTeam, 4> kSampleTeams = { {
	{ "Life Orb Outrage Dragonite + Hazards Deoxys-S HO by Vert (https://pokepast.es/57780b9afe26d51b)", R"(
Dragonite @ Life Orb
Ability: Multiscale
Tera Type: Fire
EVs: 252 Atk / 4 Def / 252 Spe
Adamant Nature
- Outrage
- Fire Punch
- Extreme Speed
- Dragon Dance

Great Tusk @ Booster Energy
Ability: Protosynthesis
Tera Type: Ghost
EVs: 248 HP / 4 Atk / 4 Def / 252 Spe
Jolly Nature
- Headlong Rush
- Ice Spinner
- Taunt
- Bulk Up

Deoxys-Speed @ Focus Sash
Ability: Pressure
Tera Type: Ghost
EVs: 248 HP / 8 Def / 252 Spe
Timid Nature
IVs: 0 Atk
- Taunt
- Stealth Rock
- Spikes
- Skill Swap

Gholdengo @ Custap Berry
Ability: Good as Gold
Tera Type: Fairy
EVs: 248 HP / 176 Def / 72 SpA / 12 Spe
Modest Nature
IVs: 0 Atk
- Shadow Ball
- Make It Rain
- Recover
- Nasty Plot

Zamazenta @ Life Orb
Ability: Dauntless Shield
Tera Type: Steel
EVs: 252 Atk / 4 SpD / 252 Spe
Adamant Nature
- Close Combat
- Crunch
- Heavy Slam
- Ice Fang

Iron Valiant @ Booster Energy
Ability: Quark Drive
Tera Type: Ghost
EVs: 4 Atk / 252 SpA / 252 Spe
Naive Nature
- Moonblast
- Knock Off
- Taunt
- Destiny Bond
)" },

	{ "Hawlucha + Gholdengo Grassy Terrain by Attribute (https://pokepast.es/43eb8733a7cff75e)", R"(
Hawlucha (F) @ Grassy Seed
Ability: Unburden
Tera Type: Steel
EVs: 192 HP / 252 Atk / 64 Spe
Adamant Nature
- Swords Dance
- Acrobatics
- Low Kick
- Roost

Samurott-Hisui (F) @ Assault Vest
Ability: Sharpness
Tera Type: Poison
EVs: 160 HP / 32 Atk / 248 SpD / 68 Spe
Adamant Nature
- Ceaseless Edge
- Sucker Punch
- Knock Off
- Flip Turn

Rillaboom (F) @ Lum Berry
Ability: Grassy Surge
Tera Type: Fire
EVs: 112 HP / 252 Atk / 144 Spe
Adamant Nature
- Swords Dance
- Grassy Glide
- Knock Off
- Wood Hammer

Gholdengo @ Choice Scarf
Ability: Good as Gold
Tera Type: Steel
EVs: 252 SpA / 4 SpD / 252 Spe
Timid Nature
IVs: 0 Atk
- Make It Rain
- Shadow Ball
- Recover
- Trick

Kyurem @ Assault Vest
Ability: Pressure
Tera Type: Poison
EVs: 4 Def / 252 SpA / 252 Spe
Timid Nature
IVs: 0 Atk
- Earth Power
- Focus Blast
- Freeze-Dry
- Ice Beam

Landorus-Therian (M) @ Rocky Helmet
Ability: Intimidate
Tera Type: Ghost
EVs: 248 HP / 12 Def / 248 Spe
Timid Nature
- Stealth Rock
- Earth Power
- U-turn
- Taunt
)" },

	{ "Life Orb Ceruledge Screens by hellom (https://pokepast.es/f3c47120f38435fc)", R"(
Zamazenta @ Leftovers
Ability: Dauntless Shield
Tera Type: Steel
EVs: 4 Atk / 252 Def / 252 Spe
Jolly Nature
- Body Press
- Heavy Slam
- Iron Defense
- Roar

Iron Hands @ Booster Energy
Ability: Quark Drive
Tera Type: Bug
EVs: 252 Atk / 4 SpD / 252 Spe
Adamant Nature
- Supercell Slam
- Close Combat
- Ice Punch
- Heavy Slam

Ceruledge (F) @ Life Orb
Ability: Weak Armor
Tera Type: Ghost
EVs: 252 Atk / 4 SpD / 252 Spe
Adamant Nature
- Poltergeist
- Bitter Blade
- Shadow Sneak
- Swords Dance

Iron Valiant @ Booster Energy
Ability: Quark Drive
Tera Type: Steel
EVs: 248 SpA / 8 SpD / 252 Spe
Timid Nature
IVs: 0 Atk
- Moonblast
- Thunderbolt
- Focus Blast
- Calm Mind

Deoxys-Speed @ Light Clay
Ability: Pressure
Tera Type: Steel
EVs: 248 HP / 8 Def / 252 Spe
Timid Nature
IVs: 0 Atk
- Reflect
- Light Screen
- Taunt
- Teleport

Glimmora (F) @ Red Card
Ability: Toxic Debris
Tera Type: Ghost
EVs: 248 HP / 252 Def / 8 Spe
Bold Nature
- Earth Power
- Mortal Spin
- Stealth Rock
- Spikes
)" },

	{ "Offensive Cresselia Screens by Storm Zone (https://pokepast.es/a4c4b08f0dabaaa8)", R"(
Byakko (Raging Bolt) @ Booster Energy
Ability: Protosynthesis
Tera Type: Fairy
EVs: 248 HP / 8 Def / 252 SpA
Modest Nature
IVs: 20 Atk
- Calm Mind
- Thunderbolt
- Thunderclap
- Dragon Pulse

Alice (Ogerpon-Wellspring) (F) @ Wellspring Mask
Ability: Water Absorb
EVs: 252 Atk / 4 SpD / 252 Spe
Jolly Nature
- Taunt
- Ivy Cudgel
- Knock Off
- Power Whip

Trojan (Zamazenta) @ Light Clay
Ability: Dauntless Shield
Shiny: Yes
Tera Type: Steel
EVs: 104 HP / 248 Def / 156 Spe
Jolly Nature
- Reflect
- Light Screen
- Body Press
- Heavy Slam

Crescent (Cresselia) @ Leftovers
Ability: Levitate
Shiny: Yes
Tera Type: Fairy
EVs: 172 HP / 252 SpA / 84 Spe
Modest Nature
IVs: 0 Atk
- Stored Power
- Moonblast
- Lunar Blessing
- Calm Mind

Bullet (Glimmora) (M) @ Red Card
Ability: Toxic Debris
Shiny: Yes
Tera Type: Ghost
EVs: 248 HP / 252 Def / 8 SpD
Bold Nature
- Stealth Rock
- Spikes
- Mortal Spin
- Earth Power

Overgod (Kingambit) (M) @ Leftovers
Ability: Supreme Overlord
Shiny: Yes
Tera Type: Fire
EVs: 248 HP / 252 Atk / 8 Def
Adamant Nature
- Swords Dance
- Iron Head
- Low Kick
- Sucker Punch
)" },
} };
