#include "BattleScreen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <unordered_map>

#include "Settings.h"

namespace {

// ---- look --------------------------------------------------------------------
constexpr const char* FONT_PATH = "assets/font.ttf";
constexpr int TEXT_SIZE = 24;
constexpr int SMALL_SIZE = 16;

constexpr int WIN_W = 744, WIN_H = 616;
constexpr int WIN_X = (DISPLAY_WIDTH - WIN_W) / 2, WIN_Y = (DISPLAY_HEIGHT - WIN_H) / 2;
constexpr int PAD = 12;
const SDL_Rect WINDOW{ WIN_X, WIN_Y, WIN_W, WIN_H };
// The battle scene on top (like the games: the opponent far right, your Pokemon near left, cut off by the
// text box), then the message box and the menu.
const SDL_Rect SCENE{ WIN_X + PAD, WIN_Y + 28, WIN_W - 2 * PAD, 320 };
const SDL_Rect OPP_BOX{ SCENE.x + 16, SCENE.y + 16, 300, 66 };
const SDL_Rect MY_BOX{ SCENE.x + SCENE.w - 16 - 300, SCENE.y + SCENE.h - 16 - 76, 300, 76 };
const SDL_Rect MSG_BOX{ WIN_X + PAD, SCENE.y + SCENE.h + 8, WIN_W - 2 * PAD, 80 };
const SDL_Rect MENU_AREA{ WIN_X + PAD, MSG_BOX.y + MSG_BOX.h + 8, WIN_W - 2 * PAD, 164 };

// Pokemon sprites: Showdown's animated gen5ani set, or its still gen5 set for Pokemon gen5ani doesn't have
// (assets/sprites/gen5ani*, gen5*). Drawn at the overworld's pixel scale, centred on these points as Showdown
// centres them.
constexpr int SPRITE_SCALE = 2;
constexpr const char* SPRITE_DIR = "assets/sprites/";
const SDL_Point OPP_PLATFORM{ SCENE.x + 540, SCENE.y + 196 };
const SDL_Point MY_PLATFORM{ SCENE.x + 190, SCENE.y + SCENE.h - 12 };
const SDL_Point OPP_SPRITE{ OPP_PLATFORM.x, OPP_PLATFORM.y - 76 };
const SDL_Point MY_SPRITE{ MY_PLATFORM.x, MY_PLATFORM.y - 64 };

constexpr SDL_Color WINDOW_FILL{ 18, 22, 34, 220 }; // slightly see-through
constexpr SDL_Color WINDOW_BORDER{ 232, 232, 240, 255 };
constexpr SDL_Color PANEL_FILL{ 40, 48, 70, 235 };
constexpr SDL_Color PANEL_BORDER{ 150, 160, 190, 255 };
constexpr SDL_Color BUTTON_FILL{ 56, 66, 96, 240 };
constexpr SDL_Color BUTTON_DISABLED{ 44, 46, 56, 220 };
constexpr SDL_Color CURSOR{ 248, 208, 64, 255 };
constexpr SDL_Color WHITE{ 248, 248, 248, 255 };
constexpr SDL_Color GREY{ 140, 144, 156, 255 };
constexpr SDL_Color SHADOW{ 36, 36, 48, 255 };
constexpr SDL_Color DARK_TEXT{ 32, 32, 40, 255 };

SDL_Color TypeColor(const std::string& type) {
	static const std::unordered_map<std::string, SDL_Color> colors = {
		{ "Normal", { 168, 168, 120, 255 } }, { "Fire", { 240, 128, 48, 255 } },    { "Water", { 104, 144, 240, 255 } },
		{ "Electric", { 248, 208, 48, 255 } }, { "Grass", { 120, 200, 80, 255 } },  { "Ice", { 152, 216, 216, 255 } },
		{ "Fighting", { 192, 48, 40, 255 } }, { "Poison", { 160, 64, 160, 255 } },  { "Ground", { 224, 192, 104, 255 } },
		{ "Flying", { 168, 144, 240, 255 } }, { "Psychic", { 248, 88, 136, 255 } }, { "Bug", { 168, 184, 32, 255 } },
		{ "Rock", { 184, 160, 56, 255 } },    { "Ghost", { 112, 88, 152, 255 } },   { "Dragon", { 112, 56, 248, 255 } },
		{ "Dark", { 112, 88, 72, 255 } },     { "Steel", { 184, 184, 208, 255 } },  { "Fairy", { 238, 153, 172, 255 } },
		{ "Stellar", { 64, 181, 165, 255 } },
	};
	const auto it = colors.find(type);
	return it == colors.end() ? SDL_Color{ 104, 160, 144, 255 } : it->second;
}

SDL_Color StatusColor(const std::string& status) {
	if (status == "par") return { 216, 176, 32, 255 };
	if (status == "brn") return { 224, 104, 48, 255 };
	if (status == "psn" || status == "tox") return { 160, 64, 160, 255 };
	if (status == "slp") return { 128, 128, 128, 255 };
	if (status == "frz") return { 104, 176, 216, 255 };
	return { 96, 96, 96, 255 };
}

SDL_Color Darken(SDL_Color c, float f) {
	return { Uint8(c.r * f), Uint8(c.g * f), Uint8(c.b * f), c.a };
}

// ---- strings -----------------------------------------------------------------
std::vector<std::string> Split(const std::string& s, char sep) {
	std::vector<std::string> parts;
	size_t start = 0;
	while (true) {
		const size_t end = s.find(sep, start);
		parts.push_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if (end == std::string::npos) return parts;
		start = end + 1;
	}
}

std::string Trim(const std::string& s) {
	const size_t a = s.find_first_not_of(' ');
	const size_t b = s.find_last_not_of(' ');
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool StartsWith(const std::string& s, const std::string& prefix) {
	return s.rfind(prefix, 0) == 0;
}

std::string Upper(std::string s) {
	for (char& c : s) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
	return s;
}

std::string Capitalize(std::string s) {
	if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = char(s[0] - 'a' + 'A');
	return s;
}

// Showdown's sprite file name for a species: "Rotom-Wash" -> "rotom-wash", "Mr. Mime" -> "mrmime",
// "Urshifu-Rapid-Strike" -> "urshifu-rapidstrike". The name is the species up to the first hyphen, then the
// forme, except for species whose own name has a hyphen.
std::string SpriteID(std::string species) {
	auto toID = [](const std::string& s) {
		std::string id;
		for (unsigned char c : s) {
			if (c >= 'A' && c <= 'Z') id += char(c - 'A' + 'a');
			else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) id += char(c);
		}
		return id;
	};
	for (size_t at; (at = species.find("\xC3\xA9")) != std::string::npos;) species.replace(at, 2, "e"); // Flabébé

	static const char* hyphenated[] = { "Ho-Oh", "Porygon-Z", "Jangmo-o", "Hakamo-o", "Kommo-o", "Nidoran-F",
	                                    "Nidoran-M", "Ting-Lu", "Chien-Pao", "Wo-Chien", "Chi-Yu" };
	size_t baseLength = species.find('-');
	for (const char* name : hyphenated) {
		const size_t length = std::char_traits<char>::length(name);
		if (StartsWith(species, name) && (species.size() == length || species[length] == '-')) baseLength = length;
	}
	if (baseLength == std::string::npos || baseLength >= species.size()) return toID(species);
	return toID(species.substr(0, baseLength)) + "-" + toID(species.substr(baseLength + 1));
}

// "move: Taunt" -> "Taunt", "item: Life Orb" -> "Life Orb", "ability: Levitate" -> "Levitate"
std::string EffectName(const std::string& effect) {
	for (const char* prefix : { "move: ", "item: ", "ability: ", "pokemon: " }) {
		if (StartsWith(effect, prefix)) return effect.substr(std::char_traits<char>::length(prefix));
	}
	return effect;
}

std::string StatName(const std::string& id) {
	if (id == "atk") return "Attack";
	if (id == "def") return "Defense";
	if (id == "spa") return "Sp. Atk";
	if (id == "spd") return "Sp. Def";
	if (id == "spe") return "Speed";
	if (id == "accuracy") return "accuracy";
	if (id == "evasion") return "evasiveness";
	return id;
}

// ---- drawing ---------------------------------------------------------------------
void Fill(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c) {
	SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
	SDL_RenderFillRect(r, &rect);
}

void Outline(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c, int thickness = 1) {
	SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
	for (int i = 0; i < thickness; i++) {
		const SDL_Rect inner{ rect.x + i, rect.y + i, rect.w - 2 * i, rect.h - 2 * i };
		SDL_RenderDrawRect(r, &inner);
	}
}

bool Inside(const SDL_Rect& rect, int x, int y) {
	return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

} // namespace

// =================================================================================
BattleScreen::BattleScreen(SDL_Renderer* renderer, int battleID, int mySide, SendChoice sendChoice)
	: renderer(renderer), text(renderer, FONT_PATH, TEXT_SIZE), small(renderer, FONT_PATH, SMALL_SIZE),
	  battleID(battleID), mySide(mySide == 2 ? 1 : 0), sendChoice(std::move(sendChoice)) {
	pokemonWord = text.HasGlyph(0xE9) ? "POK\xC3\xA9MON" : "POKEMON";
	if (small.HasGlyph(0x2642) && small.HasGlyph(0x2640)) {
		maleSymbol = "\xE2\x99\x82";
		femaleSymbol = "\xE2\x99\x80";
	}
}

// ---- incoming protocol ---------------------------------------------------------------
void BattleScreen::ReceiveProtocol(const std::string& lines) {
	for (const std::string& line : Split(lines, '\n')) ParseLine(line);
	if (message.empty()) NextMessage();
}

void BattleScreen::BattleEnded() {
	ended = true;
}

void BattleScreen::Say(const std::string& text, std::function<void()> apply) {
	events.push_back({ text, std::move(apply) });
}

void BattleScreen::Silently(std::function<void()> apply) {
	events.push_back({ "", std::move(apply) });
}

// Shows the next message. Silent changes before it happen first; the ones right after it happen with it
// (so the HP bar drops while "It's super effective!" is on screen, not after it).
void BattleScreen::NextMessage() {
	message.clear();
	while (!events.empty()) {
		Event e = std::move(events.front());
		events.pop_front();
		if (e.apply) e.apply();
		if (!e.text.empty()) {
			message = e.text;
			break;
		}
	}
	while (!events.empty() && events.front().text.empty()) {
		Event e = std::move(events.front());
		events.pop_front();
		if (e.apply) e.apply();
	}
}

int BattleScreen::SideOf(const std::string& ident) const {
	return ident.size() > 1 && ident[0] == 'p' && ident[1] == '2' ? 1 : 0;
}

std::string BattleScreen::NameOf(const std::string& ident) {
	const size_t colon = ident.find(": ");
	return colon == std::string::npos ? ident : ident.substr(colon + 2);
}

std::string BattleScreen::Who(const std::string& ident) const {
	return SideOf(ident) == mySide ? NameOf(ident) : "the opposing " + NameOf(ident);
}

std::string BattleScreen::Team(int side) const {
	return side == mySide ? "your team" : "the opposing team";
}

std::string BattleScreen::OpponentName() const {
	const std::string& name = sides[1 - mySide].name;
	return name.empty() ? "your opponent" : name;
}

std::string BattleScreen::ActiveName() const {
	return sides[mySide].hasActive ? sides[mySide].active.name : pokemonWord;
}

// "Raging Bolt, Byakko, L50, F, shiny, tera:Fairy" (cobblemon-showdown puts the Pokemon's uuid 2nd)
void BattleScreen::ParseDetails(const std::string& details, Mon& mon) {
	const std::vector<std::string> parts = Split(details, ',');
	mon.species = Trim(parts[0]);
	mon.level = 100;
	mon.gender.clear();
	mon.shiny = false;
	for (size_t i = 1; i < parts.size(); i++) {
		const std::string p = Trim(parts[i]);
		if (p == "M" || p == "F") mon.gender = p;
		else if (p == "shiny") mon.shiny = true;
		else if (p.size() > 1 && p[0] == 'L' && std::all_of(p.begin() + 1, p.end(), [](unsigned char c) { return c >= '0' && c <= '9'; })) mon.level = std::atoi(p.c_str() + 1);
		else if (StartsWith(p, "tera:")) mon.teraType = p.substr(5);
	}
}

// "260/391 par", "67/100", "0 fnt"
void BattleScreen::ParseCondition(const std::string& condition, Mon& mon) {
	const size_t space = condition.find(' ');
	const std::string hp = condition.substr(0, space);
	const std::string status = space == std::string::npos ? "" : condition.substr(space + 1);
	const size_t slash = hp.find('/');
	mon.hp = std::atoi(hp.c_str());
	if (slash != std::string::npos) mon.maxhp = std::atoi(hp.c_str() + slash + 1);
	mon.fainted = status == "fnt" || (mon.hp <= 0 && mon.maxhp > 0);
	mon.status = status == "fnt" ? "" : status;
}

void BattleScreen::SetRequest(const Json& json) {
	Request r;
	r.valid = true;
	r.wait = json["wait"].truthy();
	r.forceSwitch = json["forceSwitch"].at(0).truthy();
	r.noCancel = json["noCancel"].truthy();
	const Json& active = json["active"].at(0);
	r.trapped = active["trapped"].truthy() || active["maybeTrapped"].truthy();
	r.canTerastallize = active["canTerastallize"].asString();
	for (const Json& m : active["moves"].items()) {
		MoveOption option;
		option.name = m["move"].asString();
		option.type = m["type"].asString();
		option.pp = m["pp"].asInt();
		option.maxpp = m["maxpp"].asInt();
		option.disabled = m["disabled"].truthy() || (option.maxpp > 0 && option.pp <= 0);
		r.moves.push_back(option);
	}
	for (const Json& p : json["side"]["pokemon"].items()) {
		PartyMon pm;
		// The battle log calls each Pokemon by its uuid (cobblemon-showdown puts it 2nd in "details"); the
		// request's "ident" uses the base species name instead ("Samurott" for Samurott-Hisui). Match the log.
		const std::string details = p["details"].asString();
		const std::vector<std::string> parts = Split(details, ',');
		pm.mon.name = parts.size() > 1 ? Trim(parts[1]) : NameOf(p["ident"].asString());
		ParseDetails(details, pm.mon);
		ParseCondition(p["condition"].asString(), pm.mon);
		pm.active = p["active"].truthy();
		r.party.push_back(pm);
	}
	if (r.forceSwitch) r.moves.clear();

	request = r;
	choiceSent = false;
	tera = false;
	OpenMenu(r.forceSwitch ? Menu::Party : Menu::Main);
}

// Turns one protocol line into messages/display changes. Unknown lines only go to the raw log.
// Protocol reference: https://github.com/smogon/pokemon-showdown/blob/master/sim/SIM-PROTOCOL.md
void BattleScreen::ParseLine(const std::string& line) {
	if (line.empty()) return;
	if (StartsWith(line, "|request|")) {
		rawLog.push_back(line.size() > 120 ? line.substr(0, 117) + "..." : line);
		SetRequest(Json::Parse(line.substr(9)));
		return;
	}
	rawLog.push_back(line);
	if (line[0] != '|') { Say(line); return; }

	// "|-damage|p2a: Kyurem|45/100|[from] item: Life Orb" -> args {-damage, p2a: Kyurem, 45/100}, kw {from: item: Life Orb}
	std::vector<std::string> args;
	std::map<std::string, std::string> kw;
	for (const std::string& part : Split(line.substr(1), '|')) {
		const size_t close = part.find(']');
		if (!part.empty() && part[0] == '[' && close != std::string::npos) {
			kw[part.substr(1, close - 1)] = close + 2 <= part.size() ? part.substr(close + 2) : "";
		}
		else {
			args.push_back(part);
		}
	}
	auto arg = [&](size_t i) { return i < args.size() ? args[i] : std::string(); };
	auto has = [&](const char* key) { return kw.count(key) > 0; };
	const std::string cmd = arg(0);
	const std::string ident = arg(1);
	const int side = SideOf(ident);
	const std::string who = Who(ident);
	const std::string Who_ = Capitalize(who);
	const std::string from = has("from") ? kw["from"] : "";
	const std::string of = has("of") ? Who(kw["of"]) : "";

	// ---- setup ----
	if (cmd == "player") {
		if (!arg(2).empty()) sides[side].name = arg(2);
	}
	else if (cmd == "teamsize") {
		sides[side].teamSize = std::atoi(arg(2).c_str());
	}
	else if (cmd == "start") {
		Say(OpponentName() + " wants to battle!");
	}
	else if (cmd == "turn") {
		const int n = std::atoi(arg(1).c_str());
		Silently([this, n] { turn = n; });
	}
	else if (cmd == "win") {
		const std::string name = arg(1);
		Say(name + " won the battle!", [this, name] { winner = name; });
	}
	else if (cmd == "tie") {
		Say("The battle ended in a tie!", [this] { tie = true; });
	}
	else if (cmd == "error") {
		std::string error = arg(1);
		for (const char* prefix : { "[Invalid choice] ", "[Unavailable choice] " }) {
			if (StartsWith(error, prefix)) error = error.substr(std::char_traits<char>::length(prefix));
		}
		Say("You can't do that: " + error, [this] { choiceSent = false; });
	}
	else if (cmd == "message" || cmd == "-message") {
		Say(arg(1));
	}

	// ---- Pokemon coming and going ----
	else if (cmd == "switch" || cmd == "drag" || cmd == "replace") {
		Mon mon;
		mon.name = NameOf(ident);
		ParseDetails(arg(2), mon);
		ParseCondition(arg(3), mon);
		auto apply = [this, side, mon] { sides[side].active = mon; sides[side].hasActive = true; };
		// A switch while the old Pokemon is still standing is a withdrawal (not after a faint, not on turn 0).
		const std::string old = parsedActive[side];
		const bool withdrew = !old.empty() && !parsedFainted[side] && cmd == "switch";
		parsedActive[side] = mon.name;
		parsedFainted[side] = false;
		if (cmd == "replace") Silently(apply);
		else if (cmd == "drag") Say(Who_ + " was dragged out!", apply);
		else if (side == mySide) {
			if (withdrew) Say(old + ", come back!");
			Say("Go! " + mon.name + "!", apply);
		}
		else {
			if (withdrew) Say(OpponentName() + " withdrew " + old + "!");
			Say(OpponentName() + " sent out " + mon.name + "!", apply);
		}
	}
	else if (cmd == "detailschange" || cmd == "-formechange") {
		const std::string species = Trim(Split(arg(2), ',')[0]);
		Silently([this, side, species] { sides[side].active.species = species; });
	}
	else if (cmd == "faint") {
		parsedFainted[side] = true;
		Say(Who_ + " fainted!", [this, side] {
			Mon& mon = sides[side].active;
			mon.hp = 0;
			mon.fainted = true;
			mon.status.clear();
			sides[side].fainted++;
		});
	}

	// ---- moves ----
	else if (cmd == "move") {
		Say(Who_ + " used " + arg(2) + "!");
	}
	else if (cmd == "cant") {
		const std::string reason = arg(2);
		if (reason == "par") Say(Who_ + " is paralyzed! It can't move!");
		else if (reason == "slp") Say(Who_ + " is fast asleep.");
		else if (reason == "frz") Say(Who_ + " is frozen solid!");
		else if (reason == "flinch") Say(Who_ + " flinched and couldn't move!");
		else if (reason == "recharge") Say(Who_ + " must recharge!");
		else if (EffectName(reason) == "Taunt") Say(Who_ + " can't use " + arg(3) + " after the taunt!");
		else Say(Who_ + " couldn't move!");
	}
	else if (cmd == "-supereffective") Say("It's super effective!");
	else if (cmd == "-resisted") Say("It's not very effective...");
	else if (cmd == "-crit") Say("A critical hit!");
	else if (cmd == "-immune") Say("It doesn't affect " + who + "...");
	else if (cmd == "-miss") Say(args.size() > 2 ? Capitalize(Who(arg(2))) + " avoided the attack!" : Who_ + "'s attack missed!");
	else if (cmd == "-fail") Say("But it failed!");
	else if (cmd == "-notarget") Say("But there was no target...");
	else if (cmd == "-nothing") Say("But nothing happened!");
	else if (cmd == "-hitcount") Say("The " + std::string(text.HasGlyph(0xE9) ? "Pok\xC3\xA9mon" : "Pokemon") + " was hit " + arg(2) + " times!");
	else if (cmd == "-transform") Say(Who_ + " transformed into " + Who(arg(2)) + "!");

	// ---- HP ----
	else if (cmd == "-damage" || cmd == "-heal" || cmd == "-sethp") {
		const std::string condition = arg(2);
		const std::string source = EffectName(from);
		auto apply = [this, side, condition] { ParseCondition(condition, sides[side].active); };
		std::string say;
		if (cmd == "-damage" && !from.empty()) {
			if (StartsWith(from, "item:")) say = of.empty() ? Who_ + " lost some of its HP!" : Who_ + " was hurt by " + of + "'s " + source + "!";
			else if (from == "psn" || from == "tox") say = Who_ + " was hurt by poison!";
			else if (from == "brn") say = Who_ + " was hurt by its burn!";
			else if (source == "Stealth Rock") say = "Pointed stones dug into " + who + "!";
			else if (source == "Spikes") say = Who_ + " was hurt by the spikes!";
			else if (from == "Recoil" || from == "recoil") say = Who_ + " was damaged by the recoil!";
			else if (from == "confusion") say = "It hurt itself in its confusion!";
			else if (source == "Sandstorm") say = Who_ + " is buffeted by the sandstorm!";
			else if (StartsWith(from, "ability:")) say = Who_ + " was hurt by " + (of.empty() ? "its " : of + "'s ") + source + "!";
			else say = Who_ + " was hurt by " + source + "!";
		}
		else if (cmd == "-heal") {
			if (StartsWith(from, "item:")) say = Who_ + " restored a little HP using its " + source + "!";
			else if (from == "drain") say = Capitalize(of.empty() ? who : of) + " had its energy drained!";
			else if (StartsWith(from, "ability:")) say = Who_ + " restored HP using its " + source + "!";
			else if (source == "Grassy Terrain") say = Who_ + "'s HP was restored by the grassy terrain.";
			else if (!from.empty()) say = Who_ + "'s HP was restored by " + source + ".";
			else say = Who_ + " had its HP restored.";
		}
		if (has("silent") || say.empty()) Silently(apply);
		else Say(say, apply);
	}

	// ---- stats and status ----
	else if (cmd == "-boost" || cmd == "-unboost") {
		if (!has("silent")) {
			const int amount = std::atoi(arg(3).c_str());
			const bool up = cmd == "-boost";
			const char* how = up ? (amount >= 3 ? "rose drastically!" : amount == 2 ? "rose sharply!" : amount == 1 ? "rose!" : "won't go any higher!")
			                     : (amount >= 3 ? "severely fell!" : amount == 2 ? "harshly fell!" : amount == 1 ? "fell!" : "won't go any lower!");
			Say(Who_ + "'s " + StatName(arg(2)) + " " + how);
		}
	}
	else if (cmd == "-clearallboost") Say("All stat changes were eliminated!");
	else if (cmd == "-clearboost") Say(Who_ + "'s stat changes were removed!");
	else if (cmd == "-status") {
		const std::string status = arg(2);
		const std::string name = NameOf(ident);
		auto apply = [this, side, status, name] { if (sides[side].active.name == name) sides[side].active.status = status; };
		std::string say = Who_ + " was afflicted with " + status + "!";
		if (status == "par") say = Who_ + " is paralyzed! It may be unable to move!";
		else if (status == "brn") say = Who_ + " was burned!";
		else if (status == "psn") say = Who_ + " was poisoned!";
		else if (status == "tox") say = Who_ + " was badly poisoned!";
		else if (status == "slp") say = Who_ + " fell asleep!";
		else if (status == "frz") say = Who_ + " was frozen solid!";
		Say(say, apply);
	}
	else if (cmd == "-curestatus") {
		const std::string status = arg(2);
		const std::string name = NameOf(ident);
		auto apply = [this, side, name] { if (sides[side].active.name == name) sides[side].active.status.clear(); };
		std::string say = Who_ + " was cured!";
		if (status == "par") say = Who_ + " was cured of paralysis!";
		else if (status == "brn") say = Who_ + " healed its burn!";
		else if (status == "psn" || status == "tox") say = Who_ + " was cured of its poisoning!";
		else if (status == "slp") say = Who_ + " woke up!";
		else if (status == "frz") say = Who_ + " thawed out!";
		Say(say, apply);
	}
	else if (cmd == "-terastallize") {
		const std::string type = arg(2);
		Say(Who_ + " has Terastallized into the " + type + "-type!", [this, side, type] { sides[side].active.teraType = type; });
	}

	// ---- abilities, items, volatile effects ----
	else if (cmd == "-ability") {
		const std::string ability = arg(2);
		if (ability == "Pressure") Say(Who_ + " is exerting its pressure!");
		else Say("(" + Who_ + "'s " + ability + ")");
	}
	else if (cmd == "-activate") {
		const std::string effect = EffectName(arg(2));
		if (effect == "Protosynthesis" || effect == "Quark Drive") {
			if (has("fromitem")) Say(Who_ + " used its Booster Energy to activate " + effect + "!");
			else Say(Who_ + "'s " + effect + " activated!");
		}
		else if (effect == "Protect") Say(Who_ + " protected itself!");
		else if (effect == "Substitute") Say("The substitute took damage for " + who + "!");
		else if (effect == "Destiny Bond") Say(Who_ + " took its attacker down with it!");
		else if (effect == "confusion") Say(Who_ + " is confused!");
		else if (!has("silent")) Say("(" + Who_ + "'s " + effect + ")");
	}
	else if (cmd == "-start") {
		const std::string effect = EffectName(arg(2));
		if (has("silent")) {}
		else if (StartsWith(effect, "protosynthesis") || StartsWith(effect, "quarkdrive")) {
			Say(Who_ + "'s " + StatName(effect.substr(effect.size() - 3)) + " was heightened!");
		}
		else if (effect == "Taunt") Say(Who_ + " fell for the taunt!");
		else if (effect == "Substitute") Say(Who_ + " put in a substitute!");
		else if (effect == "confusion") Say(Who_ + " became confused!");
		else if (effect == "Encore") Say(Who_ + " must do an encore!");
		else if (effect == "typechange") Say(Who_ + " transformed into the " + arg(3) + " type!");
		else Say(effect + " started on " + who + "!");
	}
	else if (cmd == "-end") {
		const std::string effect = EffectName(arg(2));
		if (has("silent")) {}
		else if (effect == "Protosynthesis" || effect == "Quark Drive") Say("The effects of " + who + "'s " + effect + " wore off!");
		else if (effect == "Taunt") Say(Who_ + " shook off the taunt!");
		else if (effect == "Substitute") Say(Who_ + "'s substitute faded!");
		else if (effect == "confusion") Say(Who_ + " snapped out of its confusion!");
		else Say(Who_ + "'s " + effect + " ended.");
	}
	else if (cmd == "-singleturn") {
		const std::string effect = EffectName(arg(2));
		if (effect == "Protect") Say(Who_ + " protected itself!");
		else if (effect == "Endure") Say(Who_ + " braced itself!");
	}
	else if (cmd == "-singlemove") {
		if (EffectName(arg(2)) == "Destiny Bond") Say(Who_ + " is hoping to take its attacker down with it!");
	}
	else if (cmd == "-enditem") {
		const std::string item = arg(2);
		if (has("eat")) Say(Who_ + " ate its " + item + "!");
		else if (from == "stealeat") Say(Capitalize(of) + " stole and ate " + who + "'s " + item + "!");
		else if (EffectName(from) == "Knock Off") Say(Capitalize(of) + " knocked off " + who + "'s " + item + "!");
		else if (item == "Booster Energy") {} // the -activate line says it
		else if (item == "Red Card") Say(Who_ + " held up its Red Card against " + of + "!");
		else if (item == "Focus Sash") Say(Who_ + " hung on using its Focus Sash!");
		else if (item == "Air Balloon") Say(Who_ + "'s Air Balloon popped!");
		else Say(Who_ + "'s " + item + " was used up.");
	}
	else if (cmd == "-item") {
		const std::string item = arg(2);
		if (EffectName(from) == "Trick" || EffectName(from) == "Switcheroo") Say(Who_ + " obtained one " + item + ".");
		else Say(Who_ + " has " + item + "!");
	}

	// ---- field ----
	else if (cmd == "-sidestart" || cmd == "-sideend") {
		const std::string effect = EffectName(arg(2));
		const std::string team = Team(side);
		if (cmd == "-sidestart") {
			if (effect == "Stealth Rock") Say("Pointed stones float in the air around " + team + "!");
			else if (effect == "Spikes") Say("Spikes were scattered on the ground all around " + team + "!");
			else if (effect == "Toxic Spikes") Say("Poison spikes were scattered on the ground all around " + team + "!");
			else if (effect == "Sticky Web") Say("A sticky web has been laid out on the ground around " + team + "!");
			else if (effect == "Reflect") Say("Reflect made " + team + " stronger against physical moves!");
			else if (effect == "Light Screen") Say("Light Screen made " + team + " stronger against special moves!");
			else if (effect == "Aurora Veil") Say("Aurora Veil made " + team + " stronger against physical and special moves!");
			else if (effect == "Tailwind") Say("The Tailwind blew from behind " + team + "!");
			else Say(effect + " started on " + team + "'s side!");
		}
		else {
			if (effect == "Stealth Rock") Say("The pointed stones disappeared from around " + team + "!");
			else if (effect == "Spikes") Say("The spikes disappeared from the ground around " + team + "!");
			else if (effect == "Toxic Spikes") Say("The poison spikes disappeared from the ground around " + team + "!");
			else if (effect == "Sticky Web") Say("The sticky web has disappeared from the ground around " + team + "!");
			else Say(Capitalize(team) + "'s " + effect + " wore off!");
		}
	}
	else if (cmd == "-fieldstart" || cmd == "-fieldend") {
		const std::string effect = EffectName(arg(1));
		if (cmd == "-fieldstart") {
			if (effect == "Grassy Terrain") Say("Grass grew to cover the battlefield!");
			else if (effect == "Electric Terrain") Say("An electric current ran across the battlefield!");
			else if (effect == "Psychic Terrain") Say("The battlefield got weird!");
			else if (effect == "Misty Terrain") Say("Mist swirled around the battlefield!");
			else if (effect == "Trick Room") Say(Capitalize(of.empty() ? "someone" : of) + " twisted the dimensions!");
			else Say(effect + " started!");
		}
		else {
			if (effect == "Grassy Terrain") Say("The grass disappeared from the battlefield.");
			else if (effect == "Electric Terrain") Say("The electricity disappeared from the battlefield.");
			else if (effect == "Psychic Terrain") Say("The weirdness disappeared from the battlefield!");
			else if (effect == "Misty Terrain") Say("The mist disappeared from the battlefield.");
			else if (effect == "Trick Room") Say("The twisted dimensions returned to normal!");
			else Say(effect + " ended.");
		}
	}
	else if (cmd == "-weather") {
		const std::string weather = arg(1);
		if (has("upkeep")) {}
		else if (weather == "RainDance") Say("It started to rain!");
		else if (weather == "SunnyDay") Say("The sunlight turned harsh!");
		else if (weather == "Sandstorm") Say("A sandstorm kicked up!");
		else if (weather == "Snow" || weather == "Snowscape") Say("It started to snow!");
		else if (weather == "none") Say("The weather returned to normal.");
		else Say(weather + " started!");
	}
	// Everything else (t:, gametype, gen, upkeep, pp_update, ...) has nothing to show.
}

// ---- menu -------------------------------------------------------------------------
BattleScreen::Mode BattleScreen::CurrentMode() const {
	if (!message.empty()) return Mode::Message;
	if (ended) return Mode::Result;
	if (choiceSent) return Mode::Waiting;
	if (request.valid && !request.wait) return Mode::Menu;
	return Mode::Idle;
}

int BattleScreen::Columns() const {
	if (CurrentMode() != Mode::Menu) return 1;
	return menu == Menu::Party ? 1 : 2;
}

std::vector<BattleScreen::Button> BattleScreen::Buttons() const {
	std::vector<Button> buttons;
	const SDL_Rect& a = MENU_AREA;
	auto grid = [&](int count, int rows, std::function<bool(int)> enabled) {
		const int w = (a.w - 10) / 2, h = (a.h - 10 * (rows - 1)) / rows;
		for (int i = 0; i < count; i++) {
			buttons.push_back({ { a.x + (i % 2) * (w + 10), a.y + (i / 2) * (h + 10), w, h }, enabled(i) });
		}
	};
	auto single = [&](bool enabled) {
		buttons.push_back({ { a.x + a.w / 2 - 110, a.y + a.h / 2 - 30, 220, 60 }, enabled });
	};

	switch (CurrentMode()) {
	case Mode::Menu:
		switch (menu) {
		case Menu::Main:
			grid(4, 2, [&](int i) { return i != 2 || !request.canTerastallize.empty(); });
			break;
		case Menu::Fight:
			grid(static_cast<int>(request.moves.size()), 2, [&](int i) { return !request.moves[i].disabled; });
			break;
		case Menu::Party: {
			const int rowH = a.h / 6;
			for (size_t i = 0; i < request.party.size(); i++) {
				const PartyMon& p = request.party[i];
				const bool enabled = !p.mon.fainted && !p.active && (request.forceSwitch || !request.trapped);
				buttons.push_back({ { a.x, a.y + static_cast<int>(i) * rowH, a.w, rowH - 3 }, enabled });
			}
			break;
		}
		case Menu::ConfirmRun:
			grid(2, 1, [](int) { return true; });
			for (Button& b : buttons) { b.rect.h = 64; b.rect.y = a.y + (a.h - 64) / 2; }
			break;
		}
		break;
	case Mode::Waiting:
		if (lastChoice != "forfeit" && !request.noCancel) single(true);
		break;
	case Mode::Result:
		single(true);
		break;
	default:
		break;
	}
	return buttons;
}

int BattleScreen::ButtonAt(int x, int y) const {
	const std::vector<Button> buttons = Buttons();
	for (size_t i = 0; i < buttons.size(); i++) {
		if (Inside(buttons[i].rect, x, y)) return static_cast<int>(i);
	}
	return -1;
}

void BattleScreen::OpenMenu(Menu newMenu, int newCursor) {
	menu = newMenu;
	cursor = newCursor;
}

void BattleScreen::Choose(const std::string& choice, const std::string& description) {
	sendChoice(choice);
	lastChoice = choice;
	choiceDescription = description;
	choiceSent = true;
	tera = false;
	cursor = 0;
}

void BattleScreen::Activate(int index) {
	switch (CurrentMode()) {
	case Mode::Menu:
		switch (menu) {
		case Menu::Main:
			if (index == 0) { tera = false; OpenMenu(Menu::Fight); }
			else if (index == 1) OpenMenu(Menu::Party);
			else if (index == 2) { tera = true; OpenMenu(Menu::Fight); }
			else OpenMenu(Menu::ConfirmRun, 1); // cursor on NO
			break;
		case Menu::Fight: {
			const MoveOption& move = request.moves[index];
			const std::string choice = "move " + std::to_string(index + 1) + (tera ? " terastallize" : "");
			const std::string what = tera ? ActiveName() + " will Terastallize and use " + move.name + "." : ActiveName() + " will use " + move.name + ".";
			Choose(choice, what);
			break;
		}
		case Menu::Party:
			Choose("switch " + std::to_string(index + 1), "You'll send out " + request.party[index].mon.name + ".");
			break;
		case Menu::ConfirmRun:
			if (index == 0) Choose("forfeit", "You forfeited the battle.");
			else OpenMenu(Menu::Main, 3);
			break;
		}
		break;
	case Mode::Waiting: // CANCEL
		sendChoice("undo");
		choiceSent = false;
		OpenMenu(request.forceSwitch ? Menu::Party : Menu::Main);
		break;
	case Mode::Result: // CONTINUE
		closed = true;
		break;
	default:
		break;
	}
}

void BattleScreen::Back() {
	switch (CurrentMode()) {
	case Mode::Menu:
		if (menu == Menu::Fight) OpenMenu(Menu::Main, tera ? 2 : 0);
		else if (menu == Menu::Party && !request.forceSwitch) OpenMenu(Menu::Main, 1);
		else if (menu == Menu::ConfirmRun) OpenMenu(Menu::Main, 3);
		tera = false;
		break;
	case Mode::Waiting:
		if (!Buttons().empty()) Activate(0);
		break;
	default:
		break;
	}
}

std::string BattleScreen::Prompt() const {
	switch (CurrentMode()) {
	case Mode::Menu:
		switch (menu) {
		case Menu::Main: return "What will " + ActiveName() + " do?";
		case Menu::Fight:
			return tera ? ActiveName() + " will Terastallize into the " + request.canTerastallize + "-type! Choose a move." : "Choose a move.";
		case Menu::Party: return request.forceSwitch ? "Choose a " + pokemonWord + " to send out." : "Choose a " + pokemonWord + " to switch in.";
		case Menu::ConfirmRun: return "Forfeit the battle? " + OpponentName() + " will win.";
		}
		break;
	case Mode::Waiting: return choiceDescription + "\nWaiting for " + OpponentName() + "...";
	case Mode::Result:
		if (tie) return "The battle ended in a tie.";
		if (winner.empty()) return "The battle is over.";
		return winner == sides[mySide].name ? "You won the battle!" : "You lost the battle...";
	case Mode::Idle: return "Waiting for " + OpponentName() + "...";
	default: break;
	}
	return "";
}

// ---- input ------------------------------------------------------------------------------
void BattleScreen::HandleEvent(const SDL_Event& event) {
	if (event.type == SDL_KEYDOWN) {
		const SDL_Scancode key = event.key.keysym.scancode;
		const bool repeat = event.key.repeat != 0;
		if (key == SDL_SCANCODE_TAB) {
			if (!repeat) { showLog = !showLog; logScroll = 0; }
			return;
		}
		if (showLog) {
			const int page = 10;
			if (key == SDL_SCANCODE_UP) logScroll++;
			else if (key == SDL_SCANCODE_DOWN) logScroll--;
			else if (key == SDL_SCANCODE_PAGEUP) logScroll += page;
			else if (key == SDL_SCANCODE_PAGEDOWN) logScroll -= page;
			else if (key == SDL_SCANCODE_HOME) logScroll = static_cast<int>(rawLog.size());
			else if (key == SDL_SCANCODE_END) logScroll = 0;
			else if (key == SDL_SCANCODE_ESCAPE && !repeat) showLog = false;
			logScroll = std::clamp(logScroll, 0, std::max(0, static_cast<int>(rawLog.size()) - 1));
			return;
		}

		const bool confirm = key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER || key == SDL_SCANCODE_Z || key == SDL_SCANCODE_SPACE;
		const bool back = key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_X || key == SDL_SCANCODE_BACKSPACE;
		if (CurrentMode() == Mode::Message) {
			if ((confirm || back) && !repeat) NextMessage();
			return;
		}

		const std::vector<Button> buttons = Buttons();
		const int count = static_cast<int>(buttons.size());
		if (count > 0) {
			const int columns = Columns();
			cursor = std::clamp(cursor, 0, count - 1);
			if (key == SDL_SCANCODE_LEFT && columns > 1 && cursor % columns > 0) cursor--;
			else if (key == SDL_SCANCODE_RIGHT && columns > 1 && cursor % columns < columns - 1 && cursor + 1 < count) cursor++;
			else if (key == SDL_SCANCODE_UP && cursor - columns >= 0) cursor -= columns;
			else if (key == SDL_SCANCODE_DOWN && cursor + columns < count) cursor += columns;
			else if (confirm && !repeat && buttons[cursor].enabled) Activate(cursor);
		}
		if (back && !repeat) Back();
	}
	else if (event.type == SDL_MOUSEMOTION) {
		if (!showLog) {
			const int i = ButtonAt(event.motion.x, event.motion.y);
			if (i >= 0) cursor = i;
		}
	}
	else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
		if (showLog || !Inside(WINDOW, event.button.x, event.button.y)) return;
		if (CurrentMode() == Mode::Message) {
			NextMessage();
			return;
		}
		const int i = ButtonAt(event.button.x, event.button.y);
		if (i >= 0 && Buttons()[i].enabled) {
			cursor = i;
			Activate(i);
		}
	}
	else if (event.type == SDL_MOUSEWHEEL && showLog) {
		logScroll = std::clamp(logScroll + event.wheel.y * 3, 0, std::max(0, static_cast<int>(rawLog.size()) - 1));
	}
}

