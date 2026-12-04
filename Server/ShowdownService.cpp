#include "ShowdownService.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

#include <libplatform/libplatform.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

// System libraries v8_monolith.lib needs.
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "shlwapi.lib")

namespace fs = std::filesystem;

namespace {

// Runs before index.js. V8 is only an engine: unlike Node (or Graal with js.commonjs-require, which is
// what Cobblemon uses) it has no require(), console or timers, so this provides them. `host` holds the
// native functions defined below; rootDir is the folder with index.js. It's a function expression,
// so running the script returns the function and C++ calls it.
constexpr const char* kPrelude = R"JS(
(function (host, rootDir) {
	'use strict';
	const global = globalThis;

	// ---- console -------------------------------------------------------
	const show = (v) => {
		if (typeof v === 'string') return v;
		if (v instanceof Error) return v.stack || String(v);
		try { const s = JSON.stringify(v); return s === undefined ? String(v) : s; } catch { return String(v); }
	};
	const fmt = (args) => args.map(show).join(' ');
	global.console = {
		log: (...a) => host.print(0, fmt(a)),
		info: (...a) => host.print(0, fmt(a)),
		debug: (...a) => host.print(0, fmt(a)),
		warn: (...a) => host.print(1, fmt(a)),
		error: (...a) => host.print(1, fmt(a)),
		trace: (...a) => host.print(1, fmt(a) + '\n' + new Error().stack),
	};

	// ---- timers: queued here, fired by ShowdownService::pump() ----------
	let nextTimerId = 1;
	const timers = new Map();
	global.setTimeout = (fn, ms, ...args) => {
		const id = nextTimerId++;
		timers.set(id, { fn, args, at: Date.now() + (Number(ms) || 0) });
		return id;
	};
	global.clearTimeout = (id) => { timers.delete(id); };
	global.setImmediate = (fn, ...args) => global.setTimeout(fn, 0, ...args);
	global.clearImmediate = global.clearTimeout;
	global.queueMicrotask = (fn) => { Promise.resolve().then(fn); };
	Object.defineProperty(global, '__runDueTimers', {
		value: () => {
			const now = Date.now();
			const due = [];
			for (const [id, t] of timers) if (t.at <= now) due.push(id);
			for (const id of due) {
				const t = timers.get(id);
				if (!t) continue;
				timers.delete(id);
				t.fn(...t.args);
			}
			return timers.size;
		},
	});

	// ---- CommonJS require (what GraalJS's js.commonjs-require gives Cobblemon)
	const moduleCache = Object.create(null);   // resolved filename -> module
	const resolveCache = Object.create(null);  // unresolved absolute path -> resolved filename
	const isAbsolute = (p) => p.startsWith('/') || /^[A-Za-z]:[\\/]/.test(p);
	const normalize = (p) => {
		const out = [];
		const segs = p.replace(/\\/g, '/').split('/');
		for (let i = 0; i < segs.length; i++) {
			const s = segs[i];
			if (s === '..') { if (out.length > 1) out.pop(); }
			else if (s !== '.' && (s !== '' || i === 0)) out.push(s);
		}
		return out.join('/');
	};
	const dirname = (p) => { const i = p.lastIndexOf('/'); return i <= 0 ? p : p.slice(0, i); };
	const notFound = (request, from) => {
		const e = new Error(`Cannot find module '${request}' (required from ${from})`);
		e.code = 'MODULE_NOT_FOUND';
		return e;
	};

	function load(request, fromDir, fromFile) {
		// Bare names are Node built-ins / npm packages. The battle simulator needs none,
		// so fail the same way Node does; Showdown catches MODULE_NOT_FOUND where it's optional.
		if (!request.startsWith('.') && !isAbsolute(request)) throw notFound(request, fromFile);

		const base = normalize(isAbsolute(request) ? request : fromDir + '/' + request);
		const known = resolveCache[base];
		if (known && moduleCache[known]) return moduleCache[known].exports;

		for (const filename of [base, base + '.js', base + '.json', base + '/index.js']) {
			if (moduleCache[filename]) { resolveCache[base] = filename; return moduleCache[filename].exports; }
			const source = host.readFile(filename);
			if (source === undefined) continue;

			const module = { id: filename, filename, loaded: false, exports: {} };
			moduleCache[filename] = module; // before running, so circular requires see partial exports
			resolveCache[base] = filename;
			try {
				if (filename.endsWith('.json')) {
					module.exports = JSON.parse(source);
				} else {
					const dir = dirname(filename);
					const wrapper = host.compileFunction(source, filename);
					wrapper.call(module.exports, module.exports, makeRequire(dir, filename), module, filename, dir);
				}
			} catch (e) {
				delete moduleCache[filename];
				delete resolveCache[base];
				throw e;
			}
			module.loaded = true;
			return module.exports;
		}
		throw notFound(request, fromFile);
	}

	function makeRequire(dir, file) {
		const require = (request) => load(String(request), dir, file);
		require.cache = moduleCache;
		return require;
	}

	// index.js is run as a plain global script (like Cobblemon does), so it needs a global require.
	const root = normalize(rootDir);
	global.require = makeRequire(root, root + '/index.js');

	// The object index.js's startBattle() calls back into ("graalShowdown" in Cobblemon).
	global.showdownHost = {
		sendFromShowdown: host.sendFromShowdown,
		log: host.log,
	};
})
)JS";

