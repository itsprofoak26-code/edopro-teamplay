// Random duels with the real card scripts.
//   compare: two engines, two teams, same decks and answers: every message must be identical
//   play:    one engine with 2 to 4 teams: no crash, no stuck prompt, and which script errors come up
// Usage: teamplay_fuzz.exe <cards.txt> <scripts dir> <teams> <duelists> <first seed> <count> <engine> [engine to compare]
// A count of 0 only loads every card's script.
// cards.txt comes from tests/export_cards.py
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <array>
#include <memory>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "ocgapi_types.h"
#include "ocgapi_constants.h"
#include "teamplay_answers.h"
#pragma comment(lib, "dbghelp.lib")

struct Card { OCG_CardData d{}; std::vector<uint16_t> sets; };
static std::unordered_map<uint32_t, Card> cards;
static std::vector<uint32_t> staples;
static std::map<uint16_t, std::vector<uint32_t>> by_set;
static std::string script_dir;
static std::unordered_map<std::string, std::string> files;
static uint32_t current_seed = 0;

struct Engine {
	HMODULE lib{};
	int (*Create)(OCG_Duel*, const OCG_DuelOptions*){};
	void (*Destroy)(OCG_Duel){};
	void (*NewCard)(OCG_Duel, const OCG_NewCardInfo*){};
	void (*Start)(OCG_Duel){};
	int (*Process)(OCG_Duel){};
	void* (*GetMessage_)(OCG_Duel, uint32_t*){};
	void (*SetResponse)(OCG_Duel, const void*, uint32_t){};
	int (*LoadScript)(OCG_Duel, const char*, uint32_t, const char*){};
	void (*SetActor)(OCG_Duel, uint8_t, uint8_t){};
	int (*SetTeamCount)(OCG_Duel, uint8_t){};
	std::map<std::string, std::pair<int, uint32_t>> errors;
	bool load(const char* path) {
		lib = LoadLibraryA(path);
		if(!lib) { std::printf("cannot load %s\n", path); return false; }
#define LOAD(v, n) v = reinterpret_cast<decltype(v)>(GetProcAddress(lib, "OCG_" n))
		LOAD(Create, "CreateDuel"); LOAD(Destroy, "DestroyDuel"); LOAD(NewCard, "DuelNewCard"); LOAD(Start, "StartDuel");
		LOAD(Process, "DuelProcess"); LOAD(GetMessage_, "DuelGetMessage"); LOAD(SetResponse, "DuelSetResponse");
		LOAD(LoadScript, "LoadScript"); LOAD(SetActor, "DuelSetTeamActor"); LOAD(SetTeamCount, "DuelSetTeamCount");
		return Create && Destroy && NewCard && Start && Process && GetMessage_ && SetResponse && LoadScript;
	}
};
static const std::string* read_file(const std::string& name) {
	auto it = files.find(name);
	if(it == files.end()) {
		std::string text;
		for(const char* dir : { "/", "/official/", "/pre-release/" }) {
			std::ifstream in(script_dir + dir + name, std::ios::binary);
			if(in) { std::stringstream s; s << in.rdbuf(); text = s.str(); break; }
		}
		it = files.emplace(name, std::move(text)).first;
	}
	return it->second.empty() ? nullptr : &it->second;
}
static void card_reader(void*, uint32_t code, OCG_CardData* data) {
	static uint16_t none[1] = { 0 };
	const auto it = cards.find(code);
	if(it == cards.end()) { std::memset(data, 0, sizeof(*data)); data->setcodes = none; return; }
	*data = it->second.d;
	data->setcodes = it->second.sets.data();
}
static int script_reader(void* payload, OCG_Duel duel, const char* name) {
	const auto* text = read_file(name);
	return text ? static_cast<Engine*>(payload)->LoadScript(duel, text->data(), static_cast<uint32_t>(text->size()), name) : 0;
}
static void log_handler(void* payload, const char* str, int type) {
	if(type != OCG_LOG_TYPE_ERROR) return;
	auto& e = static_cast<Engine*>(payload)->errors[str];
	if(++e.first == 1) e.second = current_seed;
}