// ---- drawing --------------------------------------------------------------------------

// The Pokemon's sprite, best first: shiny before not (it matters in play), animated before still, female
// ("-f") before the regular one when the file exists. nullptr if there's no sprite for it at all.
const AnimatedSprite* BattleScreen::SpriteFor(const Mon& mon, bool back) {
	const std::string id = SpriteID(mon.species);
	const std::string key = id + (back ? " back" : "") + (mon.shiny ? " shiny" : "") + (mon.gender == "F" ? " F" : "");
	if (const auto chosen = spriteChoice.find(key); chosen != spriteChoice.end()) return chosen->second;

	std::vector<std::string> candidates;
	for (const bool shiny : { true, false }) {
		if (shiny && !mon.shiny) continue;
		for (const char* set : { "gen5ani", "gen5" }) {
			const std::string folder = SPRITE_DIR + std::string(set) + (back ? "-back" : "") + (shiny ? "-shiny" : "");
			const std::string extension = set == std::string("gen5ani") ? ".gif" : ".png";
			if (mon.gender == "F") candidates.push_back(folder + "/" + id + "-f" + extension);
			candidates.push_back(folder + "/" + id + extension);
		}
	}
	const AnimatedSprite* found = nullptr;
	for (const std::string& path : candidates) {
		auto file = spriteFiles.find(path);
		if (file == spriteFiles.end()) file = spriteFiles.emplace(path, AnimatedSprite::Load(renderer, path)).first;
		if ((found = file->second.get())) break;
	}
	if (!found) std::cout << "No sprite for " << mon.species << ": expected " << candidates.back() << "\n";
	spriteChoice[key] = found;
	return found;
}

