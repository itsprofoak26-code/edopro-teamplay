// Droll & Lock Bird with its real script, 2 against 2: who is hit?
// Team 0 (duelists A and B) adds cards from the Deck in different ways with a monster on the field;
// team 1's duelist 1 answers with Droll from the hand. Afterwards a probe counts whose Deck cards can
// still be added to the hand.
// Usage: teamplay_droll_test.exe <ocgcore.dll>, from the workspace (reads the card scripts)
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>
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
using QueryLocation_t = void* (*)(OCG_Duel, uint32_t*, const OCG_QueryInfo*);
using LoadScript_t = int (*)(OCG_Duel, const char*, uint32_t, const char*);

static CreateDuel_t pCreateDuel; static DestroyDuel_t pDestroyDuel; static NewCard_t pNewCard;
static StartDuel_t pStartDuel; static Process_t pProcess; static GetMessage_t pGetMessage;
static SetResponse_t pSetResponse; static QueryLocation_t pQueryLocation; static LoadScript_t pLoadScript;

using SetActor_t = void (*)(OCG_Duel, uint8_t, uint8_t);
static SetActor_t pSetActor; // missing in engines before one-duelist locks
static int failures = 0;
#define CHECK(cond, ...) do { if(!(cond)) { ++failures; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } } while(0)


#include <fstream>
#include <sstream>
#include <string>

// Effects of the field monster (3050), by description:
//   1 A adds a card    2 B adds a card    3 A adds a card, then it is sent to the GY
//   4 A adds a card, then B adds one      5 both at once   9 probe
static const char USER_SCRIPT[] = R"lua(
function c3050.initial_effect(c)
	local function ign(d,op)
		local e=Effect.CreateEffect(c)
		e:SetDescription(d) e:SetType(EFFECT_TYPE_IGNITION) e:SetRange(LOCATION_MZONE)
		e:SetOperation(op) c:RegisterEffect(e)
	end
	local function top(tp,code) return Duel.GetMatchingGroup(Card.IsCode,tp,LOCATION_DECK,0,nil,code):GetFirst() end
	local function add(tp,code) local tc=top(tp,code) Duel.SendtoHand(tc,nil,REASON_EFFECT) return tc end
	ign(1,function(e,tp) add(tp,1001) end)
	ign(2,function(e,tp) add(tp,1002) end)
	ign(3,function(e,tp) local tc=add(tp,1001) Duel.SendtoGrave(tc,REASON_EFFECT+REASON_DISCARD) end)
	ign(4,function(e,tp) add(tp,1001) Duel.BreakEffect() add(tp,1002) end)
	ign(5,function(e,tp) Duel.SendtoHand(Group.FromCards(top(tp,1001),top(tp,1002)),nil,REASON_EFFECT) end)
	ign(9,function(e,tp)
		local g=Duel.GetFieldGroup(tp,LOCATION_DECK,0):Filter(Card.IsAbleToHand,nil)
		local h=Duel.GetFieldGroup(tp,0,LOCATION_DECK):Filter(Card.IsAbleToHand,nil)
		Debug.Message('probe '..g:FilterCount(Card.IsCode,nil,1001)..' '..g:FilterCount(Card.IsCode,nil,1002)..' '..h:FilterCount(Card.IsCode,nil,2001)..' '..h:FilterCount(Card.IsCode,nil,2002))
	end)
end
)lua";
static int probe[4];
static void card_reader(void*, uint32_t code, OCG_CardData* data) {
	std::memset(data, 0, sizeof(*data));
	static uint16_t no_setcodes[1] = { 0 };
	data->code = code; data->setcodes = no_setcodes;
	data->type = code >= 3000 ? (TYPE_MONSTER | TYPE_EFFECT) : (TYPE_MONSTER | TYPE_NORMAL);
	data->level = 4; data->attribute = ATTRIBUTE_EARTH; data->race = RACE_WARRIOR; data->attack = data->defense = 1000;
}
static void card_reader_done(void*, OCG_CardData*) {}
static int script_reader(void*, OCG_Duel duel, const char* name) {
	if(std::strstr(name, "c3050.lua")) return pLoadScript(duel, USER_SCRIPT, sizeof(USER_SCRIPT) - 1, name);
	for(const char* dir : { "CardScripts/", "CardScripts/official/" }) {
		std::ifstream in(std::string(dir) + name, std::ios::binary);
		if(!in) continue;
		std::stringstream text; text << in.rdbuf();
		const auto t = text.str();
		return pLoadScript(duel, t.data(), static_cast<uint32_t>(t.size()), name);
	}
	return 0;
}
static void log_handler(void*, const char* str, int type) {
	if(type == OCG_LOG_TYPE_ERROR) { std::printf("  [core error] %s\n", str); ++failures; }
	std::sscanf(str, "probe %d %d %d %d", &probe[0], &probe[1], &probe[2], &probe[3]);
}

