// Headless test of restrictions that lock one duelist ("you cannot Special Summon this turn, except...").
// Team 0 has duelists 0 and 1. One field monster (duelist 0's) has the effects under test; each duelist
// has an EARTH and a DARK monster in the Extra Deck, summoned by sending 1 usable monster from the field.
// The host tells the engine which duelist clicked (OCG_DuelSetTeamActor).
// Build/run: see tests/run_core_test.ps1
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


// Effects of the field monster (3020), by description:
//   1 lock: cannot Special Summon except DARK      2 lock: cannot activate monster effects
//   3 cost: did not Special Summon this turn; oath: cannot Special Summon this turn
//   4 cost: discard duelist 1's card (3021), then lock as in 1
//   5 battle restriction with a text: your monsters cannot attack directly this turn (as S:P Little Knight)
//   7 lock as in 1, then 5
//   8 usable while this monster can attack directly
static const char USER_SCRIPT[] = R"lua(
local function lock(c,tp,desc)
	local e1=Effect.CreateEffect(c)
	e1:SetDescription(desc)
	e1:SetType(0x2) e1:SetProperty(0x800) e1:SetCode(EFFECT_CANNOT_SPECIAL_SUMMON or 22)
	e1:SetTargetRange(1,0)
	e1:SetTarget(function(e,c) return not c:IsAttribute(0x20) end)
	e1:SetReset(0x40000200)
	Duel.RegisterEffect(e1,tp)
end
function c3020.initial_effect(c)
	local function ign(d,cost,op)
		local e=Effect.CreateEffect(c)
		e:SetDescription(d) e:SetType(0x40) e:SetRange(0x4)
		if cost then e:SetCost(cost) end
		e:SetOperation(op) c:RegisterEffect(e)
	end
	ign(1,nil,function(e,tp) lock(c,tp,77) end)
	ign(2,nil,function(e,tp)
		local e1=Effect.CreateEffect(c)
		e1:SetType(0x2) e1:SetProperty(0x800) e1:SetCode(6) e1:SetTargetRange(1,0)
		e1:SetValue(function(e,re,tp) return re:IsActiveType(0x1) end)
		e1:SetReset(0x40000200) Duel.RegisterEffect(e1,tp)
	end)
	ign(3,function(e,tp,eg,ep,ev,re,r,rp,chk)
		if chk==0 then return Duel.GetActivityCount(tp,3)==0 end
		local e1=Effect.CreateEffect(c)
		e1:SetType(0x2) e1:SetProperty(0x800+0x80000) e1:SetCode(22) e1:SetTargetRange(1,0)
		e1:SetReset(0x40000200) Duel.RegisterEffect(e1,tp)
	end,function() end)
	ign(4,function(e,tp,eg,ep,ev,re,r,rp,chk)
		local g=Duel.GetMatchingGroup(Card.IsCode,tp,0x2,0,nil,1002)
		if chk==0 then return #g>0 end
		Duel.SendtoGrave(g:GetFirst(),0x80+0x4000)
	end,function(e,tp) lock(c,tp,77) end)
	local function direct(tp)
		local e1=Effect.CreateEffect(c)
		e1:SetType(0x2) e1:SetCode(73) e1:SetTargetRange(0x4,0)
		e1:SetReset(0x40000200) Duel.RegisterEffect(e1,tp)
	end
	local function text(tp,desc)
		local e1=Effect.CreateEffect(c)
		e1:SetDescription(desc) e1:SetProperty(0x800+0x4000000) e1:SetTargetRange(1,0)
		e1:SetReset(0x40000200) Duel.RegisterEffect(e1,tp)
	end
	ign(5,nil,function(e,tp) direct(tp) text(tp,78) end)
	ign(7,nil,function(e,tp) lock(c,tp,77) direct(tp) text(tp,78) end)
	ign(8,function(e,tp,eg,ep,ev,re,r,rp,chk)
		if chk==0 then return not e:GetHandler():IsHasEffect(73) end
	end,function() end)
end
)lua";
// Extra Deck monsters: send 1 monster you control that can be used as material for it
static const char EXTRA_SCRIPT[] = R"lua(
local function f(c,fc,tp) return c:IsCanBeFusionMaterial(fc,0x43000000,tp) end
function cXXXX.initial_effect(c)
	c:EnableReviveLimit()
	local e=Effect.CreateEffect(c)
	e:SetType(0x2) e:SetCode(34) e:SetProperty(0x40000+0x400) e:SetRange(0x40)
	e:SetCondition(function(e,c) if c==nil then return true end
		return Duel.IsExistingMatchingCard(f,c:GetControler(),0x4,0,1,nil,c,c:GetControler()) end)
	e:SetOperation(function(e,tp,eg,ep,ev,re,r,rp,c)
		local g=Duel.GetMatchingGroup(f,tp,0x4,0,nil,c,tp)
		Duel.SendtoGrave(g:GetFirst(),0x8+0x40000) end)
	e:SetValue(0x43000000)
	c:RegisterEffect(e)
