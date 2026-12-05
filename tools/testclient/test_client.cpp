// Headless game client for testing the server's checks (docs/SERVER_CHECKS.md) over the real network protocol.
// Each scenario prints one line per check:  CHECK <name> PASS|FAIL <details>
// Run everything with tools/run-server-checks.ps1. Only ever point this at a local test server.
//
// usage: test_client <scenario> [args]
//   idle <seconds>                 helper: registers and stays connected
//   bot <seconds> <delay>          helper: accepts battles and answers every request after <delay> seconds
//   malformed | oversize | flood | movement      self-contained checks
//   battlespam                     needs another player connected (an idle helper)
//   undo                           needs a slow bot connected last
//   leave                          needs an idle helper connected last that quits mid-battle
#include "NetCommon.h"

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using Message = olc::net::message<GameMsg>;

class Connection : public olc::net::client_interface<GameMsg> {};

void Report(const std::string& check, bool pass, const std::string& details) {
	std::cout << "CHECK " << check << (pass ? " PASS " : " FAIL ") << details << std::endl;
}

std::vector<std::string> Lines(const std::string& text) {
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size()) {
		const size_t end = text.find('\n', start);
		lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if (end == std::string::npos) break;
		start = end + 1;
	}
	return lines;
}

// One connection to the server, plus everything it has heard back.
class Session {
public:
	uint32_t me = 0;
	std::set<uint32_t> others;
	int assignedIDs = 0;
	int corrections = 0;
	sPlayerDescription lastCorrection{};      // where the last Server_CorrectPosition put us
	std::vector<sPlayerDescription> updates;  // Game_UpdatePlayer received
	std::vector<std::string> rejections;      // Server_BattleRejected reasons
	int battlesStarted = 0;
	int32_t battleID = 0;
	std::string mySlot;                       // "p1a" or "p2a"
	bool battleEnded = false;
	std::vector<std::string> battleLines;     // every Showdown line received
	std::function<void(const std::string&)> onBattleLine;

	// Connects and registers. False if the server didn't assign an ID within 5 s.
	bool Open() {
		if (!net.Connect("127.0.0.1", 60000)) return false;
		return WaitUntil(5.0, [&] { return me != 0; });
	}

	bool Connected() { return net.IsConnected(); }
	void Send(const Message& msg) { net.Send(msg); }

	void Step(uint8_t direction) {
		Message m;
		m.header.id = GameMsg::Client_Step;
		m << direction;
		Send(m);
	}
	void Choose(const std::string& choice) {
		Message m;
		m.header.id = GameMsg::Client_MakeMove;
		PushString(m, choice);
		Send(m);
	}
	void Challenge(uint32_t opponent) {
		Message m;
		m.header.id = GameMsg::Client_BeginBattle;
		m << opponent;
		Send(m);
	}