// Placeholder backdrop until there's a shared UI style: sky, ground, and a platform under each Pokemon.
void BattleScreen::DrawScene() {
	const int horizon = SCENE.y + 110;
	Fill(renderer, { SCENE.x, SCENE.y, SCENE.w, horizon - SCENE.y }, { 168, 208, 232, 255 });
	Fill(renderer, { SCENE.x, horizon, SCENE.w, SCENE.y + SCENE.h - horizon }, { 200, 224, 168, 255 });
	auto platform = [&](SDL_Point c, int rx, int ry) {
		for (int dy = -ry; dy <= ry; dy++) {
			const int half = static_cast<int>(rx * std::sqrt(1.0 - double(dy * dy) / (ry * ry)));
			const SDL_Color color = dy < -ry / 3 ? SDL_Color{ 168, 200, 128, 255 } : SDL_Color{ 144, 184, 104, 255 };
			SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
			SDL_RenderDrawLine(renderer, c.x - half, c.y + dy, c.x + half, c.y + dy);
		}
	};
	platform(OPP_PLATFORM, 130, 30);
	platform(MY_PLATFORM, 170, 34);

	// Sprites stay inside the scene: a big back sprite is cut off by the text box, as in the games.
	SDL_RenderSetClipRect(renderer, &SCENE);
	for (int side : { 1 - mySide, mySide }) {
		const Side& s = sides[side];
		if (!s.hasActive || s.active.fainted) continue;
		const bool back = side == mySide;
		const SDL_Point at = back ? MY_SPRITE : OPP_SPRITE;
		if (const AnimatedSprite* sprite = SpriteFor(s.active, back)) sprite->Draw(renderer, at.x, at.y, SPRITE_SCALE);
		else small.Draw(s.active.species, at.x - small.Width(s.active.species) / 2, at.y, GREY, SHADOW);
	}
	SDL_RenderSetClipRect(renderer, nullptr);
	Outline(renderer, SCENE, PANEL_BORDER);
}