end
)lua";

static void card_reader(void*, uint32_t code, OCG_CardData* data) {
	std::memset(data, 0, sizeof(*data));
	static uint16_t no_setcodes[1] = { 0 };
	data->code = code;
	data->setcodes = no_setcodes;
	data->type = code >= 4000 ? (TYPE_MONSTER | TYPE_EFFECT | TYPE_FUSION) : code >= 3000 ? (TYPE_MONSTER | TYPE_EFFECT) : (TYPE_MONSTER | TYPE_NORMAL);
	data->level = 4;
	data->attribute = (code == 4011 || code == 4021) ? ATTRIBUTE_DARK : ATTRIBUTE_EARTH;
	data->race = RACE_WARRIOR;
	data->attack = 1000;
	data->defense = 1000;
}
static void card_reader_done(void*, OCG_CardData*) {}
static int script_reader(void*, OCG_Duel duel, const char* name) {
	if(std::strstr(name, "c3020.lua"))
		return pLoadScript(duel, USER_SCRIPT, sizeof(USER_SCRIPT) - 1, name);
	for(const char* code : { "4010", "4011", "4020", "4021" }) {
		if(std::strstr(name, code)) {
			std::string s(EXTRA_SCRIPT);
			s.replace(s.find("XXXX"), 4, code);
			return pLoadScript(duel, s.c_str(), static_cast<uint32_t>(s.size()), name);
		}
	}
	return 0;
}
static void log_handler(void*, const char* str, int type) {
	if(type == OCG_LOG_TYPE_ERROR) {
		std::printf("  [core error] %s\n", str);
		++failures;
	}
}