struct Result { int a, b, droller, partner; bool asked = false; uint8_t padlocks[2] = { 0, 0 }; bool ok = false; };
// Uses effect `desc`, answers with Droll, and probes. If asked whom Droll hits: option `pick`
static Result Play(uint32_t desc, int pick) {
	Result r{};
	OCG_DuelOptions o{};
	o.seed[0] = 9; o.seed[1] = 10; o.seed[2] = 11; o.seed[3] = 12;
	o.flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY | DUEL_PSEUDO_SHUFFLE; o.team1 = { 8000, 5, 1 }; o.team2 = { 8000, 5, 1 };
	o.cardReader = card_reader; o.cardReaderDone = card_reader_done; o.scriptReader = script_reader; o.logHandler = log_handler;
	OCG_Duel duel = nullptr;
	pCreateDuel(&duel, &o);
	for(const char* name : { "constant.lua", "utility.lua" }) if(!script_reader(nullptr, duel, name)) { std::printf("cannot load %s\n", name); ++failures; return r; }
	OCG_NewCardInfo ci{};
	ci.pos = POS_FACEDOWN_DEFENSE; ci.loc = LOCATION_DECK;
	for(uint8_t t = 0; t < 2; ++t) for(uint8_t d = 0; d < 2; ++d) {
		ci.team = ci.con = t; ci.duelist = d; ci.code = 1000 * (t + 1) + 1 + d;
		for(int i = 0; i < 20; ++i) pNewCard(duel, &ci);
	}
	// On top of duelist 1's Deck, so it is in the opening hand (only duelist 0 can start with cards in hand)
	ci.team = ci.con = 1; ci.duelist = 1; ci.code = 94145021; pNewCard(duel, &ci);
	ci.team = ci.con = 0; ci.duelist = 0; ci.loc = LOCATION_MZONE; ci.pos = POS_FACEUP_ATTACK; ci.code = 3050; pNewCard(duel, &ci);
	pStartDuel(duel);
	std::fill(std::begin(probe), std::end(probe), -1);
	bool used = false, drolled = false;
	auto answer = [&](int32_t v) { pSetResponse(duel, &v, sizeof(v)); };
	for(int guard = 0; guard < 3000; ++guard) {
		const int status = pProcess(duel);
		uint32_t len = 0;
		auto* p = static_cast<const uint8_t*>(pGetMessage(duel, &len));
		const uint8_t* end = p + len;
		while(p < end) {
			uint32_t mlen; std::memcpy(&mlen, p, 4); p += 4;
			const uint8_t* m = p; p += mlen;
			const uint8_t* d = m + 1;
			auto u32 = [&d] { uint32_t v; std::memcpy(&v, d, 4); d += 4; return v; };
			switch(m[0]) {
			case 238: if(d[2] && d[3] && d[0] < 2 && d[1] < 2) r.padlocks[d[0]] |= 1 << d[1]; break;
			case MSG_SELECT_IDLECMD: {
				if(probe[0] >= 0) {
					r.a = probe[0]; r.b = probe[1]; r.partner = probe[2]; r.droller = probe[3]; r.ok = drolled;
					pDestroyDuel(duel); return r;
				}
				++d;
				for(uint32_t n = u32(); n; --n) d += 10;
				for(uint32_t n = u32(); n; --n) d += 10;
				for(uint32_t n = u32(); n; --n) d += 7;
				for(uint32_t n = u32(); n; --n) d += 10;
				for(uint32_t n = u32(); n; --n) d += 10;
				const uint32_t n = u32(), want = used ? 9 : desc;
				int32_t found = -1;
				for(uint32_t i = 0; i < n; ++i) { d += 10; uint64_t text; std::memcpy(&text, d, 8); d += 9; if(text == want) found = static_cast<int32_t>(i); }
				if(found < 0) { std::printf("  FAIL: effect %u is not usable\n", want); ++failures; pDestroyDuel(duel); return r; }
				used = true;
				if(pSetActor) pSetActor(duel, 0, 0);
				answer((found << 16) | 5);
				break;
			}
			case MSG_SELECT_CHAIN: {
				uint32_t count; std::memcpy(&count, d + 11, 4);
				if(d[0] == 1 && count && !drolled) {
					drolled = true;
					// Both teammates added a card one after the other: Droll is offered once for each, by name
					std::vector<uint64_t> texts;
					for(uint32_t i = 0; i < count; ++i) { uint64_t text; std::memcpy(&text, d + 15 + i * 23 + 14, 8); texts.push_back(text); }
					r.asked = count > 1;
					if(r.asked) CHECK(count == 2 && texts[0] == TEAM_EVENT_OPTION(0, 0) && texts[1] == TEAM_EVENT_OPTION(0, 1), "the two options must name A, then B");
					if(pSetActor) pSetActor(duel, 1, 1);
					answer(r.asked ? pick : 0);
				}
				else answer(d[2] ? 0 : -1);
				break;
			}
			case MSG_RETRY: case MSG_WIN: std::printf("  FAIL: message %u\n", m[0]); ++failures; pDestroyDuel(duel); return r;
			default:
				if(m[0] >= MSG_SELECT_EFFECTYN && m[0] <= MSG_SELECT_UNSELECT_CARD) { std::printf("  FAIL: unhandled prompt %u\n", m[0]); ++failures; pDestroyDuel(duel); return r; }
			}
		}
		if(status == OCG_DUEL_STATUS_END) break;
	}
	pDestroyDuel(duel);
	return r;
}
static void Expect(const char* what, uint32_t desc, bool a_hit, bool b_hit, bool asked = false, int pick = 0) {
	const auto r = Play(desc, pick);
	std::printf("  %s: Deck cards that can still be added: A %d, B %d; Droll's user %d, their teammate %d; padlocks %d/%d\n", what, r.a, r.b, r.droller, r.partner, r.padlocks[0], r.padlocks[1]);
	CHECK(r.ok, "%s: Droll was not used", what);
	CHECK((r.a == 0) == a_hit && (r.b == 0) == b_hit, "%s: hit A %d B %d, want A %d B %d", what, r.a == 0, r.b == 0, a_hit, b_hit);
	CHECK(r.droller == 0 && r.partner > 0, "%s: Droll's user must be locked too, but not their teammate", what);
	CHECK(r.asked == asked, "%s: Droll's user was %sasked whom it hits", what, r.asked ? "" : "not ");
	CHECK(r.padlocks[0] == (a_hit ? 1 : 0) + (b_hit ? 2 : 0) && r.padlocks[1] == 2, "%s: the padlocks don't show who is hit", what);
}

