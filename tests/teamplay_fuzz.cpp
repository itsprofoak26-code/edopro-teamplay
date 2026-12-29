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
#pragma comment(lib, "dbghelp.lib")

struct Card { OCG_CardData d{}; std::vector<uint16_t> sets; };
static std::unordered_map<uint32_t, Card> cards;
static std::vector<uint32_t> main_pool, extra_pool, staples;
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

struct Reader {
	const uint8_t* p;
	template<typename T> T get() { T v; std::memcpy(&v, p, sizeof(T)); p += sizeof(T); return v; }
	uint8_t u8() { return get<uint8_t>(); }
	uint32_t u32() { return get<uint32_t>(); }
};
// A random answer to a prompt; false: not a prompt
static bool answer(const uint8_t* m, int teams, std::mt19937& rng, int tries, std::vector<uint8_t>& out) {
	Reader r{ m + 1 };
	out.clear();
	auto put = [&out](auto v) { const auto n = out.size(); out.resize(n + sizeof(v)); std::memcpy(&out[n], &v, sizeof(v)); };
	auto chance = [&rng](uint32_t percent) { return rng() % 100 < percent; };
	auto subset = [&](uint32_t total, uint32_t count) {
		std::vector<uint32_t> idx(total);
		for(uint32_t i = 0; i < total; ++i) idx[i] = i;
		for(uint32_t i = total; i > 1; --i) std::swap(idx[i - 1], idx[rng() % i]);
		put(int32_t{ 0 }); put(count);
		for(uint32_t i = 0; i < count; ++i) put(idx[i]);
	};
	switch(m[0]) {
	case MSG_SELECT_IDLECMD: {
		r.u8();
		std::vector<int32_t> moves;
		static const int sizes[6] = { 10, 10, 7, 10, 10, 19 };
		for(int k = 0; k < 6; ++k) {
			const uint32_t n = r.u32();
			for(uint32_t i = 0; i < n; ++i) if(k != 2 || chance(20)) moves.push_back(static_cast<int32_t>(i << 16) | k);
			r.p += n * sizes[k];
		}
		const bool bp = r.u8(), ep = r.u8();
		if(!moves.empty() && !chance(12)) put(moves[rng() % moves.size()]);
		else if(bp && (chance(80) || !ep)) put(int32_t{ 6 });
		else if(ep) put(int32_t{ 7 });
		else put(moves.empty() ? int32_t{ 8 } : moves[rng() % moves.size()]);
		return true;
	}
	case MSG_SELECT_BATTLECMD: {
		r.u8();
		std::vector<int32_t> moves;
		uint32_t n = r.u32();
		for(uint32_t i = 0; i < n; ++i) moves.push_back(static_cast<int32_t>(i << 16));
		r.p += n * 19;
		n = r.u32();
		for(uint32_t i = 0; i < n; ++i) moves.push_back(static_cast<int32_t>(i << 16) | 1);
		r.p += n * 8;
		const bool m2 = r.u8(), ep = r.u8();
		if(!moves.empty() && !chance(8)) put(moves[rng() % moves.size()]);
		else if(m2 && (chance(50) || !ep)) put(int32_t{ 2 });
		else put(int32_t{ 3 });
		return true;
	}
	case MSG_SELECT_EFFECTYN: case MSG_SELECT_YESNO: put(int32_t{ chance(75) }); return true;
	case MSG_SELECT_OPTION: case MSG_ANNOUNCE_NUMBER: { r.u8(); const auto n = r.u8(); put(static_cast<int32_t>(rng() % n)); return true; }
	case MSG_SELECT_CARD: {
		r.u8(); const bool cancel = r.u8(); const auto min = r.u32(), max = r.u32(), n = r.u32();
		if(cancel && chance(10)) { put(int32_t{ -1 }); return true; }
		const auto hi = std::min(max, n), lo = std::min(min, hi);
		subset(n, lo + rng() % (hi - lo + 1));
		return true;
	}
	case MSG_SELECT_TRIBUTE: {
		r.u8(); const bool cancel = r.u8(); const auto min = r.u32(), max = r.u32(), n = r.u32();
		if(cancel && chance(10)) { put(int32_t{ -1 }); return true; }
		subset(n, std::max<uint32_t>(1, std::min(n, tries % 3 ? min : max)));
		return true;
	}
	case MSG_SELECT_UNSELECT_CARD: {
		r.u8(); const bool finish = r.u8(), cancel = r.u8(); r.u32(); r.u32(); const auto n = r.u32(); r.p += n * 14; const auto n2 = r.u32();
		if(n == 0 || ((finish || cancel) && chance(finish ? 50 : 5))) { if(finish || cancel) { put(int32_t{ -1 }); return true; } }
		put(int32_t{ 1 }); put(static_cast<int32_t>(rng() % (n ? n : n2)));
		return true;
	}
	case MSG_SELECT_CHAIN: {
		r.u8(); r.u8(); const bool forced = r.u8(); r.u32(); r.u32(); const auto n = r.u32();
		if(n == 0 || (!forced && !chance(60))) put(int32_t{ -1 });
		else put(static_cast<int32_t>(rng() % n));
		return true;
	}
	case MSG_SELECT_PLACE: case MSG_SELECT_DISFIELD: {
		const auto player = r.u8(); const auto count = std::max<uint8_t>(1, r.u8()); const auto flag = r.u32();
		std::vector<std::array<uint8_t, 3>> open;
		auto add = [&open](uint8_t team, uint32_t blocked) {
			for(uint8_t z = 0; z < 16; ++z)
				if(z != 7 && !((blocked >> z) & 1)) open.push_back({ team, static_cast<uint8_t>(z < 8 ? LOCATION_MZONE : LOCATION_SZONE), static_cast<uint8_t>(z % 8) });
		};
		if(teams > 2) {
			const auto n = r.u8();
			for(int i = 0; i < n; ++i) { const auto team = r.u8(); add(team, r.get<uint16_t>()); }
		} else { add(player, flag & 0xffff); add(1 - player, flag >> 16); }
		for(size_t i = open.size(); i > 1; --i) std::swap(open[i - 1], open[rng() % i]);
		for(uint8_t i = 0; i < count; ++i) { if(i < open.size()) for(auto b : open[i]) put(b); else for(int k = 0; k < 3; ++k) put(uint8_t{ 0 }); }
		return true;
	}
	case MSG_SELECT_POSITION: {
		r.u8(); r.u32(); const auto pos = r.u8(); uint32_t v;
		do v = 1u << (rng() % 4); while(!(pos & v));
		put(v); return true;
	}
	case MSG_SELECT_COUNTER: {
		r.u8(); r.get<uint16_t>(); int left = r.get<uint16_t>(); const auto n = r.u32();
		for(uint32_t i = 0; i < n; ++i) { r.p += 7; const int have = r.get<uint16_t>(); const int use = std::min(have, left); put(static_cast<int16_t>(use)); left -= use; }
		return true;
	}
	case MSG_SELECT_SUM: {
		r.u8(); const bool open_max = r.u8(); const auto acc = static_cast<int>(r.u32()); const auto min = r.u32(), max = r.u32();
		const auto must = r.u32(); r.p += must * 18; const auto n = r.u32();
		(void)acc; (void)open_max;
		const auto hi = open_max ? n : std::min(std::max(max, 1u), n), lo = std::min(std::max(min, open_max ? 1u : min), hi);
		subset(n, lo + rng() % (hi - lo + 1));
		return true;
	}
	case MSG_SORT_CARD: case MSG_SORT_CHAIN: put(int8_t{ -1 }); return true;
	case MSG_ANNOUNCE_RACE: case MSG_ANNOUNCE_ATTRIB: {
		r.u8(); int count = r.u8(); const uint64_t avail = m[0] == MSG_ANNOUNCE_RACE ? r.get<uint64_t>() : r.u32(); uint64_t v = 0;
		for(int guard = 0; count && guard < 5000; ++guard) { const auto b = uint64_t{ 1 } << (rng() % 64); if((avail & b) && !(v & b)) { v |= b; --count; } }
		if(m[0] == MSG_ANNOUNCE_RACE) put(v); else put(static_cast<uint32_t>(v));
		return true;
	}
	case MSG_ANNOUNCE_CARD: put(static_cast<int32_t>(tries % 2 ? main_pool[rng() % main_pool.size()] : extra_pool[rng() % extra_pool.size()])); return true;
	case MSG_ROCK_PAPER_SCISSORS: put(static_cast<int32_t>(1 + rng() % 3)); return true;
	default: return false;
	}
}