struct Menu {
	std::vector<uint32_t> summons;   // Extra Deck codes that can be Special Summoned
	std::vector<uint32_t> effects;   // descriptions of usable effects
	bool can(uint32_t code) const { return std::find(summons.begin(), summons.end(), code) != summons.end(); }
	bool use(uint32_t desc) const { return std::find(effects.begin(), effects.end(), desc) != effects.end(); }
};
struct Game {
	OCG_Duel duel = nullptr;
	int texts[3] = { 0, 0, 0 };      // texts of restrictions, per duelist of team 0
	int direct = 0;                  // "direct attacks" announced for the whole team 0
	int locks[3] = { 0, 0, 0 };      // restrictions announced per duelist of team 0
	int turn = 0;
	explicit Game(bool two_monsters = false) {
		OCG_DuelOptions opts{};
		opts.seed[0] = 9; opts.seed[1] = 10; opts.seed[2] = 11; opts.seed[3] = 12;
		opts.flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY;
		opts.team1 = { 8000, 5, 1 };
		opts.team2 = { 8000, 5, 1 };
		opts.cardReader = card_reader; opts.cardReaderDone = card_reader_done;
		opts.scriptReader = script_reader; opts.logHandler = log_handler;
		pCreateDuel(&duel, &opts);
		OCG_NewCardInfo ci{};
		ci.pos = POS_FACEDOWN_DEFENSE;
		for(uint8_t t = 0; t < 2; ++t)
			for(uint8_t d = 0; d < 2; ++d) {
				ci.team = ci.con = t; ci.duelist = d; ci.loc = LOCATION_DECK; ci.code = 1000 * (t + 1) + 1 + d;
				for(int i = 0; i < 20; ++i) pNewCard(duel, &ci);
			}
		ci.team = ci.con = 0; ci.loc = LOCATION_EXTRA;
		for(uint32_t code : { 4010u, 4011u, 4020u, 4021u }) {
			ci.code = code; ci.duelist = code >= 4020 ? 1 : 0;
			pNewCard(duel, &ci);
		}
		ci.duelist = 0; ci.loc = LOCATION_MZONE; ci.seq = 0; ci.pos = POS_FACEUP_ATTACK; ci.code = 3020;
		pNewCard(duel, &ci);
		if(two_monsters) { ci.seq = 1; pNewCard(duel, &ci); }
		pStartDuel(duel);
	}
	~Game() { pDestroyDuel(duel); }
	void answer(int32_t v) { pSetResponse(duel, &v, sizeof(v)); }
	void actor(uint8_t d) { if(pSetActor) pSetActor(duel, 0, d); }
	// Runs until team 0's main menu (or the start of turn 2), answering everything else
	Menu menu() {
		Menu out;
		for(int guard = 0; guard < 2000; ++guard) {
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
				case 238: // MSG_TEAM_LOCK
					if(d[0] == 0 && d[1] < 3 && d[3])
						locks[d[1]] += d[2] ? 1 : -1;
					else if(d[0] == 0 && d[1] < 3)
						texts[d[1]] += d[2] ? 1 : -1;
					else if(d[0] == 0 && d[1] == 0xff && (d[3] & 0x7f) == 25)
						direct += d[2] ? 1 : -1;
					break;
				case MSG_NEW_TURN: if(++turn == 2) return out; break;
				case MSG_SELECT_IDLECMD: {
					++d;
					for(uint32_t n = u32(); n; --n) d += 10;
					for(uint32_t n = u32(); n; --n) { out.summons.push_back(u32()); d += 6; }
					for(uint32_t n = u32(); n; --n) d += 7;
					for(uint32_t n = u32(); n; --n) d += 10;
					for(uint32_t n = u32(); n; --n) d += 10;
					for(uint32_t n = u32(); n; --n) { d += 10; uint64_t desc; std::memcpy(&desc, d, 8); d += 9; out.effects.push_back(static_cast<uint32_t>(desc)); }
					return out;
				}
				case MSG_SELECT_CHAIN: answer(d[2] ? 0 : -1); break;
				case MSG_SELECT_POSITION: answer(POS_FACEUP_ATTACK); break;
				case MSG_SELECT_PLACE: {
					uint32_t free; std::memcpy(&free, d + 2, 4);
					uint8_t r[3] = { d[0], LOCATION_MZONE, 0 };
					while(r[2] < 7 && ((free >> r[2]) & 1)) ++r[2];
					pSetResponse(duel, r, 3);
					break;
				}
				case MSG_RETRY: std::printf("  FAIL: engine rejected an answer\n"); ++failures; return out;
				default:
					if(m[0] >= MSG_SELECT_EFFECTYN && m[0] <= MSG_SELECT_UNSELECT_CARD && m[0] != MSG_SELECT_CHAIN) {
						std::printf("  FAIL: unhandled prompt %u\n", m[0]); ++failures; return out;
					}
				}
			}
			if(status == OCG_DUEL_STATUS_END) break;
		}
		std::printf("  FAIL: no menu reached\n"); ++failures;
		return out;
	}
	// Duelist d picks from the menu
	Menu use(const Menu& m, uint32_t desc, uint8_t d) {
		const auto it = std::find(m.effects.begin(), m.effects.end(), desc);
		if(it == m.effects.end()) { std::printf("  FAIL: effect %u is not usable\n", desc); ++failures; return m; }
		actor(d); answer(static_cast<int32_t>((it - m.effects.begin()) << 16) | 5); return menu();
	}
	Menu summon(const Menu& m, uint32_t code, uint8_t d) {
		const auto it = std::find(m.summons.begin(), m.summons.end(), code);
		if(it == m.summons.end()) { std::printf("  FAIL: %u cannot be summoned\n", code); ++failures; return m; }
		actor(d); answer(static_cast<int32_t>((it - m.summons.begin()) << 16) | 1); return menu();
	}
	void end_turn() { answer(7); menu(); }
};
static void expect(const char* what, const Menu& m, bool a_earth, bool a_dark, bool b_earth, bool b_dark) {
	std::printf("  %s: A earth %d dark %d, B earth %d dark %d\n", what, m.can(4010), m.can(4011), m.can(4020), m.can(4021));
	CHECK(m.can(4010) == a_earth && m.can(4011) == a_dark && m.can(4020) == b_earth && m.can(4021) == b_dark,
	      "%s: want %d %d %d %d", what, a_earth, a_dark, b_earth, b_dark);
}