void BattleScreen::DrawPanel(const SDL_Rect& rect, SDL_Color fill, SDL_Color border) {
	Fill(renderer, rect, fill);
	Outline(renderer, rect, border);
}

void BattleScreen::DrawHpBar(int x, int y, int w, int h, int hp, int maxhp) {
	const float fraction = maxhp > 0 ? std::clamp(hp / static_cast<float>(maxhp), 0.0f, 1.0f) : 0.0f;
	const SDL_Color color = fraction > 0.5f ? SDL_Color{ 72, 200, 96, 255 } : fraction > 0.2f ? SDL_Color{ 248, 192, 48, 255 } : SDL_Color{ 232, 72, 56, 255 };
	Fill(renderer, { x - 1, y - 1, w + 2, h + 2 }, { 24, 24, 32, 255 });
	Fill(renderer, { x, y, w, h }, { 72, 72, 88, 255 });
	int filled = static_cast<int>(w * fraction + 0.5f);
	if (hp > 0 && filled == 0) filled = 1;
	if (filled > 0) Fill(renderer, { x, y, filled, h }, color);
}

void BattleScreen::DrawBalls(int side, int x, int y) {
	const Side& s = sides[side];
	const int radius = 5;
	for (int i = 0; i < s.teamSize; i++) {
		const bool fainted = i >= s.teamSize - s.fainted;
		const int cx = x + radius + i * (2 * radius + 4);
		const SDL_Color top = fainted ? SDL_Color{ 96, 96, 104, 255 } : SDL_Color{ 224, 56, 48, 255 };
		const SDL_Color bottom = fainted ? SDL_Color{ 136, 136, 144, 255 } : SDL_Color{ 240, 240, 240, 255 };
		for (int dy = -radius; dy <= radius; dy++) {
			int half = 0;
			while ((half + 1) * (half + 1) + dy * dy <= radius * radius) half++;
			const SDL_Color c = dy == 0 ? SDL_Color{ 24, 24, 32, 255 } : dy < 0 ? top : bottom;
			SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
			SDL_RenderDrawLine(renderer, cx - half, y + radius + dy, cx + half, y + radius + dy);
		}
	}
}

