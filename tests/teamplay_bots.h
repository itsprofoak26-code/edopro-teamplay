// Simulated duelists that talk to the real LAN host over loopback, and the room they play in
#ifndef TEAMPLAY_BOTS_H
#define TEAMPLAY_BOTS_H
#include "config.h"
#include "netserver.h"
#include "generic_duel.h"
#include "game.h"
#include "game_config.h"
#include "data_manager.h"
#include "deck_manager.h"
#include "dllinterface.h"
#include "cli_args.h"
#include "epro_thread.h"
#include "utils.h"
#include "common.h"
#include <event2/thread.h>
#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <atomic>
#include <map>
#include <thread>
#include <sstream>
#include "teamplay_answers.h"
#include <functional>
// The host listens on this computer only and is not announced on the network
static SOCKET LoopbackSocket(int family, int type, int protocol) {
	if(family != AF_INET || type != SOCK_STREAM)
		return INVALID_SOCKET;
	return ::socket(family, type, protocol);
}
#undef INADDR_ANY
#define INADDR_ANY INADDR_LOOPBACK
#define socket(a, b, c) LoopbackSocket(a, b, c)
#include "netserver.cpp"
#undef socket
#include "teamplay_crash.h"

using namespace ygo;
// The host's duel, to compare with what the players are told
template<auto Member> struct Reveal { friend DuelMode** HostDuel() { return Member; } };
DuelMode** HostDuel();
template struct Reveal<&NetServer::duel_mode>;
static std::vector<uint32_t> staples;
static std::map<uint16_t, std::vector<uint32_t>> by_set;
static int failures = 0;
static void Fail(const std::string& what) { ++failures; std::printf("  FAIL %s\n", what.c_str()); std::fflush(stdout); }

struct Bot {
	int rolls{};
	SOCKET s{ INVALID_SOCKET };
	int id{}, type{ -1 }, team{ -1 };          // team in this duel, from MSG_START
	bool open{ false }, catching{ false }, over{ false }, gone{ false }, rematch{ false }, ready{ false }, held{ false };
	std::vector<uint8_t> in, prompt, out;
	int tries{}, starts{}, resets{}, errors{};
	int taken{};                   // prompts a teammate answered first
	int order_heard{ -1 };         // turn order told by the host
	int winner{ -1 };
	std::map<int, int> seen;
	struct Heard { DWORD at; int message, first; };
	std::deque<Heard> heard;       // the last messages, for a room that gets stuck
	int toggling{ 0 };             // switched it ON and OFF again: prompts around that time do not count (the switch may only arrive with the next prompt)
	int started_by{ -1 };          // who said yes to the effect being activated
	bool hides{ false };           // "Partner: OFF": only wants the prompts that are for them
	std::vector<std::pair<uint8_t, uint32_t>> hand; // whose each card in the team's hand is, and which card
	void Send(uint8_t proto, const void* data = nullptr, size_t len = 0) {
		std::vector<uint8_t> b(3 + len);
		const uint16_t n = static_cast<uint16_t>(len + 1);
		std::memcpy(b.data(), &n, 2); b[2] = proto;
		if(len) std::memcpy(&b[3], data, len);
		if(open) ::send(s, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0);
	}
	bool Connect(uint16_t port) {
		s = ::socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		if(::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a))) return false;
		u_long on = 1; ::ioctlsocket(s, FIONBIO, &on);
		open = true;
		CTOS_PlayerInfo info{};
		const auto name = "Bot" + std::to_string(id);
		for(size_t i = 0; i < name.size(); ++i) info.name[i] = name[i];
		Send(CTOS_PLAYER_INFO, &info, sizeof(info));
		return true;
	}
	void Close() { if(s != INVALID_SOCKET) ::closesocket(s); s = INVALID_SOCKET; open = false; }
};