// Runs after index.js as another global script, so it can see index.js's top-level battleMap.
constexpr const char* kHelpers = R"JS(
(function () {
	'use strict';
	const { Teams } = require('./sim/teams');
	const { Dex } = require('./sim/dex');

	// Showdown export text -> JSON array of sets. A set can go straight into ">player", but
	// cobblemon-showdown's Pokemon also needs two fields normal Showdown sets don't have:
	// uuid (the Pokemon's name in the battle protocol, e.g. "p1a: Dragonite") and movesInfo (PP per move).
	globalThis.importTeam = (exportText) => {
		const team = Teams.import(String(exportText));
		if (!team || !team.length) throw new Error('importTeam: no Pokemon found in the team text');
		const uuids = new Set();
		for (const set of team) {
			const check = (table, name, what) => {
				if (name && !table.get(name).exists) throw new Error(`importTeam: unknown ${what} '${name}' on ${set.species}`);
			};
			check(Dex.species, set.species, 'species');
			check(Dex.items, set.item, 'item');
			check(Dex.abilities, set.ability, 'ability');

			let uuid = set.name || set.species;
			for (let n = 2; uuids.has(uuid); n++) uuid = `${set.name || set.species} ${n}`;
			uuids.add(uuid);
			set.uuid = uuid;

			set.movesInfo = set.moves.map((name) => {
				const move = Dex.moves.get(name);
				if (!move.exists) throw new Error(`importTeam: unknown move '${name}' on ${set.species}`);
				const maxPp = move.noPPBoosts || move.isZ ? move.pp : move.pp * 8 / 5; // full PP Ups, like Showdown
				return { pp: maxPp, maxPp };
			});
		}
		return JSON.stringify(team);
	};

	// index.js never removes finished battles from battleMap; this lets the server do it.
	globalThis.endBattle = (battleId) => { battleMap.delete(String(battleId)); };

	// Move requests only name each move; add its type so the client (which has no Pokedex) can show it.
	const addMoveTypes = (output) => {
		if (!output.startsWith('sideupdate\n') || !output.includes('|request|')) return output;
		return output.split('\n').map((line) => {
			if (!line.startsWith('|request|')) return line;
			try {
				const request = JSON.parse(line.slice('|request|'.length));
				for (const active of request.active || []) {
					for (const move of active.moves || []) move.type = Dex.moves.get(move.id).type;
				}
				return '|request|' + JSON.stringify(request);
			} catch (e) {
				return line;
			}
		}).join('\n');
	};
	const send = showdownHost.sendFromShowdown;
	showdownHost.sendFromShowdown = (battleId, output) => send(battleId, addMoveTypes(String(output)));

	// Let players take back a choice ("undo") while the opponent is still choosing, like on Showdown's own
	// site. The simulator has it off by default and no start option for it, and it must be on before the
	// players join (that's when the first requests are made), so set it between ">start" and ">player".
	const startBattleWithoutCancel = globalThis.startBattle;
	globalThis.startBattle = (host, battleId, messages) => {
		startBattleWithoutCancel(host, battleId, messages.slice(0, 1));
		const stream = battleMap.get(battleId);
		if (stream && stream.battle) stream.battle.supportCancel = true;
		if (messages.length > 1) sendBattleMessage(battleId, messages.slice(1));
	};
})();
)JS";

