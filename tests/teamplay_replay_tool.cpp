// Plays a replay again in the engine, without a window, and prints what happened in some turns.
// Usage: teamplay_replay_tool.exe <workspace root> <replay> <first turn> <last turn> [game folder [engine folder/ [answer number, Lua file]]]
//   game folder: where the card databases and scripts are (default: run)
//   the Lua file is run just before that answer is given; Debug.Message prints
#include "teamplay_bots.h"
#include "replay.h"

args_t cli_args;
namespace ygo { extern epro::thread::id main_thread_id; epro::thread::id main_thread_id; }

static std::string Name(uint32_t code) {
	if(!code) return "?";
	return Utils::ToUTF8IfNeeded(gDataManager->GetName(code)) + "(" + std::to_string(code) + ")";
}
static std::string Loc(Reader& r) {
	const auto con = r.u8(), loc = r.u8(); const auto seq = r.u32(), pos = r.u32();
	std::string where = (loc & 0x80) ? "attached " : "";
	switch(loc & 0x7f) { case 1: where += "deck"; break; case 2: where += "hand"; break; case 4: where += "mzone"; break; case 8: where += "szone"; break;
		case 16: where += "grave"; break; case 32: where += "banished"; break; case 64: where += "extra"; break; case 0: where += "nowhere"; break; default: where += std::to_string(loc); }
	return "T" + std::to_string(con & 7) + " " + where + " " + std::to_string(seq) + ((pos & 0xa) && (loc & 0x7c) ? " face-down" : "");
}
static bool quiet = true;
static void Log(void*, const char* text, int type) { if(!quiet || type != 1) { std::printf("    [lua %d] %s\n", type, text); } }