struct Room {
	int teams, size;
	uint32_t seed;
	std::mt19937 rng;
	std::vector<Bot> bots;
	int prompts{}, retries{}, undos_asked{}, undos_done{}, undos_rejected{}, outs{}, tokens{}, leaks{}, races{};
	int answered_total{};
	bool surrendering{ false }, left{ false };
	bool team_out[4]{};
	int waiting_out{ -1 };
	bool rejected{ false };
	bool partner_off{ false }; // the last duelist of each team plays with Partner: OFF
	int own_chains{}, foreign_chains{}, waits{}, takeovers{}, toggles{};
	bool quit_midway{ false }; // one team gives up while it is choosing cards; the host has to finish that for it
	int dice_winner{ -1 }, rolls{}, order_pick{ -1 }; // turn order (PackTeamOrder)
	bool client_picks{ false }; // the real client answers for the first team when it wins the roll
	std::vector<uint8_t> dice_seen;
	bool out_and_gone{ false }; // teams go out early, their players leave, and the others undo a lot
	int undone_after_leaving{};
	int clock[4]{ 9999, 9999, 9999, 9999 }; // what the host last said is left for each team this turn
	int stalled{ -1 }; // -2: nobody answers the next undo request; then the team that asked
	int time_limit{ 180 };
	int face_down_checked{}; // banished cards of other teams the players were told about
	bool desires{ false }; // Decks full of Pot of Desires, which banishes 10 cards face-down
	bool just_gone{ false }; // take back the very action that defeated a team whose players have left
	int limit;
	std::function<bool(Bot&, const uint8_t*)> may_answer; // unset: always
	std::function<bool(Bot&, const uint8_t*)> release_filter;
	explicit Room(int t, int d, uint32_t sd) : teams(t), size(d), seed(sd), rng(sd), bots(t * d + 1), limit(300) {}
	int Seats() const { return teams * size; }
	// So few that teams are really defeated, by an action that is then taken back
	int StartLP() const { return out_and_gone ? 300 + static_cast<int>(seed % 4) * 500 : 8000; }
	// Every other room: the opponents have to agree to an undo. Else it happens at once.
	uint8_t UndoAsk() const { return seed % 2; }
	void Deck(Bot& b) {
		std::vector<uint16_t> sets;
		for(auto& s : by_set) if(s.second.size() >= 8) sets.push_back(s.first);
		const uint16_t themes[2] = { sets[rng() % sets.size()], sets[rng() % sets.size()] };
		std::vector<uint32_t> cards; int n_main = 0, n_extra = 0;
		for(int guard = 0; guard < 400 && n_main < 28; ++guard) {
			auto& pool = by_set[themes[rng() % 2]];
			const auto code = pool[rng() % pool.size()];
			const bool extra = card_type[code] & (TYPE_FUSION | TYPE_SYNCHRO | TYPE_XYZ | TYPE_LINK);
			if(extra && n_extra >= 10) continue;
			cards.push_back(code); ++(extra ? n_extra : n_main);
		}
		if(desires) for(; n_main < 60; ++n_main) cards.push_back(35261759);
		for(; n_main < 40; ++n_main) cards.push_back(staples[rng() % staples.size()]);
		for(; n_extra < 15; ++n_extra) cards.push_back(extra_pool[rng() % extra_pool.size()]);
		std::vector<uint32_t> buf{ static_cast<uint32_t>(cards.size()), 0u };
		buf.insert(buf.end(), cards.begin(), cards.end());
		b.Send(CTOS_UPDATE_DECK, buf.data(), buf.size() * 4);
	}
	int TeamIndex(uint8_t raw) const { return teams > 2 ? raw - 8 : raw; }
	// The last answers, to see what the host did not accept
	std::deque<std::string> history;
	void Note(const Bot& b, const char* what, const std::vector<uint8_t>& data) {
		std::string s = "bot " + std::to_string(b.id) + " (team " + std::to_string(b.team) + ", try " + std::to_string(b.tries) + ") " + what;
		for(size_t i = 0; i < data.size() && i < 260; ++i) s += " " + std::to_string(data[i]);
		history.push_back(s); if(history.size() > 14) history.pop_front();
	}
	void Answer(Bot& b) {
		// "Use this effect?" answered with yes: what follows is for this duelist
		if(b.team >= 0) said_yes[b.team] = !resolving && b.prompt[0] == MSG_SELECT_EFFECTYN && b.out[0] ? b.id : -1;
		Note(b, "asked", b.prompt); Note(b, "answers", b.out); b.held = false; b.Send(CTOS_RESPONSE, b.out.data(), b.out.size());
	}
	// Answers what may_answer kept back
	void Release() {
		for(auto& b : bots)
			if(b.open && b.held && !b.prompt.empty() && (!release_filter || release_filter(b, b.prompt.data()))) { answer(b.prompt.data(), teams, rng, b.tries, b.out); Answer(b); }
	}
	// "Partner: OFF": a "chain?" window about the hand must offer something of this duelist's own
	// Whose card this is (code, then place), or -1. Asked on the host's own thread, by a timer there: a teammate
	// may have answered already, and then the engine is running
	struct Question { uint8_t card[14]; int duelist; std::atomic<int> state; }; // 0 none, 1 asked, 2 answered
	static inline Question question{};
	static inline bool can_ask = false;
	static void AnswerQuestion(evutil_socket_t, short, void*) {
		if(question.state != 1) return;
		question.duelist = -1;
		auto* host = *HostDuel();
		if(host && host->pduel) {
			OCG_QueryInfo info{ QUERY_CODE | QUERY_DUELIST, question.card[4], question.card[5] }; std::memcpy(&info.seq, question.card + 6, 4);
			uint32_t len = 0, code = 0; int duelist = -1;
			const auto* p = static_cast<const uint8_t*>(host->pduel->DuelQuery(&len, &info));
			for(const auto* end = p + len; p && p + 6 <= end;) {
				uint16_t size; std::memcpy(&size, p, 2); uint32_t flag; std::memcpy(&flag, p + 2, 4);
				if(flag == QUERY_CODE) std::memcpy(&code, p + 6, 4);
				if(flag == QUERY_DUELIST) duelist = p[6];
				p += 2 + size;
			}
			if(!std::memcmp(&code, question.card, 4)) question.duelist = duelist;
		}
		question.state = 2;
	}
	// Right after the host started: the first player to connect wakes it up
	static void LetAsk() {
		const timeval often{ 0, 2000 };
		question.state = 0;
		can_ask = !event_add(event_new(NetServer::GetEventBase(), -1, EV_PERSIST, AnswerQuestion, nullptr), &often);
	}
	static int CardDuelist(const uint8_t* card) {
		if(!can_ask) return -1;
		std::memcpy(question.card, card, sizeof(question.card));
		question.state = 1;
		for(int i = 0; i < 5000 && question.state != 2; ++i) Sleep(1);
		if(question.state != 2) { Fail("the host did not answer"); PrintThreads(); return -1; }
		return question.duelist;
	}
	// The same for the targets and choices of an effect a teammate said yes to
	void CheckStarted(Bot& b, const uint8_t* m) {
		if(m[0] == MSG_CHAIN_SOLVING) resolving = true;
		else if(m[0] == MSG_CHAIN_END || m[0] == MSG_NEW_TURN) resolving = false;
		if(b.team < 0 || b.catching) return;
		if(m[0] == MSG_SELECT_EFFECTYN && b.hides && !b.toggling && !resolving) {
			const int duelist = CardDuelist(m + 2);
			if(duelist >= 0 && TeamIndex(m[6]) == b.team) {
				if(duelist == b.type % size) ++own_effects;
				else {
					++foreign_effects; std::printf("  bot %d was asked whether to use the card of teammate %d (place %d %d %d)\n", b.id, duelist, m[6], m[7], m[8]);
				}
			}
		}
		if(m[0] == MSG_CHAINING) b.started_by = TeamIndex(m[15]) == b.team ? said_yes[b.team] : -1;
		else if(m[0] == MSG_CHAINED || (m[0] == MSG_TEAM_UNDO && m[1] == TEAM_UNDO_RESET)) b.started_by = -1;
		else if((m[0] == MSG_SELECT_CARD || m[0] == MSG_SELECT_OPTION) && b.started_by >= 0 && TeamIndex(m[1]) == b.team) {
			if(b.id == b.started_by) ++own_choices;
			else if(b.hides && !b.toggling) { ++foreign_choices; std::printf("  bot %d was asked %d for an effect bot %d started\n", b.id, m[0], b.started_by); }
		}
	}
	int said_yes[4]{ -1, -1, -1, -1 };
	bool resolving{ false };
	int own_choices{}, foreign_choices{}, own_effects{}, foreign_effects{};
	void CheckOwn(const Bot& b, const uint8_t* m, size_t len) {
		if(!b.hides || b.toggling || m[0] != MSG_SELECT_CHAIN || len < 16) return;
		uint32_t n; std::memcpy(&n, m + 12, 4);
		bool mine = !n;
		for(uint32_t i = 0; i < n; ++i) {
			const uint8_t* place = m + 16 + i * 23 + 4;
			uint32_t seq, code; std::memcpy(&seq, place + 2, 4); std::memcpy(&code, place - 4, 4);
			// Cannot tell from here (or the hand has changed since we were last told about it)
			if(place[1] != LOCATION_HAND || seq >= b.hand.size() || b.hand[seq].second != code) return;
			mine = mine || b.hand[seq].first == b.type % size;
		}
		if(n) ++(mine ? own_chains : foreign_chains);
		if(!mine) { std::printf("  bot %d duelist %d, prompt %d, options:", b.id, b.type % size, prompts); for(size_t i = 0; i < len; ++i) std::printf(" %d", m[i]); std::printf(" / hand:"); for(auto& c : b.hand) std::printf(" %d:%u", c.first, c.second); std::printf("\n"); }
	}
	void Game_(Bot& b, const uint8_t* m, size_t len) {
		++b.seen[m[0]];
		if(m[0] != MSG_UPDATE_DATA && m[0] != MSG_UPDATE_CARD) { b.heard.push_back({ GetTickCount(), m[0], len > 1 ? m[1] : 0 }); if(b.heard.size() > 24) b.heard.pop_front(); }
		CheckOwn(b, m, len);
		CheckStarted(b, m);
		switch(m[0]) {
		case MSG_TEAM_INFO:
			b.hides = partner_off && b.team >= 0 && b.id % size == size - 1;
			return;
		case MSG_TEAM_PROMPT_WAIT:
			++waits;
			if(b.toggling) --b.toggling;
			else if(partner_off && rng() % 10 == 0) {
				// While waiting: switch to ON (the open prompt arrives) and back to OFF (it goes away again)
				for(const uint8_t show : { uint8_t{ 1 }, uint8_t{ 0 } }) b.Send(CTOS_TEAM_PROMPT_PREF, &show, 1);
				++toggles; b.toggling = 3;
			}
			return;
		case MSG_TEAM_TAKEOVER: ++takeovers; return;
		case MSG_UPDATE_DATA: {
			if(m[2] == LOCATION_REMOVED && (b.team < 0 || TeamIndex(m[1]) != b.team)) {
				uint32_t code = 0, position = 0;
				for(size_t at = 7; at + 6 <= len;) {
					uint16_t part; std::memcpy(&part, m + at, 2); at += 2;
					uint32_t flag; std::memcpy(&flag, m + at, 4);
					if(flag == QUERY_CODE) std::memcpy(&code, m + at + 4, 4);
					if(flag == QUERY_POSITION) std::memcpy(&position, m + at + 4, 4);
					if(flag == QUERY_END) { if(position & POS_FACEDOWN) { ++face_down_checked; if(code) ++leaks; } code = position = 0; }
					at += part;
				}
				return;
			}
			if(b.team < 0 || TeamIndex(m[1]) != b.team || m[2] != LOCATION_HAND) return;
			b.hand.clear();
			uint8_t whose = 0xff; uint32_t code = 0;
			for(size_t at = 7; at + 2 <= len;) {
				uint16_t part; std::memcpy(&part, m + at, 2); at += 2;
				if(part < 4) { b.hand.emplace_back(uint8_t{ 0xff }, 0u); continue; }
				uint32_t flag; std::memcpy(&flag, m + at, 4);
				if(flag == QUERY_DUELIST) whose = m[at + 4];
				if(flag == QUERY_CODE) std::memcpy(&code, m + at + 4, 4);
				if(flag == QUERY_END) { b.hand.emplace_back(whose, code); whose = 0xff; code = 0; }
				at += part;
			}
			return;
		}
		case MSG_NEW_TURN: if(!b.catching && b.id == Seats()) std::fill(std::begin(clock), std::end(clock), 9999); return;
		case MSG_START: {
			++b.starts;
			if(!b.catching && b.id == Seats()) std::fill(std::begin(clock), std::end(clock), 9999);
			const uint8_t who = m[1];
			b.team = who & 0xf;
			if(teams > 2 && b.id < Seats() && order_pick >= 0) {
				uint8_t order[4]{}; UnpackTeamOrder(static_cast<uint8_t>(order_pick), order, teams);
				if(b.team >= teams || order[b.team] != b.type / size)
					Fail("team " + std::to_string(b.type / size + 1) + " is number " + std::to_string(b.team + 1) + " in the turn order, which was not picked");
				if(b.order_heard != order_pick) Fail("a player was not told the turn order before the duel");
			}
			if(b.id == Seats()) b.team = -1;
			else if(teams > 2 && !(who & 0x20) ) Fail("start message without the three-team mark: " + std::to_string(who));
			return;
		}
		case MSG_DRAW: {
			if(b.team < 0 || TeamIndex(m[1]) == b.team) return;
			uint32_t n; std::memcpy(&n, m + 2, 4);
			for(uint32_t i = 0; i < n; ++i) {
				uint32_t code, pos; std::memcpy(&code, m + 6 + i * 8, 4); std::memcpy(&pos, m + 10 + i * 8, 4);
				if(code && !(pos & POS_FACEUP)) ++leaks;
			}
			return;
		}
		case MSG_SHUFFLE_HAND: {
			if(b.team < 0 || TeamIndex(m[1]) == b.team) return;
			for(size_t i = 6; i + 4 <= len; i += 4) { uint32_t c; std::memcpy(&c, m + i, 4); if(c) ++leaks; }
			return;
		}
		case MSG_WIN: b.over = true; b.winner = m[1]; return;
		case 239: if(m[2] && b.id == Seats()) ++tokens; return;
		case 240: if(b.id == Seats()) { team_out[TeamIndex(m[1])] = true; if(!b.catching) ++outs; } return;
		case MSG_TEAM_PROMPT_TAKEN: ++b.taken; b.prompt.clear(); b.held = false; b.Send(CTOS_TEAM_SYNC); return;
		case MSG_TEAM_UNDO:
			if(m[1] == TEAM_UNDO_ASK && stalled != -1) { stalled = m[2]; return; }
			if(m[1] == TEAM_UNDO_ASK) { const uint8_t yes = rng() % 100 < 85 ? 1 : 2; b.Send(CTOS_TEAM_UNDO, &yes, 1); }
			else if(m[1] == TEAM_UNDO_REJECTED && b.id == Seats()) ++undos_rejected;
			else if(m[1] == TEAM_UNDO_NOTHING && !b.prompt.empty()) { answer(b.prompt.data(), teams, rng, 0, b.out); Answer(b); }
			else if(m[1] == TEAM_UNDO_RESET) { if(b.id == Seats()) std::fill(std::begin(team_out), std::end(team_out), false); ++b.resets; b.prompt.clear(); if(b.id == Seats()) { ++undos_done; if(left) ++undone_after_leaving; } }
			return;
		case MSG_RETRY: b.over = true; b.winner = -3; if(!rejected) { rejected = true; ++retries; std::printf("  five answers rejected\n"); for(auto& h : history) std::printf("    %s\n", h.c_str()); } return; // five bad answers in a row: the host calls a draw
		default: break;
		}
		if(b.catching || b.team < 0 || !answer(m, teams, rng, 0, b.out)) return;
		// A team that gave up leaves it to the next one to declare a card
		if(TeamIndex(m[1]) != b.team && !(surrendering && m[0] == MSG_ANNOUNCE_CARD)) { Fail("prompt " + std::to_string(m[0]) + " for team " + std::to_string(m[1]) + " sent to team " + std::to_string(b.team)); return; }
		const std::vector<uint8_t> now(m, m + len);
		if(now == b.prompt) { if(++b.tries > 400) { Fail("stuck on message " + std::to_string(m[0])); b.gone = true; return; } answer(m, teams, rng, b.tries, b.out); }
		else { b.tries = 0; b.prompt = now; ++prompts; }
		if(quit_midway && !surrendering && teams > 2 && prompts > 40) {
			static const uint8_t choosing[] = { MSG_SELECT_UNSELECT_CARD, MSG_SELECT_TRIBUTE, MSG_SELECT_SUM, MSG_SELECT_COUNTER, MSG_ANNOUNCE_RACE, MSG_ANNOUNCE_ATTRIB };
			if(std::find(std::begin(choosing), std::end(choosing), m[0]) != std::end(choosing)) {
				std::printf("  team %d gives up at question %d\n", b.team, m[0]);
				surrendering = true; b.Send(CTOS_SURRENDER); return;
			}
		}
		if(may_answer && !may_answer(b, m)) { b.held = true; return; }
		// Once in a while an undo instead of an answer
		if((m[0] == MSG_SELECT_IDLECMD || m[0] == MSG_SELECT_BATTLECMD) && prompts < limit && (just_gone || rng() % (out_and_gone ? 4 : 15) == 0)) { const uint8_t ask = 0; b.Send(CTOS_TEAM_UNDO, &ask, 1); ++undos_asked; just_gone = false; return; }
		Answer(b);
	}
	// The opponents never answer an undo request: the clock of the team that asked keeps running
	void StalledUndo() {
		stalled = -2; limit = 1 << 30;
		if(!Until([&] { return stalled >= 0 || bots[0].over; }, 20000, "an undo request") || stalled < 0) { std::printf("  no undo was asked\n"); return; }
		const auto start = std::chrono::steady_clock::now();
		const int asker = stalled;
		Until([&] { return bots[0].over || team_out[asker]; }, 20000, "the clock to run out");
		const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
		std::printf("  the clock ran out after %d ms\n", static_cast<int>(took));
		// The limit and the five seconds of grace the host adds, at one tick a second
		if(took > (time_limit + 8) * 1000) Fail("the clock did not run while the opponents decided");
		if(bots[0].over && TeamIndex(static_cast<uint8_t>(bots[0].winner)) == asker) Fail("the team without time won");
	}
	// Everybody sees the same roll; the highest one wins, and only teams that share it roll again
	void Dice(Bot& b, const uint8_t* d, size_t len) {
		const std::vector<uint8_t> packet(d, d + len);
		if(++b.rolls > rolls) { // the first one to hear of this roll
			rolls = b.rolls; dice_seen = packet; order_pick = -1;
			const int rounds = d[1];
			if(d[0] != teams || rounds < 1 || len != 3u + rounds * teams) { Fail("malformed dice message"); return; }
			std::vector<bool> in(teams, true);
			for(int r = 0; r < rounds; ++r) {
				const uint8_t* roll = d + 2 + r * teams;
				int best = 0, count = 0;
				for(int t = 0; t < teams; ++t) { if(in[t] ? roll[t] < 1 || roll[t] > 6 : roll[t] != 0) Fail("wrong roll " + std::to_string(roll[t]) + " in round " + std::to_string(r + 1)); best = std::max<int>(best, roll[t]); }
				for(int t = 0; t < teams; ++t) { in[t] = roll[t] == best; count += in[t]; }
				if((count == 1) != (r == rounds - 1)) Fail("the roll ended at the wrong time");
			}
			dice_winner = d[len - 1];
			if(dice_winner >= teams || !in[dice_winner]) Fail("the wrong team won the roll");
			std::printf("  dice:"); for(int i = 0; i < rounds * teams; ++i) std::printf("%s%d", i % teams ? " " : i ? " | " : " ", d[2 + i]); std::printf(" -> team %d picks\n", dice_winner + 1);
		} else if(packet != dice_seen) Fail("players saw different dice");
	}
	void Packet(Bot& b, const uint8_t* p, size_t len) {
		const uint8_t* d = p + 1;
		switch(p[0]) {
		case STOC_GAME_MSG: Game_(b, d, len - 1); break;
		case STOC_TYPE_CHANGE: b.type = d[0] & 0xf; break;
		case STOC_TIME_LIMIT: {
			// An undo gives no time back: within a turn a clock only runs down
			if(b.id != Seats()) break;
			STOC_TimeLimit t; std::memcpy(&t, d, sizeof(t));
			auto& left_now = clock[TeamIndex(t.player)];
			if(t.left_time > left_now) Fail("team " + std::to_string(t.player) + " got time back: " + std::to_string(left_now) + " to " + std::to_string(t.left_time) + " seconds");
			left_now = t.left_time;
			break;
		}
		case STOC_CATCHUP: b.catching = d[0] != 0; break;
		case STOC_ERROR_MSG: ++b.errors; Fail("bot " + std::to_string(b.id) + " got error " + std::to_string(d[0]) + " code " + std::to_string(len >= 9 ? *reinterpret_cast<const uint32_t*>(d + 4) : 0)); break;
		case STOC_REMATCH: b.rematch = true; break;
		case STOC_SELECT_HAND: { CTOS_HandResult r{ static_cast<uint8_t>(1 + rng() % 3) }; b.Send(CTOS_HAND_RESULT, &r, sizeof(r)); break; }
		case STOC_TEAM_DICE: Dice(b, d, len - 1); break;
		case STOC_TP_RESULT: b.order_heard = d[0]; break;
		case STOC_SELECT_TP: {
			if(teams > 2) {
				const int lobby_team = b.type / size;
				if(lobby_team != dice_winner) Fail("team " + std::to_string(lobby_team + 1) + " may pick, but team " + std::to_string(dice_winner + 1) + " won the roll");
				if(client_picks && !dice_winner) break;
				const uint8_t bad = 0; // the same team in every place: must be ignored
				b.Send(CTOS_TP_RESULT, &bad, 1);
				uint8_t order[4]{ 0, 1, 2, 3 };
				std::shuffle(order, order + teams, rng);
				CTOS_TPResult r{ PackTeamOrder(order, teams) };
				if(order_pick < 0) { order_pick = r.res; std::printf("  order:"); for(int i = 0; i < teams; ++i) std::printf(" %d", order[i] + 1); std::printf("\n"); }
				else r.res = static_cast<uint8_t>(order_pick); // teammates agree, so that it does not matter who is first
				b.Send(CTOS_TP_RESULT, &r, sizeof(r)); break;
			}
			CTOS_TPResult r{ static_cast<uint8_t>(rng() % 2) }; b.Send(CTOS_TP_RESULT, &r, sizeof(r)); break; }
		default: break;
		}
	}
	// Reads whatever arrived; false when nothing did
	std::atomic<DWORD>* beat{ nullptr }; // the time of the last sign of life
	bool Pump() {
		if(beat) *beat = GetTickCount();
		bool any = false;
		for(auto& b : bots) {
			if(!b.open) continue;
			char buf[65536];
			for(;;) {
				const int n = ::recv(b.s, buf, sizeof(buf), 0);
				if(n > 0) { b.in.insert(b.in.end(), buf, buf + n); any = true; if(n == sizeof(buf)) continue; }
				else if(n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) { b.Close(); any = true; }
				break;
			}
			size_t at = 0;
			while(b.in.size() - at >= 2) {
				uint16_t l; std::memcpy(&l, &b.in[at], 2);
				if(b.in.size() - at < l + 2u) break;
				const std::vector<uint8_t> packet(b.in.begin() + at + 2, b.in.begin() + at + 2 + l);
				at += l + 2u;
				Packet(b, packet.data(), packet.size());
			}
			b.in.erase(b.in.begin(), b.in.begin() + at);
		}
		return any;
	}
	template<typename F> bool Until(F done, int ms, const char* what) {
		auto last = std::chrono::steady_clock::now();
		const auto begin = last; bool told = false;
		while(!done()) {
			if(!told && std::chrono::steady_clock::now() - begin > std::chrono::seconds(75)) {
				told = true; Fail(std::string("75 seconds were not enough for ") + what); std::printf("  %d prompts\n", prompts);
				for(auto& h : history) std::printf("    %s\n", h.substr(0, 200).c_str());
				for(auto& b : bots) { std::printf("    bot %d team %d open %d over %d held %d prompt %d, heard:", b.id, b.team, b.open, b.over, b.held, b.prompt.empty() ? -1 : b.prompt[0]); for(auto& m : b.heard) std::printf(" %d(%d)-%.1fs", m.message, m.first, (GetTickCount() - m.at) / 1000.0); std::printf("\n"); }
				PrintThreads();
			}
			if(Pump()) { last = std::chrono::steady_clock::now(); continue; }
			if(std::chrono::steady_clock::now() - last > std::chrono::milliseconds(ms)) { Fail(std::string("nothing happened while waiting for ") + what); return false; }
			Sleep(1);
		}
		return true;
	}
	bool Open(uint16_t port) {
		static constexpr ClientVersion version{ EXPAND_VERSION(CLIENT_VERSION) };
		for(size_t i = 0; i < bots.size(); ++i) {
			auto& b = bots[i]; b.id = static_cast<int>(i);
			if(!b.Connect(port)) { Fail("cannot connect"); return false; }
			if(i == 0) {
				CTOS_CreateGame g{};
				const uint64_t flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY;
				g.info.rule = 4; g.info.duel_rule = 5; g.info.no_check_deck_content = 1; g.info.team_count = static_cast<uint8_t>(teams > 2 ? teams : 0); g.info.undo_ask = UndoAsk();
				g.info.start_lp = StartLP(); g.info.start_hand = 5; g.info.draw_count = 1; g.info.time_limit = static_cast<uint16_t>(time_limit);
				g.info.duel_flag_low = static_cast<uint32_t>(flags); g.info.duel_flag_high = static_cast<uint32_t>(flags >> 32);
				g.info.handshake = SERVER_HANDSHAKE; g.info.version = version; g.info.team1 = g.info.team2 = size; g.info.best_of = 1;
				g.info.sizes = { { 40, 60 }, { 0, 15 }, { 0, 15 } };
				b.Send(CTOS_CREATE_GAME, &g, sizeof(g));
			} else {
				CTOS_JoinGame j{}; j.version = PRO_VERSION; j.version2 = version;
				b.Send(CTOS_JOIN_GAME, &j, sizeof(j));
			}
			if(!Until([&] { return b.type >= 0; }, 5000, "a seat")) return false;
			const int want = i < static_cast<size_t>(Seats()) ? static_cast<int>(i) : teams > 2 ? 15 : 7;
			if(b.type != want) Fail("bot " + std::to_string(i) + " got seat " + std::to_string(b.type) + ", expected " + std::to_string(want));
		}
		// Seats can be swapped: the last duelist watches and comes back
		auto& last = bots[Seats() - 1];
		last.type = -1; last.Send(CTOS_HS_TOOBSERVER);
		if(!Until([&] { return last.type >= 0; }, 5000, "the spectator seat")) return false;
		last.type = -1; last.Send(CTOS_HS_TODUELIST);
		if(!Until([&] { return last.type >= 0; }, 5000, "the seat again")) return false;
		if(last.type != Seats() - 1) Fail("came back to seat " + std::to_string(last.type));
		Ready();
		return true;
	}
	void Ready() {
		for(int i = 0; i < Seats(); ++i) { Deck(bots[i]); bots[i].Send(CTOS_HS_READY); }
		if(partner_off) for(int i = size - 1; i < Seats(); i += size) { const uint8_t show = 0; bots[i].Send(CTOS_TEAM_PROMPT_PREF, &show, 1); }
		// The host only starts once everybody's "ready" has been handled
		for(int i = 0; i < 50; ++i) { Pump(); Sleep(2); }
		bots[0].Send(CTOS_HS_START);
	}
	// `keep`: this many teams stay in besides the last one; the players of `spared` do not go
	void OutAndGone(int& next_out, int keep, int spared = 0) {
		if(next_out > keep && prompts > 80 * (teams - next_out)) {
			if(next_out != spared && seed % 4 > 2) for(int i = 1; i < Seats(); ++i) if(bots[i].open && bots[i].team == next_out) { bots[i].Send(CTOS_SURRENDER); surrendering = true; break; }
			--next_out;
		}
		for(int i = 1; i < Seats(); ++i) if(bots[i].open && bots[i].team != spared && bots[i].team >= 0 && team_out[bots[i].team] && !bots[i].catching) { bots[i].Close(); left = just_gone = true; }
	}
	bool Play(int leaver) {
		for(auto& b : bots) { b.over = false; b.rematch = false; b.winner = -1; b.prompt.clear(); }
		prompts = 0; rejected = false; surrendering = false; waiting_out = -1;
		std::fill(std::begin(team_out), std::end(team_out), false);
		const int before = bots[0].starts;
		int next_out = teams - 1; // team that gives up next, once the duel has gone on for long enough
		if(!Until([&] { return bots[0].starts > before; }, 8000, "the duel to start")) return false;
		std::vector<int> per_team(teams);
		for(int i = 0; i < Seats(); ++i) if(bots[i].team >= 0 && bots[i].team < teams) ++per_team[bots[i].team];
		for(int t = 0; t < teams; ++t) if(per_team[t] != size) Fail("team " + std::to_string(t) + " has " + std::to_string(per_team[t]) + " duelists");
		auto last_action = std::chrono::steady_clock::now();
		const bool ok = Until([&] {
			if(leaver >= 0 && prompts > 60 && bots[leaver].open) { bots[leaver].Close(); left = true; }
			if(out_and_gone) OutAndGone(next_out, 1);
			// The teams give up one after the other; each has to be seen going out before the next one does
			if(prompts > limit && next_out > 0) {
				const bool gone = waiting_out >= 0 && team_out[waiting_out];
				if(waiting_out >= 0 && !gone && std::chrono::steady_clock::now() - last_action > std::chrono::seconds(8)) { Fail("team " + std::to_string(waiting_out) + " gave up but never went out"); waiting_out = -1; }
				if(waiting_out < 0 || gone) {
					while(next_out > 0 && team_out[next_out]) --next_out;
					if(next_out > 0) {
						last_action = std::chrono::steady_clock::now();
						for(int i = 0; i < Seats(); ++i) if(bots[i].open && bots[i].team == next_out) { bots[i].Send(CTOS_SURRENDER); break; }
						waiting_out = next_out--; surrendering = true;
					}
				}
			}
			for(auto& b : bots) if(b.open && !b.over) return false;
			return true;
		}, 20000, "the duel to end");
		int win = -2;
		for(auto& b : bots) if(b.over) { if(win == -2) win = b.winner; else if(teams > 2 && win != b.winner) Fail("clients saw different winners"); }
		std::printf("  duel: %d prompts, %d retries, %d tokens, %d teams out%s, won by %d; undo asked %d, done %d, refused %d; %d hidden cards shown\n",
		            prompts, retries, tokens, outs, surrendering ? " (gave up)" : "", win, undos_asked, undos_done, undos_rejected, leaks);
		if(leaks) Fail("hidden cards were sent to another team");
		if(partner_off) {
			std::printf("  Partner: OFF: waited %d times, %d windows with something of their own, %d with only a teammate's cards, %d offered after 30 s, switched %d times\n", waits, own_chains, foreign_chains, takeovers, toggles);
			if(foreign_chains > takeovers) Fail("a duelist with Partner: OFF was asked about a teammate's cards");
			std::printf("  choices for effects somebody said yes to: %d seen by that duelist, %d by a teammate with Partner: OFF\n", own_choices, foreign_choices);
			std::printf("  use this effect: asked %d times about the duelist's own card, %d about a teammate's\n", own_effects, foreign_effects);
			if(foreign_effects > takeovers) Fail("a duelist with Partner: OFF was asked whether to use a teammate's card");
			if(foreign_choices > takeovers) Fail("a duelist with Partner: OFF had to choose for an effect their teammate used");
			if(!waits && size > 1) Fail("Partner: OFF never hid anything");
		}
		std::fflush(stdout);
		if(!ok) for(auto& b : bots) std::printf("    bot %d seat %d team %d open %d over %d prompt %d resets %d\n", b.id, b.type, b.team, b.open, b.over, b.prompt.empty() ? -1 : b.prompt[0], b.resets);
		return ok;
	}
};

static void LoadPools(const std::string& root) {
	std::ifstream in(root + "/tests/bin/cards.txt");
	for(std::string line; std::getline(in, line);) {
		std::istringstream s(line); char pool; uint32_t code, alias, type, x; int32_t v;
		s >> pool >> code >> alias >> type >> x >> x >> x >> v >> v >> x >> x >> x;
		card_type[code] = type;
		if(pool == 'M' || pool == 'S') main_pool.push_back(code);
		if(pool == 'S') staples.push_back(code);
		if(pool == 'E') extra_pool.push_back(code);
		if(pool != 'T') while(s >> x) by_set[x & 0xfff].push_back(code);
	}
}

#endif