void BattleScreen::DrawBadge(int x, int y, const std::string& label, SDL_Color color) {
	const int w = small.Width(label) + 8;
	Fill(renderer, { x, y, w, small.LineHeight() + 2 }, color);
	const bool light = color.r * 299 + color.g * 587 + color.b * 114 > 170 * 1000; // e.g. Steel, Normal, Electric
	if (light) small.Draw(label, x + 4, y + 1, DARK_TEXT);
	else small.Draw(label, x + 4, y + 1, WHITE, SHADOW);
}

void BattleScreen::DrawSideBox(int side, const SDL_Rect& box) {
	DrawPanel(box, PANEL_FILL, PANEL_BORDER);
	const Side& s = sides[side];
	const bool mine = side == mySide;
	if (!s.hasActive) {
		small.Draw(mine ? "You" : OpponentName(), box.x + 10, box.y + 8, GREY);
	}
	else {
		const Mon& mon = s.active;
		int x = box.x + 10;
		x += text.Draw(mon.name, x, box.y + 4, WHITE, SHADOW) + 6;
		if (mon.gender == "M" && !maleSymbol.empty()) x += small.Draw(maleSymbol, x, box.y + 8, { 104, 160, 248, 255 }) + 6;
		if (mon.gender == "F" && !femaleSymbol.empty()) x += small.Draw(femaleSymbol, x, box.y + 8, { 248, 112, 144, 255 }) + 6;
		if (mon.fainted) DrawBadge(x, box.y + 7, "FNT", { 96, 96, 96, 255 });
		else if (!mon.status.empty()) DrawBadge(x, box.y + 7, Upper(mon.status), StatusColor(mon.status));
		const std::string level = "Lv" + std::to_string(mon.level);
		small.Draw(level, box.x + box.w - 10 - small.Width(level), box.y + 8, WHITE, SHADOW);

		const int barY = box.y + 38;
		small.Draw("HP", box.x + 10, barY - 5, { 248, 200, 64, 255 }, SHADOW);
		DrawHpBar(box.x + 36, barY, box.w - 46, 8, mon.hp, mon.maxhp);
		const std::string hp = mine ? std::to_string(mon.hp) + "/" + std::to_string(mon.maxhp) : std::to_string(mon.hp) + "%";
		small.Draw(hp, box.x + box.w - 10 - small.Width(hp), barY + 11, WHITE, SHADOW);
		if (!mon.teraType.empty()) DrawBadge(box.x + 110, box.y + box.h - small.LineHeight() - 6, "TERA " + Upper(mon.teraType), TypeColor(mon.teraType));
	}
	DrawBalls(side, box.x + 10, box.y + box.h - 16);
}

