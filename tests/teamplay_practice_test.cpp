// Headless test of 3-duelist teams and the empty practice team (team play, 3 vs 0).
// Team 0 has three duelists with 20-card Decks; team 1 has no cards at all.
//   start   each of the three duelists draws an opening hand of 5; the empty team draws nothing
//   turn 2  the empty team's turn: it draws nothing and does not lose by deck-out (we pass it)
//   turn 3  each duelist draws 1. A forced trigger on team 0's field mills 2 as a cost: the duelist
//           choice must offer all three duelists (we pick the third), and only their Deck is milled.
//           Its operation deals 10000 damage to the empty team, which must not lose.
//   turn 4  reached without anyone winning.
// Build/run: see tests/run_core_test.ps1
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <vector>
#include "ocgapi_types.h"
#include "ocgapi_constants.h"

using CreateDuel_t = int (*)(OCG_Duel*, const OCG_DuelOptions*);
using DestroyDuel_t = void (*)(OCG_Duel);
using NewCard_t = void (*)(OCG_Duel, const OCG_NewCardInfo*);
using StartDuel_t = void (*)(OCG_Duel);
using Process_t = int (*)(OCG_Duel);
using GetMessage_t = void* (*)(OCG_Duel, uint32_t*);
using SetResponse_t = void (*)(OCG_Duel, const void*, uint32_t);
using QueryCount_t = uint32_t (*)(OCG_Duel, uint8_t, uint32_t);
using QueryLocation_t = void* (*)(OCG_Duel, uint32_t*, const OCG_QueryInfo*);
using LoadScript_t = int (*)(OCG_Duel, const char*, uint32_t, const char*);

static CreateDuel_t pCreateDuel; static DestroyDuel_t pDestroyDuel; static NewCard_t pNewCard;
static StartDuel_t pStartDuel; static Process_t pProcess; static GetMessage_t pGetMessage;
static SetResponse_t pSetResponse; static QueryCount_t pQueryCount; static QueryLocation_t pQueryLocation;
static LoadScript_t pLoadScript;

static int failures = 0;
#define CHECK(cond, ...) do { if(!(cond)) { ++failures; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } } while(0)

// Forced trigger in the Standby Phase of turn 3 (EFFECT_TYPE_FIELD 0x2 + TRIGGER_F 0x200,
// EVENT_PHASE+PHASE_STANDBY 0x1002, range MZONE 0x4): mill 2 as a cost (REASON_COST 0x80),
// then 10000 damage to the opponent (REASON_EFFECT 0x40).
static const char MILL_SCRIPT[] =
	"function c3001.initial_effect(c)\n"
	"	local e=Effect.CreateEffect(c)\n"
	"	e:SetType(0x2+0x200)\n"
	"	e:SetCode(0x1002)\n"
	"	e:SetRange(0x4)\n"
	"	e:SetCountLimit(1)\n"
	"	e:SetCondition(function() return Duel.GetTurnCount()==3 end)\n"
	"	e:SetCost(function(e,tp,eg,ep,ev,re,r,rp,chk) if chk==0 then return true end Duel.DiscardDeck(tp,2,0x80) end)\n"
	"	e:SetOperation(function(e,tp) Duel.Damage(1-tp,10000,0x40) end)\n"
	"	c:RegisterEffect(e)\n"
	"end\n";

static void card_reader(void*, uint32_t code, OCG_CardData* data) {
	std::memset(data, 0, sizeof(*data));
	static uint16_t no_setcodes[1] = { 0 };
	data->code = code;
	data->setcodes = no_setcodes;
	data->type = code >= 3000 ? (TYPE_MONSTER | TYPE_EFFECT) : (TYPE_MONSTER | TYPE_NORMAL);
	data->level = 4;
	data->attribute = ATTRIBUTE_EARTH;
	data->race = RACE_WARRIOR;
	data->attack = 1000;
	data->defense = 1000;
}
static void card_reader_done(void*, OCG_CardData*) {}
static int script_reader(void*, OCG_Duel duel, const char* name) {
	if(std::strstr(name, "c3001.lua"))
		return pLoadScript(duel, MILL_SCRIPT, static_cast<uint32_t>(sizeof(MILL_SCRIPT) - 1), name);
	return 0;
}
static void log_handler(void*, const char* str, int type) {
	if(type == OCG_LOG_TYPE_ERROR)
		std::printf("  [core error] %s\n", str);
}