	// Processes incoming messages until `done` is true or `seconds` pass. Returns done().
	bool WaitUntil(double seconds, const std::function<bool()>& done) {
		const auto deadline = Clock::now() + std::chrono::duration<double>(seconds);
		while (true) {
			Pump();
			if (done()) return true;
			if (Clock::now() >= deadline) return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	}
	void Wait(double seconds) { WaitUntil(seconds, [] { return false; }); }
	bool WaitForDisconnect(double seconds) { return WaitUntil(seconds, [&] { return !Connected(); }); }

private:
	Connection net;

	void Pump() {
		while (!net.Incoming().empty()) {
			Message msg = net.Incoming().pop_front().msg;
			switch (msg.header.id) {
			case GameMsg::Client_Accepted: {
				Message reg;
				reg.header.id = GameMsg::Client_RegisterWithServer;
				Send(reg);
				break;
			}
			case GameMsg::Client_AssignID: msg >> me; assignedIDs++; break;
			case GameMsg::Game_AddPlayer: { sPlayerDescription d; msg >> d; if (d.nUniqueID != me) others.insert(d.nUniqueID); break; }
			case GameMsg::Game_RemovePlayer: { uint32_t id = 0; msg >> id; others.erase(id); break; }
			case GameMsg::Game_UpdatePlayer: { sPlayerDescription d; msg >> d; updates.push_back(d); break; }
			case GameMsg::Server_CorrectPosition: msg >> lastCorrection; corrections++; break;
			case GameMsg::Server_BattleRejected: rejections.push_back(PopString(msg)); break;
			case GameMsg::Server_InitializedBattle: {
				sBattleInfo info;
				msg >> info;
				battleID = info.battleID;
				mySlot = info.side == 1 ? "p1a" : "p2a";
				battleEnded = false;
				battlesStarted++;
				break;
			}
			case GameMsg::Server_BattleMessage: {
				const std::string text = PopString(msg);
				for (const std::string& line : Lines(text)) {
					battleLines.push_back(line);
					if (onBattleLine) onBattleLine(line);
				}
				break;
			}
			case GameMsg::Server_BattleEnded: battleEnded = true; break;
			default: break;
			}
		}
	}
};

// ---- helpers ----------------------------------------------------------------------

void Idle(double seconds) {
	Session s;
	if (!s.Open()) return;
	s.Wait(seconds);
}

// Accepts any battle and answers each request after `delay` seconds: move 1, then on errors the other moves,
// then switches (a forced switch only gets switches).
void Bot(double seconds, double delay) {
	Session s;
	std::vector<std::string> options;
	size_t next = 0;
	auto answerAt = Clock::time_point::max();
	s.onBattleLine = [&](const std::string& line) {
		if (line.rfind("|request|", 0) == 0) {
			options.clear();
			next = 0;
			answerAt = Clock::time_point::max();
			if (line.find("\"wait\":true") != std::string::npos) return;
			if (line.find("\"forceSwitch\"") == std::string::npos) {
				for (int i = 1; i <= 4; i++) options.push_back("move " + std::to_string(i));
			}
			for (int i = 2; i <= 6; i++) options.push_back("switch " + std::to_string(i));
			answerAt = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(delay));
		}
		else if (line.rfind("|error|", 0) == 0) {
			answerAt = Clock::now(); // try the next option
		}
	};
	if (!s.Open()) return;
	const auto end = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
	while (Clock::now() < end && s.Connected()) {
		s.WaitUntil(0.05, [] { return false; });
		if (Clock::now() >= answerAt && next < options.size()) {
			answerAt = Clock::time_point::max();
			s.Choose(options[next++]);
		}
	}
}

// ---- checks ----------------------------------------------------------------------

// Each malformed message must get its sender disconnected (and must not crash the server).
void Malformed() {
	struct Case { const char* name; std::function<Message()> build; };
	const std::vector<Case> cases = {
		{ "battle-request-empty", [] { Message m; m.header.id = GameMsg::Client_BeginBattle; return m; } },
		{ "choice-2-bytes", [] { Message m; m.header.id = GameMsg::Client_MakeMove; m << uint16_t(7); return m; } },
		{ "choice-length-lies", [] { Message m; m.header.id = GameMsg::Client_MakeMove; m << uint8_t('x'); m << uint32_t(100000); return m; } },
		{ "step-4-bytes", [] { Message m; m.header.id = GameMsg::Client_Step; m << uint32_t(1); return m; } },
		{ "server-only-message", [] { Message m; m.header.id = GameMsg::Server_BattleEnded; m << int32_t(1); return m; } },
		{ "unknown-message-id", [] { Message m; m.header.id = GameMsg(9999); return m; } },
		{ "register-with-body", [] { Message m; m.header.id = GameMsg::Client_RegisterWithServer; m << uint32_t(5); return m; } },
		{ "client-sent-position", [] { Message m; m.header.id = GameMsg::Game_UpdatePlayer; m << sPlayerDescription{ 1, 50, 50 }; return m; } },
	};
	for (const Case& c : cases) {
		Session s;
		if (!s.Open()) { Report(std::string("malformed-") + c.name, false, "couldn't connect"); continue; }
		s.Send(c.build());
		const bool dropped = s.WaitForDisconnect(2.0);
		Report(std::string("malformed-") + c.name, dropped, dropped ? "sender disconnected" : "sender still connected after 2 s");
	}
}