int main(int argc, char** argv) {
	const char* dll = argc > 1 ? argv[1] : "ocgcore.dll";
	HMODULE lib = LoadLibraryA(dll);
	if(!lib) { std::printf("cannot load %s\n", dll); return 2; }
#define LOAD(var, name) var = reinterpret_cast<decltype(var)>(GetProcAddress(lib, name)); if(!var) { std::printf("missing %s\n", name); return 2; }
	LOAD(pCreateDuel, "OCG_CreateDuel"); LOAD(pDestroyDuel, "OCG_DestroyDuel"); LOAD(pNewCard, "OCG_DuelNewCard");
	LOAD(pStartDuel, "OCG_StartDuel"); LOAD(pProcess, "OCG_DuelProcess"); LOAD(pGetMessage, "OCG_DuelGetMessage");
	LOAD(pSetResponse, "OCG_DuelSetResponse"); LOAD(pLoadScript, "OCG_LoadScript");
	pSetActor = reinterpret_cast<SetActor_t>(GetProcAddress(lib, "OCG_DuelSetTeamActor"));
	Expect("A added", 1, true, false);
	Expect("B added (A's teammate)", 2, false, true);
	Expect("A added, and the card is in the GY already", 3, true, false);
	Expect("A added, then B: pick A", 4, true, false, true, 0);
	Expect("A added, then B: pick B", 4, false, true, true, 1);
	Expect("both added at once", 5, true, true);
	std::printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
	return failures ? 1 : 0;
}