// ---- helpers ---------------------------------------------------------------

fs::path exeDirectory() {
	wchar_t buffer[4096];
	const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
	return fs::path(std::wstring(buffer, length)).parent_path();
}

std::string toUtf8(const fs::path& path) {
	const std::u8string s = path.generic_u8string();
	return std::string(s.begin(), s.end());
}

fs::path fromUtf8(const std::string& s) {
	return fs::path(std::u8string(s.begin(), s.end()));
}

bool readFile(const fs::path& path, std::string& out) {
	std::error_code ec;
	if (!fs::is_regular_file(path, ec)) return false;
	std::ifstream file(path, std::ios::binary); // binary: text mode would mangle CRLF and stop at 0x1A
	if (!file) return false;
	out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	if (out.rfind("\xEF\xBB\xBF", 0) == 0) out.erase(0, 3); // UTF-8 BOM
	return true;
}

v8::Local<v8::String> str(v8::Isolate* isolate, const std::string& s) {
	return v8::String::NewFromUtf8(isolate, s.data(), v8::NewStringType::kNormal, static_cast<int>(s.size()))
		.ToLocalChecked();
}

std::string toStd(v8::Isolate* isolate, v8::Local<v8::Value> value) {
	v8::String::Utf8Value utf8(isolate, value);
	return *utf8 ? std::string(*utf8, utf8.length()) : std::string();
}

v8::Local<v8::Array> toJsArray(v8::Isolate* isolate, const std::vector<std::string>& items) {
	std::vector<v8::Local<v8::Value>> values;
	values.reserve(items.size());
	for (const std::string& item : items) values.push_back(str(isolate, item));
	return v8::Array::New(isolate, values.data(), values.size());
}

v8::MaybeLocal<v8::Value> runScript(v8::Local<v8::Context> context, const std::string& source, const std::string& filename) {
	v8::Isolate* isolate = context->GetIsolate();
	v8::ScriptOrigin origin(str(isolate, filename));
	v8::Local<v8::Script> script;
	if (!v8::Script::Compile(context, str(isolate, source), &origin).ToLocal(&script)) return {};
	return script->Run(context);
}

// Calls a global JS function. Empty result = it threw (the caller's TryCatch reports it) or doesn't exist.
v8::MaybeLocal<v8::Value> callGlobal(v8::Local<v8::Context> context, const char* name, int argc, v8::Local<v8::Value>* argv) {
	v8::Isolate* isolate = context->GetIsolate();
	v8::Local<v8::Value> fn;
	if (!context->Global()->Get(context, str(isolate, name)).ToLocal(&fn)) return {};
	if (!fn->IsFunction()) {
		std::cerr << "[showdown] " << name << " is not a function\n";
		return {};
	}
	return fn.As<v8::Function>()->Call(context, context->Global(), argc, argv);
}

void reportException(v8::Local<v8::Context> context, v8::TryCatch& tryCatch, const char* what) {
	v8::Isolate* isolate = context->GetIsolate();
	v8::Local<v8::Value> stack;
	const std::string text = tryCatch.StackTrace(context).ToLocal(&stack) && stack->IsString()
		? toStd(isolate, stack)
		: toStd(isolate, tryCatch.Exception());
	std::cerr << "[showdown] Error while " << what << ": " << text << '\n';
	v8::Local<v8::Message> message = tryCatch.Message();
	if (!message.IsEmpty()) {
		std::cerr << "    at " << toStd(isolate, message->GetScriptResourceName()) << ':'
		          << message->GetLineNumber(context).FromMaybe(0) << '\n';
	}
}

