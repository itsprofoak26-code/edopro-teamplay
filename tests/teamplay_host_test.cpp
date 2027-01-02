// The real LAN host (netserver.cpp, generic_duel.cpp) played by simulated clients over loopback, without a window.
// Usage: teamplay_host_test.exe <workspace root> <teams> <duelists> <first seed> <rooms>
// Run it in an empty folder: the host writes its replays to ./replay
#include "teamplay_bots.h"
#include "teamplay_crash.h"

args_t cli_args;
namespace ygo { extern epro::thread::id main_thread_id; epro::thread::id main_thread_id; }

int main(int argc, char** argv) {
	if(argc < 6) { std::printf("see the top of teamplay_host_test.cpp\n"); return 2; }
	AddVectoredExceptionHandler(1, OnCrash);
	WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
	evthread_use_windows_threads();
	main_thread_id = Utils::GetCurrThreadId();
	const std::string root = argv[1];
	const auto wide = [](const std::string& s) { return epro::path_string(s.begin(), s.end()); };
	const int teams = std::atoi(argv[2]), size = std::atoi(argv[3]);
	const uint32_t first = std::atoi(argv[4]), rooms = std::atoi(argv[5]);
	LoadPools(root);
	if(staples.empty() || extra_pool.empty()) { std::printf("no cards\n"); return 2; }
	CreateDirectoryA("replay", nullptr);
	GameConfig config; config.coreLogOutput = 0;
	gGameConfig = &config;
	DataManager data; gDataManager = &data;
	WIN32_FIND_DATAA found;
	const auto search = FindFirstFileA((root + "/run/repositories/babelcdb/*.cdb").c_str(), &found);
	if(search == INVALID_HANDLE_VALUE) { std::printf("no card databases\n"); return 2; }
	do data.LoadDB(wide(root + "/run/repositories/babelcdb/" + found.cFileName)); while(FindNextFileA(search, &found));
	DeckManager decks; gdeckManager = &decks;
	LFList none{}; none.hash = 0; none.listName = L"None"; decks._lfList.push_back(none);
	auto* game = new Game(); // never initialized: it only sets up duels here
	mainGame = game;
	game->script_dirs = { wide(root + "/run/repositories/cardscripts/"), wide(root + "/run/repositories/cardscripts/official/"), wide(root + "/run/repositories/cardscripts/pre-release/") };
	game->ocgcore = Core::Load(wide(root + "/edopro/bin/release/"));
	if(!game->ocgcore) { std::printf("cannot load the engine\n"); return 2; }
	static std::atomic<DWORD> alive{ GetTickCount() };
	std::thread([] { // says where it is stuck
		for(;;) { Sleep(1000); if(GetTickCount() - alive > 45000) { std::printf("HANG\n"); PrintThreads(); std::fflush(stdout); _exit(4); } }
	}).detach();
	for(uint32_t i = 0; i < rooms; ++i) {
		const uint32_t seed = first + i;
		const uint16_t port = static_cast<uint16_t>(20000 + seed % 20000);
		std::printf("room %u (%d teams of %d)\n", seed, teams, size); std::fflush(stdout);
		alive = GetTickCount();
		if(!NetServer::StartServer(port)) { Fail("cannot start the host"); break; }
		Room room(teams, size, seed);
		room.beat = &alive;
		Room::LetAsk();
		room.quit_midway = seed % 2 != 0;
		room.partner_off = size > 1;
		room.out_and_gone = teams > 2 && argc > 6 && !std::strcmp(argv[6], "gone");
		if(room.out_and_gone) room.quit_midway = false;
		const bool clock = argc > 6 && !std::strcmp(argv[6], "clock"); // odd seeds: the opponents are asked
		if(clock) { room.time_limit = 4; room.quit_midway = false; }
		if(clock) { if(room.Open(port)) room.StalledUndo(); }
		else if(room.Open(port)) {
			// Every third room somebody leaves in the middle; the others play a rematch
			const bool leave = i % 3 == 2 && teams > 2 && !room.out_and_gone;
			if(room.Play(leave ? 1 + static_cast<int>(seed % (room.Seats() - 1)) : -1) && !leave && !room.out_and_gone) {
				if(room.Until([&] { for(int b = 0; b < room.Seats(); ++b) if(!room.bots[b].rematch) return false; return true; }, 8000, "the rematch question")) {
					const uint8_t yes = 1;
					for(int b = 0; b < room.Seats(); ++b) room.bots[b].Send(CTOS_REMATCH_RESPONSE, &yes, 1);
					room.Play(-1);
				}
			}
		}
		if(room.out_and_gone) std::printf("  undone after somebody left: %d\n", room.undone_after_leaving);
		for(auto& b : room.bots) b.Close();
		NetServer::StopServer();
		for(int t = 0; t < 500 && NetServer::GetEventBase(); ++t) Sleep(10);
		if(NetServer::GetEventBase()) { Fail("the host did not stop"); break; }
	}
	std::printf(failures ? "%d FAILED\n" : "PASSED\n", failures);
	std::fflush(stdout);
	_exit(failures ? 1 : 0);
}