int main(int argc, char** argv) {
	const char* dll = argc > 1 ? argv[1] : "ocgcore.dll";
	HMODULE lib = LoadLibraryA(dll);
	if(!lib) { std::printf("cannot load %s\n", dll); return 2; }
#define LOAD(var, name) var = reinterpret_cast<decltype(var)>(GetProcAddress(lib, name)); if(!var) { std::printf("missing %s\n", name); return 2; }
	LOAD(pCreateDuel, "OCG_CreateDuel"); LOAD(pDestroyDuel, "OCG_DestroyDuel"); LOAD(pNewCard, "OCG_DuelNewCard");
	LOAD(pStartDuel, "OCG_StartDuel"); LOAD(pProcess, "OCG_DuelProcess"); LOAD(pGetMessage, "OCG_DuelGetMessage");
	LOAD(pSetResponse, "OCG_DuelSetResponse"); LOAD(pQueryLocation, "OCG_DuelQueryLocation");
	LOAD(pLoadScript, "OCG_LoadScript");

	pSetActor = reinterpret_cast<SetActor_t>(GetProcAddress(lib, "OCG_DuelSetTeamActor"));

	{
		Game g;
		auto m = g.menu();
		expect("no lock", m, true, true, true, true);
		// A (duelist 0) locks themselves to DARK. The only monster on the field is A's, so B can use it
		// for a DARK monster but not for an EARTH one.
		m = g.use(m, 1, 0);
		expect("A locked, A's monster on the field", m, false, true, false, true);
		CHECK(g.locks[0] == 1 && g.locks[1] == 0, "the lock must be announced for A only (%d/%d)", g.locks[0], g.locks[1]);
		// B summons a DARK monster with A's locked monster: the new monster is B's and free
		m = g.summon(m, 4021, 1);
		CHECK(m.can(4020), "B's new monster must be free of A's lock: B's EARTH monster should be summonable with it");
		CHECK(!m.can(4010), "A's own EARTH monster must stay locked");
		g.end_turn();
		CHECK(g.locks[0] == 0, "the lock must be announced as over at the end of the turn");
	}
	{
		// B summons from A's Extra Deck: the monster belongs to B, the duelist who summoned it
		Game g;
		auto m = g.use(g.menu(), 1, 0);
		m = g.summon(m, 4011, 1);
		CHECK(m.can(4020), "a monster B summoned from A's Extra Deck must be B's");
	}
	{
		// The same summon made by A stays A's, so it is still locked for B
		Game g;
		auto m = g.use(g.menu(), 1, 0);
		m = g.summon(m, 4011, 0);
		CHECK(!m.can(4020), "a monster A summoned while locked must stay locked");
	}
	{
		// B uses A's monster's effect: B is the one locked
		Game g;
		auto m = g.use(g.menu(), 1, 1);
		expect("B locked, A's monster on the field", m, true, true, false, true);
		CHECK(g.locks[0] == 0 && g.locks[1] == 1, "the lock must be announced for B only (%d/%d)", g.locks[0], g.locks[1]);
	}
	{
		Game a, b;
		CHECK(!a.use(a.menu(), 2, 0).use(1), "A cannot activate monster effects: A's monster must not be usable");
		CHECK(b.use(b.menu(), 2, 1).use(1), "B cannot activate monster effects: A's monster must stay usable");
	}
	{
		// "Cannot Special Summon the turn you activate this": B's summon does not stop A, and only A is locked
		Game g;
		auto m = g.use(g.menu(), 3, 0);
		expect("A used 'no Special Summon this turn'", m, false, false, false, false);
		CHECK(g.locks[0] == 1 && g.locks[1] == 0, "only A must be locked by the activation limit");
	}
	{
		// ... and it only looks at what A summoned this turn, not at B's summons
		Game b(true), a(true);
		CHECK(b.summon(b.menu(), 4021, 1).use(3), "B's Special Summon must not stop A from using the card");
		CHECK(!a.summon(a.menu(), 4011, 0).use(3), "A's own Special Summon must stop A from using the card");
	}
	{
		// B pays with a card from their hand: both are locked
		Game g;
		auto m = g.use(g.menu(), 4, 0);
		CHECK(g.locks[0] == 1 && g.locks[1] == 1, "a teammate who helps pay must share the lock (%d/%d)", g.locks[0], g.locks[1]);
		expect("A locked, B helped pay", m, false, true, false, true);
	}
	const uint32_t desc = 5;
	for(uint8_t user : { 0, 1 }) {
		// "Your monsters cannot attack directly": the whole team, whoever used the card
		Game g;
		auto m = g.menu();
		CHECK(m.use(8), "nothing stops direct attacks yet");
		m = g.use(m, desc, user);
		CHECK(!m.use(8), "effect %u used by %c must stop A's monster from attacking directly", desc, 'A' + user);
		CHECK(!g.locks[0] && !g.locks[1] && !g.texts[0] && !g.texts[1], "effect %u: no duelist is singled out (%d %d, %d %d)", desc, g.locks[0], g.locks[1], g.texts[0], g.texts[1]);
		CHECK(g.direct == 1, "effect %u: announced for the team (%d)", desc, g.direct);
		g.end_turn();
		CHECK(g.direct == 0, "effect %u: announced as over (%d)", desc, g.direct);
	}
	{
		Game g;
		auto m = g.use(g.menu(), 7, 1);
		expect("B locked, and no direct attacks for the team", m, true, true, false, true);
		CHECK(!m.use(8), "no direct attacks for A's monster either");
		CHECK(g.locks[1] == 1 && !g.texts[0] && !g.texts[1], "only the summon restriction is B's alone (%d, %d)", g.locks[1], g.texts[1]);
	}
	std::printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
	return failures ? 1 : 0;
}