void initializeV8Once(const fs::path& exeDir) {
	static bool initialized = false;
	if (initialized) return;
	initialized = true;

	// The V8 build has i18n on, so Intl/localeCompare need ICU's data file next to Server.exe
	// (a post-build step in Server.vcxproj copies it from C:\v8\v8\out.gn\x64.release).
	if (!v8::V8::InitializeICU((exeDir / "icudtl.dat").string().c_str())) {
		std::cerr << "[showdown] warning: icudtl.dat not found next to Server.exe; Intl features won't work\n";
	}
	// Deliberately leaked: V8 must outlive every isolate, so keep it for the life of the process.
	static v8::Platform* platform = v8::platform::NewDefaultPlatform().release();
	v8::V8::InitializePlatform(platform);
	v8::V8::Initialize();
}

// ---- native functions given to the prelude as `host.*` ----------------------

ShowdownService* serviceOf(const v8::FunctionCallbackInfo<v8::Value>& info) {
	return static_cast<ShowdownService*>(info.Data().As<v8::External>()->Value());
}

// host.readFile(path) -> file contents, or undefined if it isn't a file
void jsReadFile(const v8::FunctionCallbackInfo<v8::Value>& info) {
	v8::Isolate* isolate = info.GetIsolate();
	std::string contents;
	if (info.Length() < 1 || !readFile(fromUtf8(toStd(isolate, info[0])), contents)) return;
	info.GetReturnValue().Set(str(isolate, contents));
}

// host.compileFunction(source, filename) -> function (exports, require, module, __filename, __dirname)
void jsCompileFunction(const v8::FunctionCallbackInfo<v8::Value>& info) {
	v8::Isolate* isolate = info.GetIsolate();
	if (info.Length() < 2 || !info[0]->IsString()) {
		isolate->ThrowException(v8::Exception::TypeError(str(isolate, "compileFunction(source, filename)")));
		return;
	}
	v8::ScriptOrigin origin(info[1]);
	v8::ScriptCompiler::Source source(info[0].As<v8::String>(), origin);
	v8::Local<v8::String> params[] = {
		str(isolate, "exports"), str(isolate, "require"), str(isolate, "module"),
		str(isolate, "__filename"), str(isolate, "__dirname"),
	};
	v8::Local<v8::Function> fn;
	if (v8::ScriptCompiler::CompileFunction(isolate->GetCurrentContext(), &source, std::size(params), params).ToLocal(&fn)) {
		info.GetReturnValue().Set(fn);
	}
	// On failure the SyntaxError is already pending and propagates to the JS caller.
}

// host.print(stream, text): stream 0 = stdout, 1 = stderr
void jsPrint(const v8::FunctionCallbackInfo<v8::Value>& info) {
	const bool toStderr = info.Length() > 0 && info[0]->IsNumber() && info[0].As<v8::Number>()->Value() != 0;
	const std::string text = info.Length() > 1 ? toStd(info.GetIsolate(), info[1]) : std::string();
	(toStderr ? std::cerr : std::cout) << text << '\n';
}

// host.sendFromShowdown(battleId, output): every chunk of battle output
void jsSendFromShowdown(const v8::FunctionCallbackInfo<v8::Value>& info) {
	if (info.Length() < 2) return;
	v8::Isolate* isolate = info.GetIsolate();
	serviceOf(info)->sendFromShowdown(toStd(isolate, info[0]), toStd(isolate, info[1]));
}

// host.log(text): index.js reports errors through this
void jsLog(const v8::FunctionCallbackInfo<v8::Value>& info) {
	std::cerr << "[showdown] " << (info.Length() > 0 ? toStd(info.GetIsolate(), info[0]) : std::string()) << '\n';
}

} // namespace

// ---- ShowdownService ---------------------------------------------------------