struct Game {
	Engine& engine;
	OCG_Duel duel{};
	Game(Engine& e, uint32_t seed, int teams, int duelists) : engine(e) {
		OCG_DuelOptions o{};
		o.seed[0] = seed + 1; o.seed[1] = 2; o.seed[2] = 3; o.seed[3] = 4;
		o.flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY;
		o.team1 = { 8000, 5, 1 }; o.team2 = { 8000, 5, 1 };
		o.cardReader = card_reader; o.scriptReader = script_reader; o.payload2 = &e;
		o.logHandler = log_handler; o.payload3 = &e;
		e.Create(&duel, &o);
		if(teams > 2 && (!e.SetTeamCount || !e.SetTeamCount(duel, static_cast<uint8_t>(teams)))) { std::printf("this engine has no %d-team duels\n", teams); std::exit(2); }
		for(const char* name : { "constant.lua", "utility.lua" }) {
			const auto* text = read_file(name);
			if(!text || !e.LoadScript(duel, text->data(), static_cast<uint32_t>(text->size()), name)) { std::printf("cannot load %s\n", name); std::exit(2); }
		}
		std::mt19937 rng(seed);
		auto pick = [&rng](const std::vector<uint32_t>& v) { return v[rng() % v.size()]; };
		OCG_NewCardInfo ci{};
		ci.pos = POS_FACEDOWN_DEFENSE;
		std::vector<uint16_t> sets;
		for(auto& s : by_set) if(s.second.size() >= 8) sets.push_back(s.first);
		for(uint8_t t = 0; t < teams; ++t)
			for(uint8_t d = 0; d < duelists; ++d) {
				ci.team = ci.con = t; ci.duelist = d;
				uint16_t themes[2] = { sets[rng() % sets.size()], sets[rng() % sets.size()] };
				int n_main = 0, n_extra = 0;
				for(int guard = 0; guard < 400 && n_main < 28; ++guard) {
					const auto code = pick(by_set[themes[rng() % 2]]);
					const bool extra = (cards[code].d.type & (TYPE_FUSION | TYPE_SYNCHRO | TYPE_XYZ | TYPE_LINK)) != 0;
					if(extra && n_extra >= 10) continue;
					ci.loc = extra ? LOCATION_EXTRA : LOCATION_DECK; ci.code = code;
					e.NewCard(duel, &ci);
					++(extra ? n_extra : n_main);
				}
				ci.loc = LOCATION_DECK;
				for(; n_main < 40; ++n_main) { ci.code = rng() % 3 ? pick(staples) : pick(main_pool); e.NewCard(duel, &ci); }
				ci.loc = LOCATION_EXTRA;
				for(; n_extra < 15; ++n_extra) { ci.code = pick(extra_pool); e.NewCard(duel, &ci); }
			}
		e.Start(duel);
	}
	~Game() { engine.Destroy(duel); }
	int step(std::vector<uint8_t>& out) {
		const int status = engine.Process(duel);
		uint32_t len = 0;
		auto* p = static_cast<const uint8_t*>(engine.GetMessage_(duel, &len));
		out.assign(p, p + len);
		return status;
	}
};

// The messages of a batch in a fixed order: some notices (which restrictions ended) come out in memory order
static std::vector<std::vector<uint8_t>> messages(const std::vector<uint8_t>& batch) {
	std::vector<std::vector<uint8_t>> list;
	for(size_t p = 0; p + 4 < batch.size();) { uint32_t l; std::memcpy(&l, &batch[p], 4); p += 4; list.emplace_back(batch.begin() + p, batch.begin() + p + l); p += l; }
	std::sort(list.begin(), list.end());
	return list;
}