// The messages of a batch in a fixed order: some notices (which restrictions ended) come out in memory order
static std::vector<std::vector<uint8_t>> messages(const std::vector<uint8_t>& batch) {
	std::vector<std::vector<uint8_t>> list;
	for(size_t p = 0; p + 4 < batch.size();) { uint32_t l; std::memcpy(&l, &batch[p], 4); p += 4; list.emplace_back(batch.begin() + p, batch.begin() + p + l); p += l; }
	std::sort(list.begin(), list.end());
	return list;
}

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
	for(uint32_t seed = first; seed < first + count; ++seed) {
		current_seed = seed;
		Game ga(a, seed, teams, duelists);
		std::unique_ptr<Game> gb(compare ? new Game(b, seed, teams, duelists) : nullptr);
		std::mt19937 rng(seed * 7919 + 13);
		std::vector<uint8_t> ma, mb, prompt, out;
		int tries = 0, prompts = 0; bool over = false;
		for(int guard = 0; guard < 60000 && !over; ++guard) {
			++steps;
			const int status = ga.step(ma);
			if(trace) { std::printf("  s%d:", status); for(size_t p = 0; p + 4 < ma.size();) { uint32_t l; std::memcpy(&l, &ma[p], 4); std::printf(" %d", ma[p + 4]); if(ma[p + 4] != 90) for(uint32_t k = 1; k < l && k < 14; ++k) std::printf("%c%d", k == 1 ? '(' : ',', ma[p + 4 + k]); std::printf(")"); p += 4 + l; } std::printf("\n"); std::fflush(stdout); }
			if(compare) {
				const int sb = gb->step(mb);
				if(sb != status || (ma != mb && messages(ma) != messages(mb))) {
					size_t at = 0; while(at < ma.size() && at < mb.size() && ma[at] == mb[at]) ++at;
					int msg = -1; for(size_t p = 0; p + 4 < ma.size() && p <= at;) { uint32_t l; std::memcpy(&l, &ma[p], 4); msg = ma[p + 4]; p += 4 + l; }
					std::printf("DIFFERENT seed %u after %d prompts: message %d, byte %zu of %zu/%zu\n", seed, prompts, msg, at, ma.size(), mb.size());
					++different; break;
				}
			}
			bool retry = false, asked = false;
			for(size_t p = 0; p + 4 < ma.size();) {
				uint32_t l; std::memcpy(&l, &ma[p], 4); p += 4;
				const uint8_t* m = &ma[p];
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
	for(auto& e : a.errors) std::printf("  [script error x%d, first in seed %u] %s\n", e.second.first, e.second.second, e.first.c_str());
	return different || stuck ? 1 : 0;
}