ShowdownService::ShowdownService(const std::string& showdownDir) {
	const fs::path exeDir = exeDirectory();
	initializeV8Once(exeDir);

	const fs::path root = showdownDir.empty()
		? exeDir / "cobblemon-showdown" / "cobblemon-showdown" / "src"
		: fs::absolute(fromUtf8(showdownDir));
	const std::string rootUtf8 = toUtf8(root);

	std::string indexSource;
	if (!readFile(root / "index.js", indexSource)) {
		std::cerr << "[showdown] Can't read " << rootUtf8 << "/index.js\n";
		return;
	}

	allocator.reset(v8::ArrayBuffer::Allocator::NewDefaultAllocator());
	v8::Isolate::CreateParams params;
	params.array_buffer_allocator = allocator.get();
	isolate = v8::Isolate::New(params);
	isolate->SetData(0, this);
	isolate->SetMicrotasksPolicy(v8::MicrotasksPolicy::kExplicit); // run() drains them after every call
	isolate->SetPromiseRejectCallback(&ShowdownService::onPromiseReject);
	{
		v8::Isolate::Scope isolateScope(isolate);
		v8::HandleScope handleScope(isolate);
		context.Reset(isolate, v8::Context::New(isolate));
	}

	ready = run("loading Showdown", [&](v8::Local<v8::Context> ctx) {
		v8::Local<v8::Value> self = v8::External::New(isolate, this);
		v8::Local<v8::Object> host = v8::Object::New(isolate);
		const std::pair<const char*, v8::FunctionCallback> natives[] = {
			{ "readFile", jsReadFile },
			{ "compileFunction", jsCompileFunction },
			{ "print", jsPrint },
			{ "sendFromShowdown", jsSendFromShowdown },
			{ "log", jsLog },
		};
		for (const auto& [name, callback] : natives) {
			v8::Local<v8::Function> fn;
			if (!v8::Function::New(ctx, callback, self).ToLocal(&fn)) return false;
			if (!host->Set(ctx, str(isolate, name), fn).FromMaybe(false)) return false;
		}

		// 1. The prelude: console, timers and require.
		v8::Local<v8::Value> prelude;
		if (!runScript(ctx, kPrelude, "showdown-prelude.js").ToLocal(&prelude) || !prelude->IsFunction()) return false;
		v8::Local<v8::Value> args[] = { host, str(isolate, rootUtf8) };
		if (prelude.As<v8::Function>()->Call(ctx, ctx->Global(), 2, args).IsEmpty()) return false;

		// 2. index.js as a global script, which defines startBattle(), sendBattleMessage(), ...
		if (runScript(ctx, indexSource, rootUtf8 + "/index.js").IsEmpty()) return false;
		for (const char* name : { "startBattle", "sendBattleMessage" }) {
			v8::Local<v8::Value> fn;
			if (!ctx->Global()->Get(ctx, str(isolate, name)).ToLocal(&fn) || !fn->IsFunction()) {
				std::cerr << "[showdown] index.js didn't define " << name << "()\n";
				return false;
			}
		}

		// 3. Our helpers: importTeam(), endBattle().
		return !runScript(ctx, kHelpers, "showdown-helpers.js").IsEmpty();
	});

	if (ready) std::cout << "[showdown] Simulator loaded from " << rootUtf8 << '\n';
}

ShowdownService::~ShowdownService() {
	if (!isolate) return;
	// Globals must be released before their isolate goes away.
	unhandledRejections.clear();
	context.Reset();
	isolate->Dispose();
}

// Enters the isolate and context, runs body(context), reports any JS exception, then drains the
// promise-job queue. Battle output is produced from promise jobs (index.js reads the battle stream
// with for-await), so that last step is where sendFromShowdown() actually gets called.
template <class Body>
bool ShowdownService::run(const char* what, Body&& body) {
	if (!isolate) return false;
	v8::Isolate::Scope isolateScope(isolate);
	v8::HandleScope handleScope(isolate);
	v8::Local<v8::Context> ctx = context.Get(isolate);
	v8::Context::Scope contextScope(ctx);

	bool ok;
	{
		v8::TryCatch tryCatch(isolate);
		ok = body(ctx);
		if (tryCatch.HasCaught()) {
			reportException(ctx, tryCatch, what);
			ok = false;
		}
	}
	isolate->PerformMicrotaskCheckpoint();
	reportUnhandledRejections(ctx);
	return ok;
}