// Who is asked, and where cards go back to, for every chain link (printed per card with FUZZ_ASKED set):
//   a team picks among the cards of a team that is neither itself nor the card's user;
//   a duelist is asked for although the effect only returns cards;
//   a card goes back to the hand, Deck or Extra Deck of a team that does not own it.
struct Asked {
	struct Link { uint32_t code = 0; uint8_t team = 0; int duelist_asked = 0, returned = 0, needs = 0; };
	std::map<uint32_t, Link> links;
	uint32_t active = 0;
	bool solving = false;
	std::map<std::string, std::pair<int, uint32_t>> found;
	int picks = 0, returns = 0;
	void note(const char* what, uint32_t code) { auto& f = found[what + std::to_string(code)]; if(++f.first == 1) f.second = current_seed; }
	void close(uint32_t count) {
		auto it = links.find(count);
		if(it == links.end()) return;
		if(it->second.duelist_asked && it->second.returned && !it->second.needs && it->second.code != 61705417) note("asked for a duelist only to return cards: ", it->second.code);
		links.erase(it);
	}
	static bool same(uint8_t a, uint8_t b) { return a == b; }
	void see(const uint8_t* m, uint32_t l, Engine& e, OCG_Duel duel) {
		const auto u32 = [m](size_t at) { uint32_t v; std::memcpy(&v, m + at, 4); return v; };
		auto* link = links.count(active) ? &links[active] : nullptr;
		switch(m[0]) {
		case MSG_CHAINING: { active = u32(29); solving = false; links[active] = { u32(1), m[15] }; break; }
		case MSG_CHAINED: active = 0; break;
		case MSG_CHAIN_SOLVING: active = m[1]; solving = true; break;
		case MSG_CHAIN_SOLVED: close(m[1]); active = 0; break;
		case MSG_CHAIN_END: links.clear(); active = 0; break;
		case MSG_DRAW: if(link) ++link->needs; break;
		case MSG_CONFIRM_DECKTOP: if(link) ++link->needs; break;
		case MSG_SELECT_CARD: {
			if(!link || m[1] == link->team) break;
			++picks;
			const auto n = u32(11);
			for(uint32_t i = 0; i < n; ++i) { const auto con = m[15 + 14 * i + 4]; if(con != m[1] && con != link->team) { note("the wrong opponent picks: ", link->code); break; } }
			break;
		}
		case MSG_SELECT_OPTION: {
			if(!link || !solving || l < 11) break; // draws and discards are asked about at activation
			uint64_t first; std::memcpy(&first, m + 3, 8);
			if(first >= TEAM_DUELIST_OPTION(0, 0) && first < TEAM_DUELIST_OPTION(12, 0) && first != TEAM_ASK_ATTACK) ++link->duelist_asked;
			break;
		}
		case MSG_MOVE: {
			constexpr int shared = LOCATION_ONFIELD | LOCATION_GRAVE | LOCATION_REMOVED, hidden = LOCATION_HAND | LOCATION_DECK | LOCATION_EXTRA;
			const uint8_t from = m[6], con = m[15], to = m[16];
			if(link && (from & LOCATION_DECK) && !(to & hidden)) ++link->needs;
			if((from & 0x80) || (to & 0x80) || !(from & shared) || !(to & hidden)) break;
			++returns;
			if(link) ++link->returned;
			OCG_QueryInfo info{ QUERY_CODE | QUERY_OWNER, con, to }; info.seq = u32(17);
			uint32_t len = 0; const auto* q = Query ? static_cast<const uint8_t*>(Query(duel, &len, &info)) : nullptr;
			uint32_t code = 0; int owner = -1;
			for(uint32_t at = 0; q && at + 6 <= len;) { uint16_t size; std::memcpy(&size, q + at, 2); uint32_t flag; std::memcpy(&flag, q + at + 2, 4); if(flag == QUERY_CODE) std::memcpy(&code, q + at + 6, 4); if(flag == QUERY_OWNER) owner = q[at + 6]; at += 2 + size; if(flag == QUERY_END) break; }
			if(code && code == u32(1) && owner >= 0 && owner != con && !(link && (link->code == 27911549 || link->code == 61705417))) // Parasite Paracide and Graverobber are meant to
				note("returned to a team that does not own it: ", link ? link->code : 0);
			break;
		}
		default: break;
		}
	}
	void* (*Query)(OCG_Duel, uint32_t*, const OCG_QueryInfo*){};
};
static void print_stack(HANDLE thread, CONTEXT c) {
	const auto process = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	SymInitialize(process, nullptr, TRUE);
	STACKFRAME64 f{};
	f.AddrPC.Offset = c.Eip; f.AddrFrame.Offset = c.Ebp; f.AddrStack.Offset = c.Esp;
	f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
	for(int i = 0; i < 25 && StackWalk64(IMAGE_FILE_MACHINE_I386, process, thread, &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++i) {
		alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256]{};
		auto* s = reinterpret_cast<SYMBOL_INFO*>(buf);
		s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 255;
		DWORD64 off = 0; DWORD col = 0; IMAGEHLP_LINE64 line{ sizeof(line) };
		const bool named = SymFromAddr(process, f.AddrPC.Offset, &off, s);
		const bool lined = SymGetLineFromAddr64(process, f.AddrPC.Offset, &col, &line);
		std::printf("  %s %s:%lu\n", named ? s->Name : "?", lined ? line.FileName : "", lined ? line.LineNumber : 0);
	}
	std::fflush(stdout);
}
static LONG WINAPI on_crash(EXCEPTION_POINTERS* info) {
	std::printf("CRASH %08lx in seed %u\n", info->ExceptionRecord->ExceptionCode, current_seed);
	print_stack(GetCurrentThread(), *info->ContextRecord);
	_exit(3);
}
// Shows where the engine is when one step takes longer than 8 seconds
static volatile long steps = 0;
static HANDLE main_thread;
static DWORD WINAPI watchdog(void*) {
	for(long seen = -1;;) {
		Sleep(8000);
		if(steps != seen) { seen = steps; continue; }
		SuspendThread(main_thread);
		CONTEXT c{}; c.ContextFlags = CONTEXT_FULL;
		GetThreadContext(main_thread, &c);
		std::printf("HANG in seed %u\n", current_seed);
		print_stack(main_thread, c);
		_exit(4);
	}
}