// Bodies over 1 KiB are refused before allocation; exactly 1 KiB is accepted.
void Oversize() {
	{
		Session s;
		Message m;
		m.header.id = GameMsg::Client_Step;
		m.header.size = 0xF0000000u; // claims 3.75 GB, sends nothing
		if (s.Open()) { s.Send(m); }
		const bool dropped = s.WaitForDisconnect(2.0);
		Report("oversize-3.75GB-claim", dropped, dropped ? "disconnected before allocating" : "still connected");
	}
	{
		Session s;
		Message m;
		m.header.id = GameMsg::Client_Step;
		m.header.size = 1025;
		if (s.Open()) { s.Send(m); }
		const bool dropped = s.WaitForDisconnect(2.0);
		Report("oversize-1025-bytes", dropped, dropped ? "disconnected" : "still connected");
	}
	{
		Session s;
		Message m;
		m.header.id = GameMsg::Client_MakeMove; // a well-formed 1024-byte string (not a valid choice, so ignored)
		for (int i = 0; i < 1020; i++) m << uint8_t('x');
		m << uint32_t(1020);
		if (s.Open()) { s.Send(m); }
		const bool dropped = s.WaitForDisconnect(1.5);
		Report("size-1024-bytes-accepted", !dropped && s.me != 0, dropped ? "disconnected" : "still connected");
	}
}

// A message flood gets the sender disconnected.
void Flood() {
	Session s;
	if (!s.Open()) { Report("flood-200-messages", false, "couldn't connect"); return; }
	for (int i = 0; i < 200; i++) s.Step(uint8_t(StepDirection::South));
	const bool dropped = s.WaitForDisconnect(3.0);
	Report("flood-200-messages", dropped, dropped ? "disconnected" : "still connected after 3 s");
}

