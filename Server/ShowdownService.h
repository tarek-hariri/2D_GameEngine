#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <v8.h>

// Runs Pokemon Showdown's battle simulator (the cobblemon-showdown build) inside an embedded V8,
// the same way Cobblemon runs it inside GraalJS: no Node.js, just the JS engine plus a small
// CommonJS `require`, `console` and timers (see kPrelude in ShowdownService.cpp).
//
// Not thread-safe: create it and call it from one thread (the server loop).
class ShowdownService {
public:
	// showdownDir: the folder holding cobblemon-showdown's index.js.
	// Empty means <folder of Server.exe>/cobblemon-showdown/cobblemon-showdown/src.
	explicit ShowdownService(const std::string& showdownDir = "");
	~ShowdownService();
	ShowdownService(const ShowdownService&) = delete;
	ShowdownService& operator=(const ShowdownService&) = delete;

	// False if the simulator failed to load (the reason was printed to stderr).
	bool isReady() const { return ready; }

	// Creates a battle and feeds it its first protocol lines: ">start {...}", ">player p1 {...}", ...
	void startBattle(int battleID, const std::vector<std::string>& messages);
	// Feeds more protocol lines to an existing battle: ">p1 move 1", ">p2 switch 3", ...
	void sendToShowdown(int battleID, const std::vector<std::string>& messages);
	// Frees a finished battle's simulator state. Call after its "end" output.
	void endBattle(int battleID);
	// Fires due JS timers and runs pending promise jobs. Call once per server loop iteration.
	void pump();

	// Converts a team in Showdown's export format (what Smogon / pokepast.es / the teambuilder give you)
	// into the JSON array of sets that goes in ">player p1 {\"name\":...,\"team\":<here>}".
	// Returns "" if the team can't be read (the reason is printed).
	std::string importTeam(const std::string& exportText);

	// Receives every chunk of battle output: "update\n|move|...", "sideupdate\np1\n|request|{...}", "end\n{...}".
	// Called synchronously from inside startBattle()/sendToShowdown(). If unset, output is printed.
	std::function<void(int battleID, const std::string& output)> onBattleOutput;

	// Called by the simulator with each chunk of output; forwards it to onBattleOutput.
	void sendFromShowdown(const std::string& battleId, const std::string& message);

private:
	template <class Body> bool run(const char* what, Body&& body);
	void reportUnhandledRejections(v8::Local<v8::Context> context);
	static void onPromiseReject(v8::PromiseRejectMessage message);

	std::unique_ptr<v8::ArrayBuffer::Allocator> allocator;
	v8::Isolate* isolate = nullptr;
	v8::Global<v8::Context> context;
	std::vector<std::pair<v8::Global<v8::Promise>, v8::Global<v8::Value>>> unhandledRejections;
	bool ready = false;
};
