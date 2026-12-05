#pragma once

#include "SDL.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../Shared/Json.h"
#include "AnimatedSprite.h"
#include "TextRenderer.h"

// The battle window. It's fed this player's battle messages from the server (Pokemon Showdown protocol
// lines), turns them into game-style messages shown one at a time while keeping the HP boxes in step,
// and offers a FIGHT / POKeMON / TERA / RUN menu whenever Showdown asks this player for a choice.
//
// Keyboard: arrows to move, Enter/Z/Space to confirm or advance text, Esc/X/Backspace to go back,
// Tab for the raw protocol log. The mouse can hover and click everything; clicking advances text.
class BattleScreen {
public:
	// Called with what the player picked: "move 2", "move 1 terastallize", "switch 3", "undo", "forfeit".
	using SendChoice = std::function<void(const std::string& choice)>;

	// mySide: 1 if this player is "p1" in the protocol, 2 if "p2".
	BattleScreen(SDL_Renderer* renderer, int battleID, int mySide, SendChoice sendChoice);

	int ID() const { return battleID; }
	void ReceiveProtocol(const std::string& lines); // a Server_BattleMessage
	void BattleEnded();                             // Server_BattleEnded
	void HandleEvent(const SDL_Event& event);
	void Render();
	bool Closed() const { return closed; }           // the player dismissed the result

private:
	struct Mon {
		std::string name;    // as shown in the log (nickname, or species)
		std::string species;
		std::string gender;  // "M", "F" or ""
		std::string status;  // "par", "brn", "psn", "tox", "slp", "frz" or ""
		std::string teraType;
		bool shiny = false;
		int level = 100;
		int hp = 0, maxhp = 0; // the opponent's are percentages (maxhp 100)
		bool fainted = false;
	};
	struct Side {
		std::string name;
		int teamSize = 6;
		int fainted = 0;
		bool hasActive = false;
		Mon active;
	};
	struct MoveOption {
		std::string name, type;
		int pp = 0, maxpp = 0;
		bool disabled = false;
	};
	struct PartyMon {
		Mon mon;
		bool active = false;
	};
	struct Request {
		bool valid = false, wait = false, forceSwitch = false, trapped = false, noCancel = false;
		std::string canTerastallize; // the Tera type, if Terastallizing is allowed this turn
		std::vector<MoveOption> moves;
		std::vector<PartyMon> party;
	};
	// A message to show, plus the display changes that happen when it's shown. Empty text = silent change.
	struct Event {
		std::string text;
		std::function<void()> apply;
	};
	enum class Mode { Message, Menu, Waiting, Result, Idle };
	enum class Menu { Main, Fight, Party, ConfirmRun };
	struct Button {
		SDL_Rect rect;
		bool enabled;
	};

	// Protocol -> events
	void ParseLine(const std::string& line);
	void SetRequest(const Json& json);
	void Say(const std::string& text, std::function<void()> apply = nullptr);
	void Silently(std::function<void()> apply);
	void NextMessage();

	int SideOf(const std::string& ident) const;              // "p2a: Kyurem" -> 1 (0-based)
	static std::string NameOf(const std::string& ident);     // "p2a: Kyurem" -> "Kyurem"
	std::string Who(const std::string& ident) const;         // "Dragonite" or "the opposing Kyurem"
	std::string Team(int side) const;                        // "your team" or "the opposing team"
	std::string OpponentName() const;
	std::string ActiveName() const;
	static void ParseDetails(const std::string& details, Mon& mon);
	static void ParseCondition(const std::string& condition, Mon& mon);

	// Menu
	Mode CurrentMode() const;
	std::vector<Button> Buttons() const;
	int Columns() const;
	int ButtonAt(int x, int y) const;
	void OpenMenu(Menu newMenu, int newCursor = 0);
	void Activate(int index);
	void Back();
	void Choose(const std::string& choice, const std::string& description);
	std::string Prompt() const;

	// Drawing
	const AnimatedSprite* SpriteFor(const Mon& mon, bool back);
	void DrawScene();
	void DrawPanel(const SDL_Rect& rect, SDL_Color fill, SDL_Color border);
	void DrawSideBox(int side, const SDL_Rect& box);
	void DrawHpBar(int x, int y, int w, int h, int hp, int maxhp);
	void DrawBalls(int side, int x, int y);
	void DrawBadge(int x, int y, const std::string& label, SDL_Color color);
	void DrawMessageBox();
	void DrawButtons();
	void DrawLog();

	SDL_Renderer* renderer;
	TextRenderer text;  // main font
	TextRenderer small; // labels
	int battleID;
	int mySide; // 0 = p1, 1 = p2
	SendChoice sendChoice;
	std::string pokemonWord; // "POKéMON" if the font has é, else "POKEMON"
	std::string maleSymbol, femaleSymbol;

	Side sides[2]; // what's on screen (changes as messages are shown)
	// The active Pokemon as of the latest line *parsed* (sides[] lags behind until queued messages are shown).
	std::string parsedActive[2];
	bool parsedFainted[2] = { false, false };
	Request request;
	std::deque<Event> events;
	std::string message; // the message on screen; empty = none
	int turn = 0;

	Menu menu = Menu::Main;
	int cursor = 0;
	bool tera = false;           // TERA picked: the next move Terastallizes
	bool choiceSent = false;     // waiting for the opponent / the turn to play out
	std::string lastChoice;
	std::string choiceDescription;

	bool ended = false, closed = false, tie = false;
	std::string winner;

	// Loaded sprite files by path (nullptr: missing), and which one each Pokemon look resolved to.
	std::map<std::string, std::unique_ptr<AnimatedSprite>> spriteFiles;
	std::map<std::string, const AnimatedSprite*> spriteChoice;

	std::vector<std::string> rawLog;
	bool showLog = false;
	int logScroll = 0; // lines scrolled up from the bottom
};