int main(int argc, char** argv) {
	if(argc < 8) { std::printf("see the top of teamplay_fuzz.cpp\n"); return 2; }
	SetUnhandledExceptionFilter(on_crash);
	script_dir = argv[2];
	const bool trace = std::getenv("FUZZ_TRACE") != nullptr;
	DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
	CreateThread(nullptr, 0, watchdog, nullptr, 0, nullptr);
	const int teams = std::atoi(argv[3]), duelists = std::atoi(argv[4]);
	const uint32_t first = std::atoi(argv[5]), count = std::atoi(argv[6]);
	std::ifstream in(argv[1]);
	for(std::string line; std::getline(in, line);) {
		std::istringstream s(line);
		char pool; Card c; uint32_t set;
		s >> pool >> c.d.code >> c.d.alias >> c.d.type >> c.d.level >> c.d.attribute >> c.d.race >> c.d.attack >> c.d.defense >> c.d.lscale >> c.d.rscale >> c.d.link_marker;
		while(s >> set) c.sets.push_back(static_cast<uint16_t>(set));
		card_type[c.d.code] = c.d.type;
		if(pool == 'M' || pool == 'S') main_pool.push_back(c.d.code);
		if(pool == 'S') staples.push_back(c.d.code);
		if(pool == 'E') extra_pool.push_back(c.d.code);
		if(pool != 'T') for(auto x : c.sets) by_set[x & 0xfff].push_back(c.d.code);
		c.sets.push_back(0);
		cards[c.d.code] = std::move(c);
	}
	if(main_pool.empty() || staples.empty()) { std::printf("no cards in %s\n", argv[1]); return 2; }
	Engine a, b;
	if(!a.load(argv[7])) return 2;
	const bool compare = argc > 8;
	if(compare && !b.load(argv[8])) return 2;
	if(count == 0) {
		// Only load the script of every card, to find scripts that fail to load
		Game g(a, first, teams, duelists);
		OCG_NewCardInfo ci{};
		ci.pos = POS_FACEDOWN_DEFENSE; ci.loc = LOCATION_REMOVED;
		size_t loaded = 0;
		for(auto* pool : { &main_pool, &extra_pool }) for(auto code : *pool) { ci.code = code; ++steps; ++loaded; a.NewCard(g.duel, &ci); }
		std::printf("%zu card scripts loaded, %zu different errors\n", loaded, a.errors.size());
		for(auto& e : a.errors) std::printf("  [script error x%d] %s\n", e.second.first, e.first.c_str());
		return a.errors.empty() ? 0 : 1;
	}
	int finished = 0, stuck = 0, different = 0, limit = 0; long long answers = 0, turns = 0, attacks = 0, tokens = 0, outs = 0, chains = 0;
	std::map<int, int> stuck_on, wins;
	Asked asks;
	const bool check_asked = std::getenv("FUZZ_ASKED") != nullptr;
	asks.Query = reinterpret_cast<decltype(asks.Query)>(GetProcAddress(a.lib, "OCG_DuelQuery"));
	for(uint32_t seed = first; seed < first + count; ++seed) {
		current_seed = seed;
		asks.links.clear(); asks.active = 0;
		Game ga(a, seed, teams, duelists);
		std::unique_ptr<Game> gb(compare ? new Game(b, seed, teams, duelists) : nullptr);
		std::mt19937 rng(seed * 7919 + 13);
		std::vector<uint8_t> ma, mb, prompt, out;
		int tries = 0, prompts = 0; bool over = false;
		for(int guard = 0; guard < 60000 && !over; ++guard) {
			++steps;
			int status = ga.step(ma);
			if(trace) { std::printf("  s%d:", status); for(size_t p = 0; p + 4 < ma.size();) { uint32_t l; std::memcpy(&l, &ma[p], 4); std::printf(" %d", ma[p + 4]); if(ma[p + 4] != 90) for(uint32_t k = 1; k < l && k < 14; ++k) std::printf("%c%d", k == 1 ? '(' : ',', ma[p + 4 + k]); std::printf(")"); p += 4 + l; } std::printf("\n"); std::fflush(stdout); }
			if(compare) {
				const int sb = gb->step(mb);
				// What the players can look up about a whole team (238 with 255): older versions do not send it
				const auto drop = [&ma] { bool any = false; for(size_t p = 0; p + 4 < ma.size();) { uint32_t l; std::memcpy(&l, &ma[p], 4); if(ma[p + 4] == 238 && ma[p + 6] == 255) { ma.erase(ma.begin() + p, ma.begin() + p + 4 + l); any = true; } else p += 4 + l; } return any; };
				while(drop() && ma.empty() && status != OCG_DUEL_STATUS_END) status = ga.step(ma);
				if(sb != status || (ma != mb && messages(ma) != messages(mb))) {
					size_t at = 0; while(at < ma.size() && at < mb.size() && ma[at] == mb[at]) ++at;
					int msg = -1; for(size_t p = 0; p + 4 < ma.size() && p <= at;) { uint32_t l; std::memcpy(&l, &ma[p], 4); msg = ma[p + 4]; p += 4 + l; }
					std::printf("DIFFERENT seed %u after %d prompts: message %d, byte %zu of %zu/%zu\n", seed, prompts, msg, at, ma.size(), mb.size()); for(auto* side : { &ma, &mb }) { std::printf(side == &ma ? "  new:" : "  old:"); for(size_t p = 0; p + 4 < side->size();) { uint32_t l; std::memcpy(&l, &(*side)[p], 4); std::printf(" %d(", (*side)[p + 4]); for(uint32_t k = 1; k < l && k < 14; ++k) std::printf(k == 1 ? "%d" : ",%d", (*side)[p + 4 + k]); std::printf(")"); p += 4 + l; } std::printf("\n"); }
					++different; break;
				}
			}
			bool retry = false, asked = false;
			for(size_t p = 0; p + 4 < ma.size();) {
				uint32_t l; std::memcpy(&l, &ma[p], 4); p += 4;
				const uint8_t* m = &ma[p];
				if(check_asked) asks.see(m, l, a, ga.duel);
				if(m[0] == MSG_RETRY) retry = true;
				else if(m[0] == MSG_WIN) { ++finished; ++wins[m[1]]; over = true; }
				else if(m[0] == MSG_NEW_TURN) ++turns;
				else if(m[0] == MSG_ATTACK) ++attacks;
				else if(m[0] == MSG_CHAINED) ++chains;
				else if(m[0] == 239 && m[2]) ++tokens;
				else if(m[0] == 240) ++outs;
				else if(answer(m, teams, rng, 0, out)) { prompt.assign(m, m + l); asked = true; }
				p += l;
			}
			if(over) break;
			if(status == OCG_DUEL_STATUS_END) { over = true; break; }
			if(retry) {
				if(++tries > 400) { ++stuck; ++stuck_on[prompt.empty() ? -1 : prompt[0]]; break; }
				answer(prompt.data(), teams, rng, tries, out);
			} else if(asked) { tries = 0; ++prompts; ++answers; }
			else if(status != OCG_DUEL_STATUS_AWAITING) continue;
			else { std::printf("seed %u: waiting without a prompt\n", seed); ++stuck; break; }
			if(prompts > 1200) { ++limit; break; }
			const uint8_t actor = static_cast<uint8_t>(rng() % duelists);
			const uint8_t who = teams > 2 ? static_cast<uint8_t>(prompt[1] - 8) : prompt[1];
			for(auto* g : { &ga, gb.get() }) if(g) { if(g->engine.SetActor) g->engine.SetActor(g->duel, who, actor); g->engine.SetResponse(g->duel, out.data(), static_cast<uint32_t>(out.size())); }
		}
	}
	std::printf("%u duels, %d teams of %d: %d finished, %d hit the prompt limit, %d stuck, %d different; %lld answers, %lld turns, %lld attacks, %lld chain links",
	            count, teams, duelists, finished, limit, stuck, different, answers, turns, attacks, chains);
	if(teams > 2) std::printf(", %lld tokens, %lld teams out", tokens, outs);
	std::printf("\n");
	for(auto& w : wins) std::printf("  won by %d: %d\n", w.first, w.second);
	for(auto& s : stuck_on) std::printf("  stuck on message %d: %d\n", s.first, s.second);
	if(check_asked) std::printf("  %d choices by another team than the user, %d cards returned\n", asks.picks, asks.returns);
	for(auto& f : asks.found) std::printf("  ASKED x%d, first in seed %u: %s\n", f.second.first, f.second.second, f.first.c_str());
	for(auto& e : a.errors) std::printf("  [script error x%d, first in seed %u] %s\n", e.second.first, e.second.second, e.first.c_str());
	return different || stuck || !asks.found.empty() ? 1 : 0;
}