void BattleScreen::DrawMessageBox() {
	DrawPanel(MSG_BOX, { 248, 248, 248, 245 }, { 96, 104, 136, 255 });
	Outline(renderer, { MSG_BOX.x + 3, MSG_BOX.y + 3, MSG_BOX.w - 6, MSG_BOX.h - 6 }, { 200, 120, 80, 255 });
	const Mode mode = CurrentMode();
	const std::string shown = mode == Mode::Message ? message : Prompt();
	int y = MSG_BOX.y + 10;
	for (const std::string& line : text.Wrap(shown, MSG_BOX.w - 40)) {
		text.Draw(line, MSG_BOX.x + 14, y, DARK_TEXT, { 200, 200, 208, 255 });
		y += text.LineHeight();
	}
	// Blinking "press to continue" arrow.
	if (mode == Mode::Message && (SDL_GetTicks() / 400) % 2 == 0) {
		const int ax = MSG_BOX.x + MSG_BOX.w - 24, ay = MSG_BOX.y + MSG_BOX.h - 20;
		SDL_SetRenderDrawColor(renderer, 200, 72, 56, 255);
		for (int i = 0; i < 6; i++) SDL_RenderDrawLine(renderer, ax + i, ay + i, ax + 11 - i, ay + i);
	}
}