void ShowdownService::startBattle(int battleID, const std::vector<std::string>& messages) {
	if (!ready) {
		std::cerr << "[showdown] Not loaded; ignoring startBattle(" << battleID << ")\n";
		return;
	}
	run("starting a battle", [&](v8::Local<v8::Context> ctx) {
		v8::Local<v8::Value> host;
		if (!ctx->Global()->Get(ctx, str(isolate, "showdownHost")).ToLocal(&host)) return false;
		// Battle IDs are strings on the JS side; keep them strings in both directions so battleMap lookups match.
		v8::Local<v8::Value> args[] = { host, str(isolate, std::to_string(battleID)), toJsArray(isolate, messages) };
		return !callGlobal(ctx, "startBattle", 3, args).IsEmpty();
	});
}

void ShowdownService::sendToShowdown(int battleID, const std::vector<std::string>& messages) {
	if (!ready) return;
	run("sending to a battle", [&](v8::Local<v8::Context> ctx) {
		v8::Local<v8::Value> args[] = { str(isolate, std::to_string(battleID)), toJsArray(isolate, messages) };
		return !callGlobal(ctx, "sendBattleMessage", 2, args).IsEmpty();
	});
}

void ShowdownService::endBattle(int battleID) {
	if (!ready) return;
	run("ending a battle", [&](v8::Local<v8::Context> ctx) {
		v8::Local<v8::Value> arg = str(isolate, std::to_string(battleID));
		return !callGlobal(ctx, "endBattle", 1, &arg).IsEmpty();
	});
}

void ShowdownService::pump() {
	if (!ready) return;
	run("running timers", [&](v8::Local<v8::Context> ctx) {
		return !callGlobal(ctx, "__runDueTimers", 0, nullptr).IsEmpty();
	});
}

std::string ShowdownService::importTeam(const std::string& exportText) {
	std::string json;
	if (!ready) return json;
	run("importing a team", [&](v8::Local<v8::Context> ctx) {
		v8::Local<v8::Value> arg = str(isolate, exportText);
		v8::Local<v8::Value> result;
		if (!callGlobal(ctx, "importTeam", 1, &arg).ToLocal(&result)) return false;
		json = toStd(isolate, result);
		return true;
	});
	return json;
}

void ShowdownService::sendFromShowdown(const std::string& battleId, const std::string& message) {
	if (onBattleOutput) {
		onBattleOutput(std::atoi(battleId.c_str()), message);
	} else {
		std::cout << "[battle " << battleId << "]\n" << message << "\n" << std::endl;
	}
}

// V8 reports rejections as they happen; one that gets a handler later is taken back off the list.
// Whatever is left after the promise-job queue drains really was unhandled.
void ShowdownService::onPromiseReject(v8::PromiseRejectMessage message) {
	v8::Isolate* isolate = v8::Isolate::GetCurrent();
	auto* self = static_cast<ShowdownService*>(isolate->GetData(0));
	if (message.GetEvent() == v8::kPromiseRejectWithNoHandler) {
		self->unhandledRejections.emplace_back(
			v8::Global<v8::Promise>(isolate, message.GetPromise()),
			v8::Global<v8::Value>(isolate, message.GetValue()));
	} else if (message.GetEvent() == v8::kPromiseHandlerAddedAfterReject) {
		std::erase_if(self->unhandledRejections, [&](const auto& entry) { return entry.first == message.GetPromise(); });
	}
}

void ShowdownService::reportUnhandledRejections(v8::Local<v8::Context> ctx) {
	if (unhandledRejections.empty()) return;
	auto pending = std::move(unhandledRejections);
	unhandledRejections.clear();
	for (auto& [promise, reason] : pending) {
		v8::TryCatch quiet(isolate);
		v8::Local<v8::Value> value = reason.Get(isolate);
		v8::Local<v8::Value> stack;
		if (value->IsObject() && value.As<v8::Object>()->Get(ctx, str(isolate, "stack")).ToLocal(&stack) && stack->IsString()) {
			value = stack;
		}
		std::cerr << "[showdown] Unhandled promise rejection: " << toStd(isolate, value) << '\n';
	}
}