int main(int argc, char** argv) {
	if(argc < 5) { std::printf("see the top of teamplay_replay_tool.cpp\n"); return 2; }
	main_thread_id = Utils::GetCurrThreadId();
	const std::string root = argv[1], data_dir = argc > 5 ? argv[5] : root + "/run", engine = argc > 6 ? argv[6] : root + "/edopro/bin/release/";
	const int first = std::atoi(argv[3]), last = std::atoi(argv[4]);
	const auto wide = [](const std::string& s) { return epro::path_string(s.begin(), s.end()); };
	GameConfig config; config.coreLogOutput = 0; gGameConfig = &config;
	DataManager data; gDataManager = &data;
	WIN32_FIND_DATAA found;
	const auto search = FindFirstFileA((data_dir + "/repositories/babelcdb/*.cdb").c_str(), &found);
	if(search != INVALID_HANDLE_VALUE) do data.LoadDB(wide(data_dir + "/repositories/babelcdb/" + found.cFileName)); while(FindNextFileA(search, &found));
	auto* game = new Game(); mainGame = game;
	const auto scripts = data_dir + "/repositories/cardscripts/";
	game->script_dirs = { wide(scripts), wide(scripts + "official/"), wide(scripts + "pre-release/"), wide(scripts + "unofficial/"), wide(scripts + "rush/") };
	game->ocgcore = Core::Load(wide(engine));
	if(!game->ocgcore) { std::printf("cannot load the engine\n"); return 2; }
	std::ifstream in(argv[2], std::ios::binary);
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	Replay replay;
	if(!replay.OpenReplayFromBuffer(std::move(bytes))) { std::printf("cannot read the replay\n"); return 2; }
	auto* yrp = replay.yrp ? replay.yrp.get() : &replay;
	const int teams = yrp->GetTeamCount();
	std::printf("%d teams, flags %llx, %d turns;", teams, (unsigned long long)yrp->params.duel_flags, replay.GetTurnsCount());
	for(auto& n : yrp->GetPlayerNames()) std::printf(" [%s]", Utils::ToUTF8IfNeeded(n).c_str());
	std::printf("\n");
	const auto& seed = yrp->pheader.seed;
	OCG_Player side{ yrp->params.start_lp, yrp->params.start_hand, yrp->params.draw_count };
	OCG_DuelOptions opts{ { seed[0], seed[1], seed[2], seed[3] }, yrp->params.duel_flags, side, side };
	opts.cardReader = DataManager::CardReader; opts.payload1 = gDataManager; opts.scriptReader = Game::ScriptReader; opts.payload2 = game;
	opts.logHandler = Log; opts.enableUnsafeLibraries = 1;
	auto duel = game->ocgcore->CreateDuel(&opts);
	if(teams > 2) duel->DuelSetTeamCount(static_cast<uint8_t>(teams));
	game->LoadScript(duel.get(), "constant.lua"); game->LoadScript(duel.get(), "utility.lua");
	OCG_NewCardInfo info{ 0, 0, 0, 0, 0, 0, POS_FACEDOWN_DEFENSE };
	for(auto c : yrp->GetRuleCards()) { info.code = c; duel->DuelNewCard(&info); }
	const auto& decks = yrp->GetPlayerDecks();
	int next = 0;
	for(int t = 0; t < teams; ++t) for(int d = 0; d < yrp->GetPlayersCount(t < 2 ? t : 0); ++d) {
		const auto& deck = decks[next++];
		info.team = info.con = static_cast<uint8_t>(t); info.duelist = static_cast<uint8_t>(d);
		info.loc = LOCATION_DECK; for(auto c : deck.main_deck) { info.code = c; duel->DuelNewCard(&info); }
		info.loc = LOCATION_EXTRA; for(auto c : deck.extra_deck) { info.code = c; duel->DuelNewCard(&info); }
	}
	duel->StartDuel();
	const int probe_at = argc > 8 ? std::atoi(argv[7]) : -1;
	int turn = 0, answers = 0;
	yrp->Rewind();
	for(bool on = true; on;) {
		if(duel->DuelProcess() == OCG_DUEL_STATUS_END) on = false;
		for(const auto& p : CoreUtils::ParseMessages(duel.get())) {
			if(p.message == MSG_NEW_TURN) ++turn;
			const bool show = turn >= first && turn <= last;
			quiet = !show;
			Reader r{ p.data() };
			const auto who = [&] { return "T" + std::to_string(r.u8() & 7); };
			std::string s;
			switch(p.message) {
			case MSG_NEW_TURN: s = "==== turn " + std::to_string(turn) + " of " + who(); break;
			case MSG_NEW_PHASE: s = "-- phase " + std::to_string(r.get<uint16_t>()); break;
			case MSG_MOVE: { const auto c = r.u32(); s = "move " + Name(c) + ": " + Loc(r); s += " -> " + Loc(r); break; }
			case MSG_CHAINING: { const auto c = r.u32(); s = "CHAIN " + Name(c) + " at " + Loc(r) + " by "; s += who(); break; }
			case MSG_CHAIN_SOLVING: s = "resolving " + std::to_string(r.u8()); break;
			case MSG_CHAIN_SOLVED: s = "resolved " + std::to_string(r.u8()); break;
			case MSG_CHAIN_NEGATED: case MSG_CHAIN_DISABLED: s = "negated " + std::to_string(r.u8()); break;
			case MSG_CHAIN_END: s = "chain end"; break;
			case MSG_DRAW: { s = who() + " draws"; const auto n = r.u32(); for(uint32_t i = 0; i < n; ++i) { s += " " + Name(r.u32() & 0x7fffffff); r.u32(); } break; }
			case MSG_SELECT_CHAIN: { s = "asks " + who() + ": chain?"; r.u8(); r.u8(); r.u32(); r.u32(); const auto n = r.u32(); for(uint32_t i = 0; i < n; ++i) { s += " " + Name(r.u32()); s += " [" + Loc(r) + "]"; r.get<uint64_t>(); r.u8(); } break; }
			case MSG_TEAM_OUT: s = who() + " is OUT"; s += ", reason " + std::to_string(r.u8()); break;
			case MSG_TEAM_LOCK: { s = "lock " + who(); s += " duelist " + std::to_string(r.u8()); s += r.u8() ? " on" : " off"; s += " restriction " + std::to_string(r.u8()); s += " by " + Name(r.u32()); break; }
			case MSG_PLAYER_HINT: { s = "player hint " + who(); s += " type " + std::to_string(r.u8()); const auto d = r.get<uint64_t>(); s += " by " + Name(static_cast<uint32_t>(d >> 20)) + " text " + std::to_string(d & 0xfffff); break; }
			default: s = "message " + std::to_string(p.message) + (p.message >= 10 && p.message < 30 ? " to T" + std::to_string(r.u8() & 7) : "");
			}
			if(show) std::printf("%5d %s\n", answers, s.c_str());
			const bool asks = p.message == MSG_RETRY || (p.message >= MSG_SELECT_BATTLECMD && p.message <= MSG_SELECT_UNSELECT_CARD) || p.message == MSG_ROCK_PAPER_SCISSORS || (p.message >= MSG_ANNOUNCE_RACE && p.message <= MSG_ANNOUNCE_NUMBER);
			if(!asks) continue;
			if(answers == probe_at) {
				std::ifstream f(argv[8]); std::stringstream text; text << f.rdbuf(); const auto lua = text.str();
				quiet = false; duel->LoadScript(lua.data(), static_cast<uint32_t>(lua.size()), "probe");
			}
			ReplayResponse* res;
			if(!yrp->GetNextResponse(res)) { std::printf("no more answers: turn %d, %d answers\n", turn, answers); on = false; break; }
			++answers;
			for(int t = 0; t < teams; ++t) if(res->surrendered & (1 << t)) { duel->DuelSurrenderTeam(static_cast<uint8_t>(t)); std::printf("%5d T%d gave up (turn %d)\n", answers, t, turn); }
			if(res->team_actor != 0xff) duel->DuelSetTeamActor(static_cast<uint8_t>(res->team_actor >> 4), static_cast<uint8_t>(res->team_actor & 0xf));
			if(show) { std::printf("      answer"); if(res->team_actor != 0xff) std::printf(" (duelist %d)", res->team_actor & 0xf); for(int i = 0; i < res->length && i < 24; ++i) std::printf(" %d", res->response[i]); std::printf("\n"); }
			duel->DuelSetResponse(res->response.data(), res->length);
		}
	}
	std::printf("end: turn %d, %d answers\n", turn, answers);
	std::fflush(stdout);
	_exit(0);
}