void BattleScreen::DrawButtons() {
	const Mode mode = CurrentMode();
	const std::vector<Button> buttons = Buttons();
	for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
		const Button& b = buttons[i];
		const SDL_Rect& r = b.rect;
		const bool selected = i == cursor;
		SDL_Color fill = b.enabled ? BUTTON_FILL : BUTTON_DISABLED;
		const SDL_Color label = b.enabled ? WHITE : GREY;

		if (mode == Mode::Menu && menu == Menu::Fight) {
			const MoveOption& move = request.moves[i];
			if (b.enabled) fill = Darken(TypeColor(move.type), 0.55f);
			DrawPanel(r, fill, PANEL_BORDER);
			text.Draw(move.name, r.x + 12, r.y + 10, label, SHADOW);
			if (!move.type.empty()) DrawBadge(r.x + 12, r.y + r.h - small.LineHeight() - 12, Upper(move.type), b.enabled ? TypeColor(move.type) : SDL_Color{ 80, 80, 88, 255 });
			const std::string pp = "PP " + std::to_string(move.pp) + "/" + std::to_string(move.maxpp);
			const SDL_Color ppColor = move.pp == 0 ? SDL_Color{ 232, 72, 56, 255 } : move.pp * 4 <= move.maxpp ? SDL_Color{ 248, 192, 48, 255 } : label;
			small.Draw(pp, r.x + r.w - 12 - small.Width(pp), r.y + r.h - small.LineHeight() - 11, ppColor, SHADOW);
		}
		else if (mode == Mode::Menu && menu == Menu::Party) {
			const PartyMon& p = request.party[i];
			DrawPanel(r, fill, PANEL_BORDER);
			const int ty = r.y + (r.h - small.LineHeight()) / 2;
			small.Draw(p.mon.name, r.x + 10, ty, label, SHADOW);
			small.Draw("Lv" + std::to_string(p.mon.level), r.x + 190, ty, label, SHADOW);
			DrawHpBar(r.x + 250, r.y + r.h / 2 - 3, 120, 6, p.mon.hp, p.mon.maxhp);
			small.Draw(std::to_string(p.mon.hp) + "/" + std::to_string(p.mon.maxhp), r.x + 380, ty, label, SHADOW);
			if (p.mon.fainted) DrawBadge(r.x + r.w - 70, ty - 1, "FNT", { 96, 96, 96, 255 });
			else if (p.active) DrawBadge(r.x + r.w - 70, ty - 1, "OUT", { 64, 128, 200, 255 });
			else if (!p.mon.status.empty()) DrawBadge(r.x + r.w - 70, ty - 1, Upper(p.mon.status), StatusColor(p.mon.status));
		}
		else {
			std::string caption;
			if (mode == Mode::Menu && menu == Menu::Main) {
				const char* labels[] = { "FIGHT", "", "TERA", "RUN" };
				caption = i == 1 ? pokemonWord : labels[i];
				if (i == 2 && !request.canTerastallize.empty()) {
					fill = Darken(TypeColor(request.canTerastallize), 0.55f);
					caption = "TERA " + Upper(request.canTerastallize);
				}
			}
			else if (mode == Mode::Menu && menu == Menu::ConfirmRun) caption = i == 0 ? "YES" : "NO";
			else if (mode == Mode::Waiting) caption = "CANCEL";
			else if (mode == Mode::Result) caption = "CONTINUE";
			DrawPanel(r, fill, PANEL_BORDER);
			text.Draw(caption, r.x + (r.w - text.Width(caption)) / 2, r.y + (r.h - text.LineHeight()) / 2, label, SHADOW);
		}
		if (selected) Outline(renderer, r, CURSOR, 3);
	}
}