void Movement() {
	{ // A burst of 10 steps: the first 3 (burst allowance) go through, the other 7 are corrected.
		Session s;
		if (s.Open()) {
			for (int i = 0; i < 10; i++) s.Step(uint8_t(StepDirection::East));
			s.WaitUntil(2.0, [&] { return s.corrections >= 7; });
			s.Wait(0.3);
		}
		Report("speed-limit-burst", s.corrections == 7 && s.Connected(), std::to_string(s.corrections) + " of 10 steps corrected (expected 7)");
	}
	{ // Steps at walking speed are all accepted.
		Session s;
		if (s.Open()) {
			for (int i = 0; i < 10; i++) {
				s.Step(uint8_t(StepDirection::South));
				s.Wait(0.3);
			}
			s.Wait(0.3);
		}
		Report("walking-speed-accepted", s.corrections == 0 && s.Connected(), std::to_string(s.corrections) + " of 10 steps corrected (expected 0)");
	}
	{ // The map refuses steps onto blocked tiles and off its edge. The suite's server runs test-map.tmj:
	  // grass with water down the west column, spawn at (1,1).
		Session s;
		auto at = [&] { return std::to_string(s.lastCorrection.xPos) + "," + std::to_string(s.lastCorrection.yPos); };
		bool intoWater = false, offEdge = false;
		std::string intoWaterDetails = "couldn't connect", offEdgeDetails = "couldn't connect";
		if (s.Open()) {
			s.Step(uint8_t(StepDirection::West)); // (0,1) is water
			s.WaitUntil(1.0, [&] { return s.corrections >= 1; });
			intoWater = s.corrections == 1 && s.lastCorrection.xPos == 1 && s.lastCorrection.yPos == 1;
			intoWaterDetails = std::to_string(s.corrections) + " corrections, sent back to " + at() + " (expected 1, to 1,1)";

			s.Step(uint8_t(StepDirection::North)); // (1,0): allowed
			s.Step(uint8_t(StepDirection::North)); // (1,-1): off the map
			s.WaitUntil(1.0, [&] { return s.corrections >= 2; });
			s.Wait(0.3);
			offEdge = s.corrections == 2 && s.lastCorrection.xPos == 1 && s.lastCorrection.yPos == 0;
			offEdgeDetails = std::to_string(s.corrections - 1) + " corrections, sent back to " + at() + " (expected 1, to 1,0)";
		}
		Report("blocked-tile-corrected", intoWater && s.Connected(), intoWaterDetails);
		Report("map-edge-corrected", offEdge && s.Connected(), offEdgeDetails);
	}
	{ // A message without a body right after one with a body (olc used to hand it the previous message's body,
	  // which then failed the layout check).
		Session s;
		if (s.Open()) {
			s.Step(uint8_t(StepDirection::South));
			Message encounter;
			encounter.header.id = GameMsg::Client_BeginEncounter;
			s.Send(encounter);
			s.Wait(1.0);
		}
		Report("empty-message-after-body", s.me != 0 && s.Connected(), s.Connected() ? "still connected" : "disconnected");
	}
	{ // A direction that doesn't exist is corrected; registering again is ignored.
		Session s;
		if (s.Open()) {
			s.Step(9);
			s.WaitUntil(1.0, [&] { return s.corrections > 0; });
			Message reg;
			reg.header.id = GameMsg::Client_RegisterWithServer;
			s.Send(reg);
			s.Wait(1.0);
		}
		Report("invalid-direction-corrected", s.corrections == 1, std::to_string(s.corrections) + " corrections (expected 1)");
		Report("register-only-once", s.assignedIDs == 1 && s.Connected(), std::to_string(s.assignedIDs) + " IDs assigned (expected 1)");
	}
}

// Forfeit and re-challenge every 200 ms for 6 s: at most one battle start per 2 s gets through.
void BattleSpam() {
	Session s;
	if (!s.Open() || !s.WaitUntil(2.0, [&] { return !s.others.empty(); })) {
		Report("battle-start-cooldown", false, "no opponent connected");
		return;
	}
	const uint32_t target = *s.others.begin();
	const auto end = Clock::now() + std::chrono::seconds(6);
	while (Clock::now() < end) {
		s.Choose("forfeit");
		s.Challenge(target);
		s.Wait(0.2);
	}
	s.Choose("forfeit");
	s.Wait(0.5);
	const bool pass = s.battlesStarted >= 2 && s.battlesStarted <= 4 && s.rejections.size() >= 20 && s.Connected();
	Report("battle-start-cooldown", pass, std::to_string(s.battlesStarted) + " battles started (expected 2-4), " +
	       std::to_string(s.rejections.size()) + " refused (expected >= 20)");
}