// Count cards in a location per duelist (up to 3) using QUERY_DUELIST
static void by_duelist(OCG_Duel duel, uint8_t team, uint32_t loc, uint32_t out[3]) {
	out[0] = out[1] = out[2] = 0;
	OCG_QueryInfo qi{};
	qi.flags = QUERY_DUELIST;
	qi.con = team;
	qi.loc = loc;
	uint32_t len = 0;
	auto* buf = static_cast<const uint8_t*>(pQueryLocation(duel, &len, &qi));
	const uint8_t* p = buf + 4;
	const uint8_t* end = buf + len;
	while(p < end) {
		uint16_t size; std::memcpy(&size, p, 2); p += 2;
		if(size == 0) continue;
		uint32_t flag; std::memcpy(&flag, p, 4);
		if(flag == QUERY_DUELIST && p[4] < 3)
			++out[p[4]];
		p += size;
	}
}

int main(int argc, char** argv) {
	const char* dll = argc > 1 ? argv[1] : "ocgcore.dll";
	HMODULE lib = LoadLibraryA(dll);
	if(!lib) { std::printf("cannot load %s\n", dll); return 2; }
#define LOAD(var, name) var = reinterpret_cast<decltype(var)>(GetProcAddress(lib, name)); if(!var) { std::printf("missing %s\n", name); return 2; }
	LOAD(pCreateDuel, "OCG_CreateDuel"); LOAD(pDestroyDuel, "OCG_DestroyDuel"); LOAD(pNewCard, "OCG_DuelNewCard");
	LOAD(pStartDuel, "OCG_StartDuel"); LOAD(pProcess, "OCG_DuelProcess"); LOAD(pGetMessage, "OCG_DuelGetMessage");
	LOAD(pSetResponse, "OCG_DuelSetResponse"); LOAD(pQueryCount, "OCG_DuelQueryCount"); LOAD(pQueryLocation, "OCG_DuelQueryLocation");
	LOAD(pLoadScript, "OCG_LoadScript");

	OCG_DuelOptions opts{};
	opts.seed[0] = 9; opts.seed[1] = 10; opts.seed[2] = 11; opts.seed[3] = 12;
	opts.flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY;
	opts.team1 = { 8000, 5, 1 };
	opts.team2 = { 8000, 5, 1 };
	opts.cardReader = card_reader; opts.cardReaderDone = card_reader_done;
	opts.scriptReader = script_reader; opts.logHandler = log_handler;
	OCG_Duel duel = nullptr;
	if(pCreateDuel(&duel, &opts) != OCG_DUEL_CREATION_SUCCESS) { std::printf("create failed\n"); return 2; }
	// Team 0: three duelists, 20 cards each. Team 1: nothing (an empty practice team).
	for(uint8_t d = 0; d < 3; ++d) {
		OCG_NewCardInfo ci{};
		ci.team = 0; ci.con = 0; ci.duelist = d; ci.loc = LOCATION_DECK; ci.pos = POS_FACEDOWN_DEFENSE;
		ci.code = 1001 + d;
		for(int i = 0; i < 20; ++i)
			pNewCard(duel, &ci);
	}
	{
		OCG_NewCardInfo ci{};
		ci.team = 0; ci.con = 0; ci.duelist = 0; ci.loc = LOCATION_MZONE; ci.seq = 0; ci.pos = POS_FACEUP_ATTACK;
		ci.code = 3001;
		pNewCard(duel, &ci);
	}
	pStartDuel(duel);

	int turn = 0;
	bool won = false, done = false;
	bool checked_start = false, checked_turn2 = false, checked_turn3 = false;
	int choice_options = -1;
	int guard = 0;
	while(!done && ++guard < 10000) {
		const int status = pProcess(duel);
		uint32_t len = 0;
		auto* buf = static_cast<const uint8_t*>(pGetMessage(duel, &len));
		const uint8_t* p = buf;
		const uint8_t* end = buf + len;
		bool responded = false;
		while(p < end && !done) {
			uint32_t mlen; std::memcpy(&mlen, p, 4); p += 4;
			const uint8_t* m = p; p += mlen;
			const uint8_t msg = m[0];
			const uint8_t* d = m + 1;
			switch(msg) {
			case MSG_NEW_TURN:
				++turn;
				if(turn == 4)
					done = true;
				break;
			case MSG_WIN:
				won = true;
				std::printf("  MSG_WIN on turn %d (player %u, reason %u)\n", turn, d[0], d[1]);
				done = true;
				break;
			case MSG_SELECT_IDLECMD: {
				const uint8_t team = d[0];
				uint32_t h[3], k[3];
				by_duelist(duel, 0, LOCATION_HAND, h);
				by_duelist(duel, 0, LOCATION_DECK, k);
				if(turn == 1 && !checked_start) {
					std::printf("  start: team 0 hands %u/%u/%u, Decks %u/%u/%u; team 1 hand %u, Deck %u\n",
					            h[0], h[1], h[2], k[0], k[1], k[2], pQueryCount(duel, 1, LOCATION_HAND), pQueryCount(duel, 1, LOCATION_DECK));
					CHECK(h[0] == 5 && h[1] == 5 && h[2] == 5 && k[0] == 15 && k[1] == 15 && k[2] == 15,
					      "each of the three duelists should open with 5 (want hands 5/5/5, Decks 15/15/15)");
					CHECK(pQueryCount(duel, 1, LOCATION_HAND) == 0 && pQueryCount(duel, 1, LOCATION_DECK) == 0, "the empty team should have no cards");
					checked_start = true;
				}
				if(turn == 2 && team == 1 && !checked_turn2) {
					std::printf("  turn 2: the empty team's action menu came up (it drew nothing and did not lose)\n");
					checked_turn2 = true;
				}
				if(turn == 3 && team == 0 && !checked_turn3) {
					uint32_t g = pQueryCount(duel, 0, LOCATION_GRAVE);
					uint32_t lp_dummy = 0; (void)lp_dummy;
					std::printf("  turn 3: hands %u/%u/%u, Decks %u/%u/%u, GY %u, duelist choice offered %d options\n",
					            h[0], h[1], h[2], k[0], k[1], k[2], g, choice_options);
					CHECK(h[0] == 6 && h[1] == 6 && h[2] == 6, "each duelist should draw 1 (want hands 6/6/6)");
					CHECK(k[0] == 14 && k[1] == 14 && k[2] == 12 && g == 2, "the mill cost should use the third duelist's Deck (want Decks 14/14/12, GY 2)");
					CHECK(choice_options == 3, "the duelist choice should offer all three duelists (got %d)", choice_options);
					checked_turn3 = true;
				}
				int32_t resp = 7; // go to End Phase
				pSetResponse(duel, &resp, sizeof(resp));
				responded = true;
				break;
			}
			case MSG_SELECT_BATTLECMD: { int32_t resp = 3; pSetResponse(duel, &resp, sizeof(resp)); responded = true; break; }
			case MSG_SELECT_CHAIN: { int32_t resp = d[2] ? 0 : -1; pSetResponse(duel, &resp, sizeof(resp)); responded = true; break; }
			case MSG_SELECT_OPTION: {
				const uint8_t cnt = d[1];
				uint64_t o0 = 0; std::memcpy(&o0, d + 2, 8);
				const bool is_choice = o0 == TEAM_DUELIST_OPTION(0, 0);
				CHECK(is_choice, "unexpected option prompt on turn %d", turn);
				choice_options = cnt;
				const int32_t resp = 2; // the third duelist
				pSetResponse(duel, &resp, sizeof(resp));
				responded = true;
				break;
			}
			case MSG_SELECT_CARD: {
				uint32_t mn; std::memcpy(&mn, d + 2, 4);
				std::vector<uint32_t> resp = { 0u, mn };
				for(uint32_t i = 0; i < mn; ++i) resp.push_back(i);
				pSetResponse(duel, resp.data(), static_cast<uint32_t>(resp.size() * 4));
				responded = true;
				break;
			}
			case MSG_RETRY:
				CHECK(false, "the engine rejected an answer on turn %d", turn);
				done = true;
				break;
			default:
				break;
			}
		}
		if(status == OCG_DUEL_STATUS_END)
			done = true;
		else if(status == OCG_DUEL_STATUS_AWAITING && !responded && !done) {
			std::printf("  unanswered prompt on turn %d\n", turn);
			done = true;
		}
	}
	CHECK(!won, "nobody should win: the empty team never loses (deck-out or 10000 damage)");
	CHECK(turn == 4, "the duel should reach turn 4 (got to %d)", turn);
	CHECK(checked_start && checked_turn2 && checked_turn3, "not every scenario ran (start, turn 2, turn 3)");
	pDestroyDuel(duel);
	if(failures) {
		std::printf("FAILED (%d)\n", failures);
		return 1;
	}
	std::printf("PASSED\n");
	return 0;
}