void BattleScreen::DrawLog() {
	const SDL_Rect area{ WIN_X + PAD, WIN_Y + 40, WIN_W - 2 * PAD, WIN_H - 52 };
	DrawPanel(area, { 8, 10, 16, 235 }, PANEL_BORDER);
	const int lineH = small.LineHeight() + 2;
	const int visible = (area.h - 36) / lineH;
	const int total = static_cast<int>(rawLog.size());
	const int last = std::max(0, total - logScroll);
	const int first = std::max(0, last - visible);
	const int maxWidth = area.w - 16;
	int y = area.y + 6;
	for (int i = first; i < last; i++) {
		std::string line = rawLog[i];
		std::replace(line.begin(), line.end(), '[', '(');
		std::replace(line.begin(), line.end(), ']', ')');
		if (small.Width(line) > maxWidth) {
			while (!line.empty() && small.Width(line + "...") > maxWidth) line.pop_back();
			line += "...";
		}
		small.Draw(line, area.x + 8, y, { 190, 210, 190, 255 });
		y += lineH;
	}
	const std::string hint = "Raw protocol (" + std::to_string(first + 1) + "-" + std::to_string(last) + " of " + std::to_string(total) +
	                         ")   Up/Down/Wheel: scroll   Tab: back";
	small.Draw(hint, area.x + 8, area.y + area.h - lineH - 4, CURSOR, SHADOW);
}

void BattleScreen::Render() {
	// The game clears the screen with the current draw colour, so put back whatever was set before.
	Uint8 r, g, b, a;
	SDL_BlendMode blendMode;
	SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
	SDL_GetRenderDrawBlendMode(renderer, &blendMode);

	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	Fill(renderer, WINDOW, WINDOW_FILL);
	Outline(renderer, WINDOW, WINDOW_BORDER, 2);

	// (No square brackets in UI text: this font draws '[' and ']' as the GBA "PK"/"MN" symbols.)
	small.Draw("BATTLE vs " + Upper(OpponentName()), WIN_X + PAD, WIN_Y + 8, WHITE, SHADOW);
	std::string right = showLog ? "Tab: Battle" : "Tab: Log";
	if (turn > 0) right = "Turn " + std::to_string(turn) + "    " + right;
	small.Draw(right, WIN_X + WIN_W - PAD - small.Width(right), WIN_Y + 8, GREY, SHADOW);

	if (showLog) {
		DrawLog();
	}
	else {
		DrawScene();
		DrawSideBox(1 - mySide, OPP_BOX);
		DrawSideBox(mySide, MY_BOX);
		DrawMessageBox();
		DrawButtons();
	}

	SDL_SetRenderDrawColor(renderer, r, g, b, a);
	SDL_SetRenderDrawBlendMode(renderer, blendMode);
}