// Each turn: pick move 1, undo, pick move 2. The move used must be move 2 every time.
void Undo() {
	Session s;
	std::string move1, move2;    // this turn's move names, from the request
	bool forced = false;
	auto undoAt = Clock::time_point::max(), rechooseAt = Clock::time_point::max();
	int observed = 0, wrong = 0;
	std::string details;
	s.onBattleLine = [&](const std::string& line) {
		if (line.rfind("|request|", 0) == 0) {
			if (line.find("\"wait\":true") != std::string::npos) return;
			forced = line.find("\"forceSwitch\"") != std::string::npos;
			if (forced) {
				for (int i = 2; i <= 6; i++) s.Choose("switch " + std::to_string(i)); // the first valid one is taken
				return;
			}
			// The first two "move":"..." entries are the active Pokemon's moves 1 and 2.
			auto nth = [&](size_t from, std::string& out) {
				const size_t at = line.find("\"move\":\"", from);
				if (at == std::string::npos) return std::string::npos;
				const size_t begin = at + 8, end = line.find('"', begin);
				out = line.substr(begin, end - begin);
				return end;
			};
			nth(nth(0, move1), move2);
			s.Choose("move 1");
			undoAt = Clock::now() + std::chrono::seconds(1);
			rechooseAt = Clock::now() + std::chrono::seconds(2);
		}
		else if (line.rfind("|move|" + s.mySlot + ":", 0) == 0) {
			const size_t nameStart = line.find('|', 6) + 1;
			const std::string used = line.substr(nameStart, line.find('|', nameStart) - nameStart);
			observed++;
			if (used != move2) { wrong++; details += " used " + used + " (expected " + move2 + ");"; }
		}
		else if (line.rfind("|error|", 0) == 0 && !forced) {
			s.Choose("move 1"); // move 2 not allowed this turn (e.g. disabled): just keep the battle going
		}
	};
	if (!s.Open() || !s.WaitUntil(2.0, [&] { return !s.others.empty(); })) {
		Report("undo-then-rechoose", false, "no opponent connected");
		return;
	}
	s.Challenge(*s.others.rbegin()); // the newest player: the slow bot
	const auto end = Clock::now() + std::chrono::seconds(45);
	while (Clock::now() < end && observed < 3 && !s.battleEnded && s.Connected()) {
		s.WaitUntil(0.05, [] { return false; });
		if (Clock::now() >= undoAt) { undoAt = Clock::time_point::max(); s.Choose("undo"); }
		if (Clock::now() >= rechooseAt) { rechooseAt = Clock::time_point::max(); s.Choose("move 2"); }
	}
	s.Choose("forfeit");
	s.Wait(0.5);
	Report("undo-then-rechoose", observed > 0 && wrong == 0,
	       std::to_string(observed) + " turns observed, " + std::to_string(wrong) + " used the undone move;" + details);
}

// Challenge the newest player (an idle helper that quits mid-battle): we must win by forfeit without acting.
void Leave() {
	Session s;
	if (!s.Open() || !s.WaitUntil(2.0, [&] { return !s.others.empty(); })) {
		Report("opponent-leaves-forfeits", false, "no opponent connected");
		return;
	}
	s.Challenge(*s.others.rbegin());
	s.WaitUntil(3.0, [&] { return s.battleID != 0; });
	s.WaitUntil(10.0, [&] { return s.battleEnded; });
	const std::string myName = "Player " + std::to_string(s.me);
	bool won = false;
	for (const std::string& line : s.battleLines) won = won || line == "|win|" + myName;
	Report("opponent-leaves-forfeits", s.battleID != 0 && s.battleEnded && won,
	       s.battleID == 0 ? "battle never started" : !s.battleEnded ? "battle didn't end within 10 s" : won ? "won by forfeit" : "battle ended without our win");
}

} // namespace

int main(int argc, char** argv) {
	const std::string scenario = argc > 1 ? argv[1] : "";
	const double arg1 = argc > 2 ? std::atof(argv[2]) : 0;
	const double arg2 = argc > 3 ? std::atof(argv[3]) : 0;
	if (scenario == "idle") Idle(arg1);
	else if (scenario == "bot") Bot(arg1, arg2);
	else if (scenario == "malformed") Malformed();
	else if (scenario == "oversize") Oversize();
	else if (scenario == "flood") Flood();
	else if (scenario == "movement") Movement();
	else if (scenario == "battlespam") BattleSpam();
	else if (scenario == "undo") Undo();
	else if (scenario == "leave") Leave();
	else {
		std::cerr << "unknown scenario '" << scenario << "' (see the comment at the top of test_client.cpp)\n";
		return 2;
	}
	return 0;
}
