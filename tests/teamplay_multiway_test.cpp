// Headless test of the 3-way and 4-way rules: teams A, B, C (and D) = 8, 9, 10 (and 11) of two duelists.
// Turn order, first attacks, battle tokens, response order, elimination, and which opponents a card affects.
// Build/run: see tests/run_core_test.ps1
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include "ocgapi_types.h"
#include "ocgapi_constants.h"

static int (*pCreateDuel)(OCG_Duel*, const OCG_DuelOptions*);
static void (*pDestroyDuel)(OCG_Duel);
static void (*pNewCard)(OCG_Duel, const OCG_NewCardInfo*);
static void (*pStartDuel)(OCG_Duel);
static int (*pProcess)(OCG_Duel);
static void* (*pGetMessage)(OCG_Duel, uint32_t*);
static void (*pSetResponse)(OCG_Duel, const void*, uint32_t);
static int (*pLoadScript)(OCG_Duel, const char*, uint32_t, const char*);
static uint32_t (*pQueryCount)(OCG_Duel, uint8_t, uint32_t);
static int (*pSetTeamCount)(OCG_Duel, uint8_t);
static void (*pSetActor)(OCG_Duel, uint8_t, uint8_t);
static void* (*pQuery)(OCG_Duel, uint32_t*, const OCG_QueryInfo*);
static int failures = 0;
#define CHECK(cond, ...) do { if(!(cond)) { ++failures; std::printf("  FAIL: " __VA_ARGS__); std::printf("\n"); } } while(0)

// 3001: effects of the turn player, by description. 3002: a Quick Effect that does nothing.
// 3003: each time an opponent draws, 300 damage to "your opponent" (reactive).
static const char SCRIPT_3001[] = R"lua(
LOCATION_MZONE=0x4
local ANY=function() return true end
function c3001.initial_effect(c)
	local function ign(d,op,tg)
		local e=Effect.CreateEffect(c)
		e:SetDescription(d) e:SetType(0x40) e:SetRange(0x4)
		if tg then e:SetProperty(0x10) e:SetTarget(tg) end
		e:SetOperation(op) c:RegisterEffect(e)
	end
	ign(1,function(e,tp) Duel.Damage(1-tp,500,0x40) end)
	ign(2,function(e,tp) Duel.Damage(1-tp,8000,0x40) end)
	ign(3,function(e,tp) Duel.Damage(Duel.GetOpposingTeams(tp),8000,0x40) end)
	ign(4,function(e,tp) Duel.DiscardHand(1-tp,nil,1,1,0x4040) end)
	ign(5,function(e,tp) Duel.Destroy(Duel.GetMatchingGroup(ANY,tp,0,0x4,nil),0x40) end)
	ign(6,function(e,tp) Duel.Destroy(Duel.GetFirstTarget(),0x40) end,function(e,tp,eg,ep,ev,re,r,rp,chk,chkc)
		if chk==0 then return Duel.IsExistingTarget(ANY,tp,0,0x4,1,nil) end
		Duel.SelectTarget(tp,ANY,tp,0,0x4,1,1,nil)
	end)
	ign(7,function(e,tp) Duel.Recover(tp,100*Duel.GetFieldGroupCount(tp,0,0x2),0x40) end)
	ign(8,function(e,tp) Duel.Draw(1-tp,1,0x40) end)
	-- "until the end of your opponent's next turn"
	ign(9,function(e,tp) Duel.RegisterFlagEffect(tp,77,0x60000200,0,1) end)
	ign(10,function(e,tp) Duel.Recover(tp,Duel.GetFlagEffect(8,77)>0 and 1 or 2,0x40) end)
	ign(11,function(e,tp) Duel.Destroy(Duel.GetMatchingGroup(ANY,tp,0x4,0x4,nil),0x40) end)
	-- "if your opponent controls more monsters than you"
	ign(13,function(e,tp) Duel.Recover(tp,Duel.GetFieldGroupCount(tp,0,LOCATION_MZONE)>Duel.GetFieldGroupCount(tp,LOCATION_MZONE,0) and 1 or 2,0x40) end)
	ign(14,function(e,tp) Duel.Recover(tp,Duel.GetLP(tp)<Duel.GetLP(1-tp) and 1 or 2,0x40) end)
	ign(12,function(e,tp) Duel.SelectDisableField(tp,1,0x4,0x4,0) end)
	ign(15,function(e,tp) Duel.SelectDisableField(tp,1,0x4,0x4,0,true) end)
	-- Cannot be paid for (needs a monster in the own GY), as the target check knows from the cost's label
	do local e=Effect.CreateEffect(c)
		e:SetDescription(19) e:SetType(0x40) e:SetRange(0x4)
		e:SetCost(function(e) e:SetLabel(1) return true end)
		e:SetTarget(function(e,tp,eg,ep,ev,re,r,rp,chk)
			if chk==0 then
				if e:GetLabel()==1 then e:SetLabel(0) return Duel.GetFieldGroupCount(tp,0x10,0)>0 end
				return true
			end
		end)
		e:SetOperation(function() end) c:RegisterEffect(e)
	end
	-- Cards sent from both duelists' Decks to the GY come back: to the hand; to the Deck and draw 1; to the Deck in any order
	local function back(d,n,op,info)
		local e=Effect.CreateEffect(c)
		e:SetDescription(d) e:SetType(0x40) e:SetRange(0x4)
		e:SetTarget(function(e,tp,eg,ep,ev,re,r,rp,chk)
			if chk==0 then return true end
			local g=Group.CreateGroup()
			for code=1000,1001 do
				local m=Duel.GetMatchingGroup(Card.IsCode,tp,0x1,0,nil,code)
				for i=1,n do local tc=m:GetFirst() m:RemoveCard(tc) g:AddCard(tc) end
			end
			Duel.SendtoGrave(g,0x40)
			g:KeepAlive() e:SetLabelObject(g)
			if info then Duel.SetOperationInfo(0,0x10000,nil,0,tp,1) end
		end)
		e:SetOperation(function(e,tp) op(tp,e:GetLabelObject()) end) c:RegisterEffect(e)
	end
	back(20,1,function(tp,g) Duel.SendtoHand(g,nil,0x40) end)
	back(21,1,function(tp,g) Duel.SendtoDeck(g,nil,0,0x40) Duel.Draw(tp,1,0x40) end,true)
	back(22,2,function(tp,g) Duel.SendtoDeck(g,nil,0,0x40) Duel.SortDecktop(tp,tp,4) end)
	-- Summons counted for Nibiru: 5 by the user; 3 by the user and 2 by the next team; 5 by each
	local function count(team,n) for i=1,n do Duel.RegisterFlagEffect(team,27204311,0x40000200,0,1) end end
	ign(16,function(e,tp) count(tp,5) end)
	-- A Graveyard to look at: 3 cards of each opponent's Deck, 1 of them banished
	ign(23,function(e,tp)
		for _,t in ipairs({Duel.GetOpposingTeams(tp)}) do
			local g=Duel.GetMatchingGroup(ANY,t,0x1,0,nil)
			for i=1,3 do local tc=g:GetFirst() g:RemoveCard(tc) if i<3 then Duel.SendtoGrave(tc,0x40) else Duel.Remove(tc,0x5,0x40) end end
		end
	end)
	-- "Special Summon 1 monster from either GY"
	ign(24,function(e,tp) Duel.SpecialSummon(Duel.GetFirstTarget(),0,tp,tp,false,false,0x1) end,function(e,tp,eg,ep,ev,re,r,rp,chk)
		local f=function(c) return c:IsType(1) and c:IsCanBeSpecialSummoned(e,0,tp,false,false) end
		if chk==0 then return Duel.IsExistingTarget(f,tp,0x10,0x10,1,nil) end
		Duel.SelectTarget(tp,f,tp,0x10,0x10,1,1,nil)
	end)
	ign(25,function(e,tp) Duel.Recover(tp,100*Duel.GetFieldGroupCount(tp,0,0x10)+Duel.GetFieldGroupCount(tp,0,0x20),0x40) end)
	-- A card of a team that is out goes back to its owner's hand
	ign(26,function(e,tp) Duel.SendtoHand(Duel.GetMatchingGroup(ANY,tp,0,0x10,nil),nil,0x40) end)
	ign(27,function(e,tp) local tc=Duel.GetMatchingGroup(ANY,tp,0x1,0,nil):GetFirst() Duel.SendtoHand(tc,nil,0x40) end)
	-- "Cards in the opponents' GYs cannot be banished"; and may B's monster zones be used?
	ign(29,function(e,tp)
		local e1=Effect.CreateEffect(e:GetHandler()) e1:SetType(0x2) e1:SetCode(22)
		e1:SetProperty(0x800) e1:SetTargetRange(0,1) e1:SetReset(0x40000200) Duel.RegisterEffect(e1,tp)
	end)
	ign(28,function(e,tp)
		local x=Effect.CreateEffect(c) x:SetType(0x2) x:SetCode(67) x:SetTargetRange(0,0x10) Duel.RegisterEffect(x,tp)
		Duel.Recover(tp,1+Duel.GetMatchingGroupCount(Card.IsAbleToRemove,tp,0,0x10,nil)+10*Duel.GetLocationCount(9,0x4),0x40)
	end)
	-- Only team C (10) has cards in its GY: "your opponent banishes 1 of them", "your opponent targets 1 card in
	-- their GY", "return your opponents' cards to their hand" and "to the top of their Deck in any order"
	local function fill(team,n)
		local g=Duel.GetMatchingGroup(ANY,team,0x1,0,nil)
		for i=1,n do local tc=g:GetFirst() g:RemoveCard(tc) Duel.SendtoGrave(tc,0x40) end
	end
	ign(30,function(e,tp) fill(10,2)
		local opp=1-tp
		Duel.Remove(Duel.GetMatchingGroup(ANY,tp,0,0x10,nil):FilterSelect(opp,Card.IsAbleToRemove,1,1,nil,opp),0x5,0x40)
	end)
	ign(31,function(e,tp) fill(10,2) Duel.SelectTarget(1-tp,ANY,1-tp,0x10,0,1,1,nil) end)
	ign(32,function(e,tp) fill(10,2) Duel.SendtoHand(Duel.GetMatchingGroup(ANY,tp,0,0x10,nil),1-tp,0x40) end)
	ign(33,function(e,tp) fill(10,2)
		Duel.SendtoDeck(Duel.GetMatchingGroup(ANY,tp,0,0x10,nil),1-tp,0,0x40)
		Duel.SortDecktop(tp,1-tp,2)
	end)
	-- One card of each teammate: to the top of the Deck in any order, and from there to the bottom
	ign(34,function(e,tp)
		local g=Group.CreateGroup()
		for code=1000,1001 do g:AddCard(Duel.GetMatchingGroup(Card.IsCode,tp,0x1,0,nil,code):GetFirst()) end
		Duel.SendtoGrave(g,0x40)
		Duel.SendtoDeck(g,nil,0,0x40)
		Duel.SortDecktop(tp,tp,2)
		for i=1,2 do
			local tc=Duel.GetDecktopGroup(tp,1):GetFirst()
			if g:IsContains(tc) then Duel.Recover(tp,77,0x40) end
			Duel.MoveSequence(tc,1)
		end
	end)
	ign(16,function(e,tp) count(tp,5) end)
	ign(17,function(e,tp) count(tp,3) count(9,2) end)
	ign(18,function(e,tp) count(tp,5) count(9,5) end)
end
)lua";
static const char SCRIPT_3002[] = R"lua(
function c3002.initial_effect(c)
	local e=Effect.CreateEffect(c)
	e:SetDescription(20) e:SetType(0x100) e:SetCode(1002) e:SetRange(0x4) e:SetCountLimit(1)
	e:SetCondition(function() return Duel.GetCurrentChain()>0 end)
	e:SetOperation(function() end) c:RegisterEffect(e)
end
)lua";
static const char SCRIPT_3003[] = R"lua(
function c3003.initial_effect(c)
	local e=Effect.CreateEffect(c)
	e:SetDescription(30) e:SetType(0x202) e:SetCode(1110) e:SetRange(0x4)
	e:SetCondition(function(e,tp,eg,ep) return ep==1-tp end)
	e:SetOperation(function(e,tp) Duel.Damage(1-tp,300,0x40) end) c:RegisterEffect(e)
end
)lua";
static const char SCRIPT_3004[] = R"lua(
function c3004.initial_effect(c)
	local e=Effect.CreateEffect(c)
	e:SetType(0x1) e:SetCode(74) c:RegisterEffect(e)
end
)lua";

static void card_reader(void*, uint32_t code, OCG_CardData* data) {
	static uint16_t no_setcodes[1] = { 0 };
	std::memset(data, 0, sizeof(*data));
	data->code = code;
	data->setcodes = no_setcodes;
	data->type = code == 15693423 ? TYPE_TRAP : code == 27204312 ? TYPE_MONSTER | TYPE_NORMAL | TYPE_TOKEN : TYPE_MONSTER | (code >= 3000 ? TYPE_EFFECT : TYPE_NORMAL);
	data->level = 4; data->attribute = ATTRIBUTE_EARTH; data->race = RACE_WARRIOR;
	data->attack = 1000; data->defense = 1000;
	if(code == 3006) data->type |= TYPE_FUSION;
	if(code == 29301450) { data->type |= TYPE_LINK; data->level = 2; data->link_marker = 0x28; data->defense = 0; } // S:P Little Knight
	if(code == 2000) { data->attribute = ATTRIBUTE_DARK; data->race = RACE_SPELLCASTER; }
	static const std::map<uint32_t, uint32_t> spells{ { 41350417, TYPE_SPELL | TYPE_QUICKPLAY }, { 31036355, TYPE_SPELL }, { 90359458, TYPE_SPELL }, { 69042950, TYPE_SPELL }, { 55144522, TYPE_SPELL }, { 95308449, TYPE_SPELL } };
	if(const auto it = spells.find(code); it != spells.end()) data->type = it->second;
}
static int script_reader(void*, OCG_Duel duel, const char* name) {
	for(const char* s : { SCRIPT_3001, SCRIPT_3002, SCRIPT_3003, SCRIPT_3004 }) {
		if(!std::strncmp(std::strstr(s, "function c3") + 9, name, 5))
			return pLoadScript(duel, s, static_cast<uint32_t>(std::strlen(s)), name);
	}
	for(const char* plain : { "c3005", "c3006" }) { // Effect Monsters without effects
		const std::string text = std::string("function ") + plain + ".initial_effect() end";
		if(!std::strncmp(plain, name, 5)) return pLoadScript(duel, text.data(), static_cast<uint32_t>(text.size()), name);
	}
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
}

struct Board { int team; uint32_t code; int seq = -1; uint32_t loc = LOCATION_MZONE; uint8_t duelist = 0; };
struct Game {
	OCG_Duel duel = nullptr;
	std::vector<std::string> log;   // everything that happened, teams as letters
	std::string asked;              // teams asked to respond, in order
	std::string refuses;            // teams that answer "no"
	std::map<char, int> conditions; // what restricts each team, as shown to the players
	int last_condition = 0;
	std::vector<uint32_t> effects;  // usable effects at the main menu
	std::vector<bool> attacks;      // attackers at the battle menu; can they attack directly
	uint8_t at = 0, player = 0;     // the prompt we stopped at
	bool bp = false;                // Battle Phase available
	std::vector<int> attack_options;
	int attack_team = -1;           // team to attack when asked
	std::map<int, int> responses;   // how many times a team still chains when it can
	uint32_t choices = 0;           // cards offered at the last card selection
	int winner = -1;
	int asked_options = 0, option_pick = 0; // choices other than a team to attack
	static char letter(int team) { return team >= 8 && team <= 11 ? static_cast<char>('A' + team - 8) : team == 0 || team == 1 ? static_cast<char>('A' + team) : '?'; }
	int teams;
	int base = 8;                   // the number of team A: 0 in a duel of two teams
	uint32_t summons = 0;           // monsters that can be Special Summoned at the main menu
	std::map<int, int> blocked; // zones not offered at the last zone selection, by team
	explicit Game(const std::vector<Board>& board, int deck_c = 40, int team_count = 3) : teams(team_count), base(team_count > 2 ? 8 : 0) {
		OCG_DuelOptions o{};
		o.seed[0] = 9; o.seed[1] = 10; o.seed[2] = 11; o.seed[3] = 12;
		o.flags = DUEL_MODE_MR5 | DUEL_TEAM_PLAY;
		o.team1 = { 8000, 5, 1 }; o.team2 = { 8000, 5, 1 };
		o.cardReader = card_reader; o.scriptReader = script_reader; o.logHandler = log_handler;
		pCreateDuel(&duel, &o);
		if(teams > 2) CHECK(pSetTeamCount(duel, static_cast<uint8_t>(teams)), "the duel must accept %d teams", teams);
		if(std::any_of(board.begin(), board.end(), [](const Board& b) { return b.code > 10000; })) // real cards
			for(const char* name : { "constant.lua", "utility.lua" }) CHECK(script_reader(nullptr, duel, name), "cannot load %s", name);
		OCG_NewCardInfo ci{};
		ci.pos = POS_FACEDOWN_DEFENSE; ci.loc = LOCATION_DECK;
		for(uint8_t t = 0; t < teams; ++t)
			for(uint8_t d = 0; d < 2; ++d) {
				ci.team = ci.con = t; ci.duelist = d; ci.code = 1000 + 10 * t + d;
				for(int i = 0; i < (t == 2 ? deck_c : 40); ++i) pNewCard(duel, &ci);
			}
		ci.duelist = 0; ci.loc = LOCATION_MZONE; ci.pos = POS_FACEUP_ATTACK;
		int seq[4] = {};
		for(auto& b : board) { ci.team = ci.con = static_cast<uint8_t>(b.team); ci.code = b.code; ci.duelist = b.duelist; ci.loc = b.loc; ci.pos = b.loc == LOCATION_MZONE ? POS_FACEUP_ATTACK : POS_FACEDOWN_DEFENSE; ci.seq = b.loc != LOCATION_MZONE ? 0 : b.seq >= 0 ? b.seq : seq[b.team]++; pNewCard(duel, &ci); }
		pStartDuel(duel);
		run();
	}
	~Game() { pDestroyDuel(duel); }
	void put(int32_t v) { pSetResponse(duel, &v, sizeof(v)); }
	void note(const char* f, int a, int b) { char s[80]; std::sprintf(s, f, a, b); log.push_back(s); }
	int count(const std::string& what) const { return static_cast<int>(std::count(log.begin(), log.end(), what)); }
	int cards(int team, uint32_t loc) const { return static_cast<int>(pQueryCount(duel, static_cast<uint8_t>(base + team), loc)); }
	// Cards of one duelist's Deck list (1000 + 10 * team + duelist) in each duelist's hand or Deck
	int held(int team, uint32_t loc, int holder, int from) const {
		int found = 0;
		const int all = cards(team, loc);
		for(int seq = 0; seq < all; ++seq) {
			OCG_QueryInfo q{}; q.flags = QUERY_CODE | QUERY_DUELIST; q.con = static_cast<uint8_t>(8 + team); q.loc = loc; q.seq = static_cast<uint32_t>(seq);
			uint32_t len = 0; const auto* p = static_cast<const uint8_t*>(pQuery(duel, &len, &q));
			int code = 0, duelist = -1;
			for(const auto* end = p + len; p + 6 <= end;) {
				uint16_t size; std::memcpy(&size, p, 2); uint32_t flag; std::memcpy(&flag, p + 2, 4);
				if(flag == QUERY_CODE) std::memcpy(&code, p + 6, 4);
				if(flag == QUERY_DUELIST) duelist = p[6];
				p += 2 + size;
			}
			found += code == 1000 + 10 * team + from && duelist == holder;
		}
		return found;
	}
	int attack_sum(int team) const {
		int sum = 0;
		for(uint32_t seq = 0; seq < 7; ++seq) {
			OCG_QueryInfo q{}; q.flags = QUERY_ATTACK; q.con = static_cast<uint8_t>(8 + team); q.loc = LOCATION_MZONE; q.seq = seq;
			uint32_t len = 0; const auto* p = static_cast<const uint8_t*>(pQuery(duel, &len, &q));
			int32_t atk = 0;
			if(len >= 10) { std::memcpy(&atk, p + 6, 4); sum += atk; } // size (2), flag (4), value (4)
		}
		return sum;
	}
	// Runs to the next main menu or battle menu
	void run() {
		at = 0; bp = false; effects.clear(); attacks.clear();
		for(int guard = 0; guard < 3000; ++guard) {
			const int status = pProcess(duel);
			uint32_t len = 0;
			auto* p = static_cast<const uint8_t*>(pGetMessage(duel, &len));
			std::vector<uint8_t> batch(p, p + len);
			for(size_t pos = 0; pos + 4 < batch.size();) {
				uint32_t mlen; std::memcpy(&mlen, &batch[pos], 4); pos += 4;
				const uint8_t* m = &batch[pos]; pos += mlen;
				const uint8_t* d = m + 1;
				auto u32 = [&d] { uint32_t v; std::memcpy(&v, d, 4); d += 4; return v; };
				switch(m[0]) {
				case MSG_NEW_TURN: note("turn %c", letter(d[0]), 0); break;
				case MSG_DAMAGE: { const int t = *d++; note("damage %c %d", letter(t), static_cast<int>(u32())); break; }
				case MSG_RECOVER: { const int t = *d++; note("recover %c %d", letter(t), static_cast<int>(u32())); break; }
				case MSG_DRAW: { const int t = *d++; note("draw %c %d", letter(t), static_cast<int>(u32())); break; }
				case MSG_TEAM_TOKEN: note(d[1] ? "token %c on" : "token %c off", letter(d[0]), 0); break;
				case MSG_TEAM_LOCK: if(d[1] == 0xff) { conditions[letter(d[0])] += d[2] ? 1 : -1; if(d[2]) last_condition = d[3]; } break;
				case MSG_TEAM_OUT: note("out %c %d", letter(d[0]), d[1]); break;
				case MSG_TEAM_ATTACK: note("attack %c on %c", letter(d[0]), letter(d[1])); break;
				case MSG_WIN: winner = d[0]; note("win %c", letter(d[0]), 0); return;
				case MSG_RETRY: std::printf("  FAIL: engine rejected an answer\n"); ++failures; return;
				case MSG_SELECT_IDLECMD: {
					at = m[0]; player = *d++;
					for(int i = 0; i < 5; ++i) { const auto n = u32(); d += n * (i == 2 ? 7 : 10); if(i == 1) summons = n; }
					for(uint32_t n = u32(); n; --n) { d += 10; effects.push_back(u32()); d += 5; }
					bp = d[0] != 0;
					return;
				}
				case MSG_SELECT_BATTLECMD: {
					at = m[0]; player = *d++;
					const auto n = u32(); d += n * 19;
					for(uint32_t i = u32(); i; --i) { attacks.push_back(d[7] != 0); d += 8; }
					return;
				}
				case MSG_SELECT_CHAIN: {
					const int team = d[0]; const bool forced = d[2] != 0; uint32_t n; std::memcpy(&n, d + 11, 4);
					asked += letter(team);
					if(forced) put(0);
					else if(n && responses[team - base] > 0) { --responses[team - base]; asked += '*'; put(0); }
					else put(-1);
					break;
				}
				case MSG_SELECT_OPTION: {
					const int n = d[1]; int pick = 0;
					attack_options.clear();
					for(int i = 0; i < n; ++i) { uint64_t v; std::memcpy(&v, d + 2 + 8 * i, 8); const int team = static_cast<int>(v - TEAM_OPTION(8)); attack_options.push_back(team); if(team == attack_team) pick = i; }
					if(attack_team < 0 && option_pick < n) { pick = option_pick; ++asked_options; }
					put(pick); break;
				}
				case MSG_SELECT_YESNO: case MSG_SELECT_EFFECTYN: {
					const bool yes = refuses.find(letter(d[0])) == std::string::npos;
					if(m[0] == MSG_SELECT_YESNO) note(yes ? "yes %c" : "no %c", letter(d[0]), 0);
					put(yes); break;
				}
				case MSG_SELECT_CARD: {
					const int team = *d++; ++d; const auto min = u32(); u32(); choices = u32();
					note("select %c %d", letter(team), static_cast<int>(min));
					std::vector<int32_t> r{ 0, static_cast<int32_t>(min) };
					for(uint32_t i = 0; i < min; ++i) r.push_back(static_cast<int32_t>(choices - 1 - i));
					pSetResponse(duel, r.data(), static_cast<uint32_t>(r.size() * 4)); break;
				}
				case MSG_SELECT_UNSELECT_CARD: { // the first one, until it is enough
					const bool finish = d[1] != 0; uint32_t n; std::memcpy(&n, d + 11, 4);
					if(finish || !n) put(-1);
					else { const int32_t pick[2] = { 1, 0 }; pSetResponse(duel, pick, 8); }
					break;
				}
				case MSG_SORT_CARD: {
					const int team = *d++; const auto n = u32(); note("sort %c %d", letter(team), static_cast<int>(n));
					std::vector<int8_t> r; for(uint32_t i = 0; i < n; ++i) r.push_back(static_cast<int8_t>(n - 1 - i));
					pSetResponse(duel, r.data(), n); break;
				}
				case MSG_SELECT_POSITION: put(POS_FACEUP_ATTACK); break;
				case MSG_SELECT_PLACE: case MSG_SELECT_DISFIELD: {
					blocked.clear(); uint8_t pick[3] = {};
					if(base == 0) { // two teams: one's own zones first, used ones as bits
						uint32_t used; std::memcpy(&used, d + 2, 4);
						pick[0] = d[0]; pick[1] = LOCATION_MZONE;
						while(pick[2] < 6 && ((used >> pick[2]) & 1)) ++pick[2];
						pSetResponse(duel, pick, 3); break;
					}
					const int n = d[6];
					for(int i = 0; i < n; ++i) {
						uint16_t mask; std::memcpy(&mask, d + 8 + i * 3, 2);
						blocked[d[7 + i * 3] - base] = mask;
						for(uint8_t z = 0; z < 13 && !pick[1]; ++z) if(!(mask & (1 << z)) && z != 7) { pick[0] = d[7 + i * 3]; pick[1] = z < 8 ? LOCATION_MZONE : LOCATION_SZONE; pick[2] = z % 8; }
					}
					pSetResponse(duel, pick, 3); break;
				}
				default:
					if(m[0] >= MSG_SELECT_EFFECTYN && m[0] <= MSG_SELECT_UNSELECT_CARD) { std::printf("  FAIL: unhandled prompt %u\n", m[0]); ++failures; return; }
				}
			}
			if(status == OCG_DUEL_STATUS_END) return;
		}
		std::printf("  FAIL: no menu reached\n"); ++failures;
	}
	void use(uint32_t effect) {
		const auto it = std::find(effects.begin(), effects.end(), effect);
		CHECK(it != effects.end(), "effect %u of %c is not usable", effect, letter(player));
		if(it == effects.end()) return;
		asked.clear(); log.clear();
		put(static_cast<int32_t>((it - effects.begin()) << 16) | 5); run();
	}
	// The one card that can be used
	void use_card() {
		CHECK(effects.size() == 1, "%d usable effects instead of 1", static_cast<int>(effects.size()));
		if(!effects.empty()) use(effects[0]);
	}
	void battle() { CHECK(bp, "%c has no Battle Phase", letter(player)); if(bp) { put(6); run(); } }
	void attack(int team) {
		CHECK(!attacks.empty(), "%c has no attacker", letter(player));
		if(attacks.empty()) return;
		attack_team = team; attack_options.clear(); asked.clear(); log.clear();
		put(1); run();
	}
	void end_turn() { if(at) { put(at == MSG_SELECT_IDLECMD ? 7 : 3); run(); } }
	void show(const char* what) const { std::printf("  %s:", what); for(auto& l : log) std::printf(" [%s]", l.c_str()); if(!asked.empty()) std::printf(" asked %s", asked.c_str()); std::printf("\n"); }
};
enum { A, B, C, D };

int main(int argc, char** argv) {
	HMODULE lib = LoadLibraryA(argc > 1 ? argv[1] : "ocgcore.dll");
	if(!lib) { std::printf("cannot load the engine\n"); return 2; }
#define LOAD(var, name) var = reinterpret_cast<decltype(var)>(GetProcAddress(lib, "OCG_" name)); if(!var) { std::printf("missing %s\n", name); return 2; }
	LOAD(pCreateDuel, "CreateDuel"); LOAD(pDestroyDuel, "DestroyDuel"); LOAD(pNewCard, "DuelNewCard"); LOAD(pStartDuel, "StartDuel");
	LOAD(pProcess, "DuelProcess"); LOAD(pGetMessage, "DuelGetMessage"); LOAD(pSetResponse, "DuelSetResponse"); LOAD(pLoadScript, "LoadScript");
	LOAD(pQueryCount, "DuelQueryCount"); LOAD(pSetTeamCount, "DuelSetTeamCount"); LOAD(pQuery, "DuelQuery"); LOAD(pSetActor, "DuelSetTeamActor");

	std::printf("== setup and turn order\n");
	{
		Game g({ { A, 3001 } });
		for(int t : { A, B, C }) CHECK(g.cards(t, LOCATION_HAND) == 10, "team %c starts with %d cards, not 5 each", 'A' + t, g.cards(t, LOCATION_HAND));
		CHECK(g.player == 8, "A goes first");
		std::string order;
		for(int i = 0; i < 7; ++i) { order += Game::letter(g.player); g.end_turn(); }
		CHECK(order == "ABCABCA", "turn order was %s", order.c_str());
	}
	std::printf("== first attacks and battle tokens\n");
	{
		// Only B and C have monsters (1000 ATK)
		Game g({ { A, 3001 }, { B, 3001 }, { C, 3001 }, { C, 1020 } });
		CHECK(!g.bp, "A must not get to attack on the first turn");
		g.end_turn();
		g.battle();
		g.attack(-1);
		g.show("B's first attack");
		CHECK(g.attack_options.empty(), "B can only attack A on turn 2 (%d options)", static_cast<int>(g.attack_options.size()));
		CHECK(g.count("attack B on A") == 1, "B must attack A");
		CHECK(g.count("token A on") == 0, "the token comes at the end of the turn");
		g.log.clear(); g.end_turn();
		g.show("end of B's turn");
		CHECK(g.count("token A on") == 1 && g.count("token B on") == 0, "A must get a battle token at the end of the turn");
		// A's monster and B's monster destroyed each other: both teams are open, but A has a token
		CHECK(g.cards(A, LOCATION_MZONE) == 0 && g.cards(B, LOCATION_MZONE) == 0, "1000 against 1000: both are destroyed");
		g.battle();
		CHECK(!g.attacks.empty() && g.attacks[0], "C can attack directly");
		g.attack(8);
		g.show("C attacks");
		CHECK(g.attack_options.empty(), "A's token blocks a direct attack, so only B can be attacked");
		CHECK(g.count("damage B 1000") == 1, "C's direct attack must hit B");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token B on") == 1 && g.count("token A off") == 0, "B gets a token; A keeps its own, as its turn has only started");
		g.log.clear(); g.end_turn();
		g.show("A's turn ends, B's starts");
		CHECK(g.count("token A off") == 1, "A's token ends in A's own End Phase");
		CHECK(g.count("token B off") == 0, "B's token lasts through A's turn");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token B off") == 1, "B's token ends in B's own End Phase");
		g.battle(); g.attack(8);
		CHECK(g.attack_options == std::vector<int>({ 8, 9 }) || g.attack_options == std::vector<int>({ 0, 1 }), "C must be asked whether to attack A or B (%d options)", static_cast<int>(g.attack_options.size()));
		g.show("C chooses");
	}
	{
		// A team with a monster cannot be attacked directly, but an empty one can, although another team has monsters
		Game g({ { B, 1010 }, { C, 1020 } });
		g.end_turn(); g.end_turn();
		g.battle(); g.attack(0);
		g.show("C attacks empty A while B has a monster");
		CHECK(g.count("damage A 1000") + g.count("damage B 1000") <= 1, "one attack");
		CHECK(g.attack_options.size() == 2, "C can attack A or B");
		CHECK(g.count("attack C on A") == 1 && g.count("damage A 1000") == 1, "the direct attack on A must go through");
	}
	{
		// "Can attack directly" does not get past a battle token
		Game g({ { A, 1000 }, { A, 1000 }, { B, 1010 }, { B, 1010 }, { C, 3004 } });
		g.end_turn(); g.battle(); g.attack(-1); g.end_turn();
		CHECK(g.player == 10, "C's turn"); g.battle();
		CHECK(!g.attacks.empty() && g.attacks[0], "C can attack B directly by its effect");
		g.attack(0);
		g.show("C attacks A, which has a token");
		CHECK(g.count("damage A 1000") == 0, "the token must block effects that attack directly");
		CHECK(g.count("attack C on A") == 1, "monsters of a team with a token can still be attacked");
	}
	std::printf("== response order\n");
	{
		Game g({ { A, 3001 }, { A, 3002 }, { B, 3002 }, { C, 3002 } });
		g.use(1);
		CHECK(g.asked.substr(0, 3) == "CBA", "after A's card: C, B, A; was %s", g.asked.c_str());
	}
	{
		Game g({ { A, 3001 }, { A, 3002 }, { B, 3002 }, { C, 3002 } });
		g.responses[C] = 1;
		g.use(1);
		CHECK(g.asked.substr(0, 5) == "C*BAC", "after C responds: B, A, C; was %s", g.asked.c_str());
	}
	{
		Game g({ { A, 3001 }, { A, 3002 }, { B, 3002 }, { C, 3002 } });
		g.responses[B] = 1;
		g.use(1);
		CHECK(g.asked.substr(0, 6) == "CB*ACB", "C passes, B responds: A, C, B; was %s", g.asked.c_str());
	}
	std::printf("== elimination\n");
	{
		Game g({ { A, 3001 }, { B, 3001 }, { B, 1010 }, { C, 3001 } });
		g.use(3);
		g.show("8000 damage to B");
		CHECK(g.count("out B 1") == 1 && g.winner < 0, "B is out, the duel goes on");
		for(uint32_t loc : { LOCATION_HAND, LOCATION_DECK, LOCATION_MZONE, LOCATION_GRAVE, LOCATION_REMOVED })
			CHECK(g.cards(B, loc) == 0, "B still has %d cards in location %x", g.cards(B, loc), loc);
		CHECK(g.cards(C, LOCATION_MZONE) == 1 && g.cards(A, LOCATION_MZONE) == 1, "the others keep their cards");
		g.end_turn();
		CHECK(g.player == 10, "B's turn is skipped");
		g.use(1);
		CHECK(g.count("damage A 500") == 1 && g.log.size() == 1, "only A is left to damage");
		g.end_turn(); CHECK(g.player == 8, "back to A");
		g.use(2);
		CHECK(g.winner == 8, "A must win as the last team (winner %d)", g.winner);
	}
	{
		Game g({ { A, 3001 } });
		g.use(2);
		CHECK(g.count("out B 1") + g.count("out C 1") == 2 || g.winner == 8, "both are out");
		CHECK(g.winner == 8, "A beats both at once (winner %d)", g.winner);
	}
	{
		// C's duelists have 5 cards each: they cannot draw on turn 3
		Game g({ { A, 3001 }, { B, 3001 } }, 5);
		g.end_turn(); g.end_turn();
		g.show("C cannot draw");
		CHECK(g.count("out C 2") == 1, "C is out when it cannot draw");
		CHECK(g.player == 8 && g.winner < 0, "A's turn follows (player %d, winner %d)", g.player, g.winner);
	}
	{
		// B's Graveyard and banished cards stay when B goes out, and the others can use them
		Game g({ { A, 3001 }, { B, 3003 }, { C, 1020 } });
		g.use(23);
		CHECK(g.cards(B, LOCATION_GRAVE) == 2 && g.cards(B, LOCATION_REMOVED) == 1, "B has 2 cards in the GY, 1 banished");
		g.use(3);
		CHECK(g.count("out B 1") == 1 && g.winner < 0, "B is out");
		CHECK(g.cards(B, LOCATION_GRAVE) == 2 && g.cards(B, LOCATION_REMOVED) == 1, "they must stay: GY %d, banished %d", g.cards(B, LOCATION_GRAVE), g.cards(B, LOCATION_REMOVED));
		CHECK(g.cards(B, LOCATION_HAND) + g.cards(B, LOCATION_DECK) + g.cards(B, LOCATION_MZONE) == 0, "everything else must leave");
		g.use(25); g.show("100 for each card in the opponents' GYs");
		CHECK(g.count("recover A 402") == 1, "B's and C's GY count (2 each), and both banished cards");
		g.use(28); g.show("an effect on the opponents' GYs");
		CHECK(g.count("recover A 1") == 1, "it must reach B's GY, and B's zones must be closed");
		g.use(24); g.show("Monster Reborn");
		CHECK(g.choices == 4, "the monsters of both GYs must be offered (%u)", g.choices);
		CHECK(g.cards(A, LOCATION_MZONE) == 2, "A must have the monster");
		while(g.cards(B, LOCATION_GRAVE) == 2 && std::count(g.effects.begin(), g.effects.end(), 24u) && g.cards(A, LOCATION_MZONE) < 5) g.use(24);
		CHECK(g.cards(B, LOCATION_GRAVE) < 2, "one of B's monsters must be among them");
		const int monsters = g.cards(A, LOCATION_MZONE);
		g.end_turn();
		CHECK(g.cards(A, LOCATION_MZONE) == monsters && g.player == 10, "it must stay on the field");
	}
	{
		// What an effect returns to the hand of a team that is out leaves the duel; destroyed cards go to its GY
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		g.use(23); g.use(3); g.use(24); g.use(26); g.show("the opponents' GYs return to the hand");
		CHECK(g.cards(B, LOCATION_GRAVE) == 0 && g.cards(B, LOCATION_HAND) == 0, "B's cards must leave (GY %d, hand %d)", g.cards(B, LOCATION_GRAVE), g.cards(B, LOCATION_HAND));
		CHECK(g.cards(B, LOCATION_REMOVED) == 1, "the banished card stays");
		g.use(23); // only C's Deck is left to look at
	}
	{
		// What the players can look up about each team
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		CHECK(!g.conditions['A'] && !g.conditions['B'] && !g.conditions['C'], "no restrictions at the start");
		g.use(29);
		CHECK(!g.conditions['A'] && g.conditions['B'] == 1 && g.conditions['C'] == 1, "the opponents are restricted (%d %d %d)", g.conditions['A'], g.conditions['B'], g.conditions['C']);
		CHECK(g.last_condition == 1, "it is about Special Summons (%d)", g.last_condition);
		g.end_turn();
		CHECK(!g.conditions['B'] && !g.conditions['C'], "gone after the End Phase");
	}
	{
		// Only the GY of the team that is out holds monsters: Monster Reborn has to be usable all the same
		Game g({ { A, 3001 }, { B, 1010, 0, LOCATION_GRAVE }, { C, 1020 } });
		CHECK(std::count(g.effects.begin(), g.effects.end(), 24u) == 1, "usable while B is in");
		g.use(3);
		CHECK(std::count(g.effects.begin(), g.effects.end(), 24u) == 1, "usable when B is out");
		g.use(24);
		CHECK(g.cards(B, LOCATION_GRAVE) == 0 && g.cards(A, LOCATION_MZONE) == 2, "A gets B's monster");
		g.use(11);
		CHECK(g.cards(B, LOCATION_GRAVE) == 1, "destroyed, it goes back to B's GY (%d)", g.cards(B, LOCATION_GRAVE));
	}
	std::printf("== cards that name the players by number\n");
	{
		// Droll & Lock Bird: usable when an opposing team adds a card, not when the own team does
		constexpr uint32_t DROLL = 94145021;
		for(const int user : { A, B, C, D }) {
			Game g({ { A, 3001 }, { user, DROLL, 0, LOCATION_HAND } }, 40, 4);
			g.responses[user] = 1;
			g.use(27);
			const bool used = g.responses[user] == 0;
			std::printf("  A adds a card from the Deck: Droll of %c %s\n", 'A' + user, used ? "is used" : "cannot be used");
			CHECK(used == (user != A), "Droll of %c", 'A' + user);
		}
	}
	{
		// Every corrected card still has to load
		for(const uint32_t code : { 94145021, 33327029, 93671934, 18654201, 48171151, 71645242, 75782277, 94585852, 32835363, 29307554, 3972721, 42589641,
		                            43383478, 60621361, 62161698, 76636978, 17269895, 27308231, 53792930, 89405199, 57666212, 47355498, 28566710, 25964547, 48736598 })
			for(const uint32_t effect : { 27u, 11u, 5u }) {
				Game g({ { A, 3001 }, { A, 1000 }, { B, 1010 }, { C, code, 0, LOCATION_HAND }, { B, code } }, 40, 4);
				g.use(effect);
			}
	}
	std::printf("== cards against several opponents\n");
	{
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		g.use(1); g.show("500 damage to the opponent");
		CHECK(g.count("damage B 500") == 1 && g.count("damage C 500") == 1, "both opponents take 500");
		g.use(4); g.show("the opponent discards 1");
		CHECK(g.cards(B, LOCATION_HAND) == 9 && g.cards(C, LOCATION_HAND) == 9 && g.cards(A, LOCATION_HAND) == 10, "one card for each opposing team (%d, %d)", g.cards(B, LOCATION_HAND), g.cards(C, LOCATION_HAND));
		g.use(7); g.show("gain 100 for each card in the opponent's hand");
		CHECK(g.count("recover A 1800") == 1, "amounts are added up across opponents, and gained once");
		g.use(6); g.show("target 1 monster the opponent controls");
		CHECK(g.choices == 2, "the choice is among both opponents' monsters (%u)", g.choices);
		CHECK(g.cards(B, LOCATION_MZONE) + g.cards(C, LOCATION_MZONE) == 1, "one target in total");
		g.use(8);
		CHECK(g.count("draw B 1") == 1 && g.count("draw C 1") == 1, "both opponents draw");
	}
	{
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		g.use(5);
		CHECK(g.cards(B, LOCATION_MZONE) == 0 && g.cards(C, LOCATION_MZONE) == 0 && g.cards(A, LOCATION_MZONE) == 1, "all monsters the opponents control");
		g.use(11);
		CHECK(g.cards(A, LOCATION_MZONE) == 0, "all monsters on the field");
	}
	{
		// Conditions look at each team by itself: 2 monsters each is not "more than" A's 2, 3 is
		Game even({ { A, 3001 }, { A, 1000 }, { B, 1010 }, { B, 1010 }, { C, 1020 }, { C, 1020 } });
		even.use(13);
		CHECK(even.count("recover A 2") == 1, "2 + 2 monsters of two teams are not more than A's 2");
		even.use(14);
		CHECK(even.count("recover A 2") == 1, "8000 LP each is not less than an opponent's");
		Game more({ { A, 3001 }, { A, 1000 }, { B, 1010 }, { C, 1020 }, { C, 1020 }, { C, 1020 } });
		more.use(13);
		CHECK(more.count("recover A 1") == 1, "C's 3 monsters are more than A's 2");
	}
	{
		// Reactive: A's monster punishes the team that drew, not the other one
		Game g({ { A, 3003 }, { B, 1010 }, { C, 3001 } });
		g.log.clear(); g.end_turn(); g.show("B draws");
		CHECK(g.count("damage B 300") >= 1 && g.count("damage C 300") == 0 && g.count("damage A 300") == 0, "only B drew, so only B takes damage");
		g.log.clear(); g.end_turn(); g.show("C draws");
		CHECK(g.count("damage C 300") >= 1 && g.count("damage B 300") == 0, "only C drew, so only C takes damage");
	}
	{
		// "Until the end of your opponent's next turn": the next opposing team's turn (B's)
		Game g({ { A, 3001 }, { B, 3001 }, { C, 3001 } });
		g.use(9);
		g.end_turn(); g.use(10);
		CHECK(g.count("recover B 1") == 1, "still there in B's turn");
		g.end_turn(); g.use(10);
		CHECK(g.count("recover C 2") == 1, "over after B's turn");
	}
	std::printf("== cards that come back go to their owner\n");
	for(const uint32_t effect : { 20u, 21u, 22u }) {
		Game g({ { A, 3001 } });
		g.option_pick = 1; // whoever is chosen to draw, the cards still go to their owners
		const int hand = g.held(A, LOCATION_HAND, 0, 0), deck = g.held(A, LOCATION_DECK, 0, 0);
		g.use(effect);
		g.show("returned");
		CHECK(g.asked_options == (effect == 21), "effect %u asked %d times for a duelist", effect, g.asked_options);
		for(const uint32_t loc : { static_cast<uint32_t>(LOCATION_HAND), static_cast<uint32_t>(LOCATION_DECK) })
			CHECK(!g.held(A, loc, 0, 1) && !g.held(A, loc, 1, 0), "effect %u: a card went to the wrong teammate", effect);
		if(effect == 20)
			CHECK(g.held(A, LOCATION_HAND, 0, 0) == hand + 1 && g.held(A, LOCATION_HAND, 1, 1) == 6, "each duelist gets their own card back");
		else
			CHECK(g.held(A, LOCATION_DECK, 0, 0) == deck, "duelist 1's Deck must be complete again");
		if(effect == 21)
			CHECK(g.held(A, LOCATION_HAND, 1, 1) == 6, "the chosen duelist draws");
		if(effect == 22)
			CHECK(g.count("sort A 2") == 2, "each Deck's returned cards are put in order on their own");
	}
	{
		Game g({ { A, 3001 } });
		g.use(34); g.show("top, then bottom");
		CHECK(g.asked_options == 0, "nobody is asked whose Deck the returned cards are in");
		CHECK(g.count("recover A 77") == 2, "the cards taken from the top must be the returned ones");
	}
	std::printf("== the opponent whose cards they are\n");
	for(const uint32_t effect : { 30u, 31u }) {
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		g.use(effect); g.show("C's GY");
		CHECK(g.count("select C 1") == 1 && g.count("select B 1") == 0, "effect %u: C must choose among C's cards", effect);
		if(effect == 30) CHECK(g.cards(C, LOCATION_REMOVED) == 1, "C banishes 1 card");
	}
	for(const uint32_t effect : { 32u, 33u }) {
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 } });
		const int deck = g.cards(C, LOCATION_DECK), hand = g.cards(C, LOCATION_HAND), other = g.cards(B, LOCATION_HAND) + g.cards(B, LOCATION_DECK);
		g.use(effect); g.show("C's cards go back");
		CHECK(g.asked_options == 0, "effect %u asked who gets the cards", effect);
		CHECK(g.cards(B, LOCATION_HAND) + g.cards(B, LOCATION_DECK) == other, "effect %u: B got C's cards", effect);
		CHECK(g.cards(C, LOCATION_HAND) + g.cards(C, LOCATION_DECK) == hand + deck, "effect %u: C's cards must come back", effect);
	}
	std::printf("== each player can\n");
	{
		// Dark Magical Curtain: every player with a DARK Spellcaster (2000) in the hand or Deck may summon one
		constexpr uint32_t CURTAIN = 41350417;
		struct Case { const char* owners; const char* refuse; const char* summon; int teams; } cases[] = {
			{ "AC", "", "AC", 3 }, { "AB", "", "AB", 3 }, { "ABC", "", "ABC", 3 }, { "ABC", "B", "AC", 3 }, { "ABC", "C", "AB", 3 },
			{ "ABC", "A", "BC", 3 }, { "C", "", "C", 3 }, { "ABCD", "C", "ABD", 4 }, { "AD", "", "AD", 4 },
		};
		for(auto& c : cases) {
			std::vector<Board> board{ { A, CURTAIN, 0, LOCATION_HAND } };
			for(const char* o = c.owners; *o; ++o) board.push_back({ *o - 'A', 2000, 0, LOCATION_HAND });
			Game g(board, 40, c.teams);
			g.refuses = c.refuse;
			g.use_card();
			const std::string what = std::string("owned by ") + c.owners + (*c.refuse ? std::string(", refused by ") + c.refuse : "");
			g.show(what.c_str());
			for(int t = 0; t < c.teams; ++t) {
				const char l = static_cast<char>('A' + t);
				const int asks = g.count(std::string("yes ") + l) + g.count(std::string("no ") + l);
				CHECK(asks == (std::strchr(c.owners, l) ? 1 : 0), "%s: %c was asked %d times", what.c_str(), l, asks);
				CHECK(g.cards(t, LOCATION_MZONE) == (std::strchr(c.summon, l) ? 1 : 0), "%s: %c has %d monsters", what.c_str(), l, g.cards(t, LOCATION_MZONE));
			}
		}
	}
	for(const int chosen : { B, C }) {
		// Creature Swap: between two players; the user picks the opponent
		Game g({ { A, 31036355, 0, LOCATION_HAND }, { A, 1000 }, { B, 1010 }, { C, 1020 } });
		g.option_pick = chosen == B ? 0 : 1;
		g.use_card(); g.show("Creature Swap");
		const int other = chosen == B ? C : B;
		CHECK(g.count(std::string("select ") + static_cast<char>('A' + chosen) + " 1") == 1, "the chosen opponent picks a monster");
		CHECK(g.count(std::string("select ") + static_cast<char>('A' + other) + " 1") == 0, "the other opponent must not be asked");
		for(int t : { A, B, C }) CHECK(g.cards(t, LOCATION_MZONE) == 1, "%c has %d monsters", 'A' + t, g.cards(t, LOCATION_MZONE));
		CHECK(g.held(chosen, LOCATION_MZONE, 0, 0) == 0 && g.held(other, LOCATION_MZONE, 0, 0) == 1, "the monsters must have changed sides");
	}
	{
		// Crashbug Road: a monster from the hand with the Level of one's own monster
		Game g({ { A, 69042950, 0, LOCATION_HAND }, { A, 1000 }, { B, 1010 }, { C, 1020 } });
		g.use_card(); g.show("Crashbug Road");
		for(int t : { A, B, C }) CHECK(g.cards(t, LOCATION_MZONE) == 2, "Crashbug Road: %c has %d monsters", 'A' + t, g.cards(t, LOCATION_MZONE));
	}
	std::printf("== both players: every team counts\n");
	for(int teams : { 3, 4 }) for(int user = 0; user < teams; ++user) {
		// Verre, the Maid of Endymion: usable if a Spell was activated this turn, whoever's turn it is
		constexpr uint32_t VERRE = 22623509, POT = 55144522;
		std::vector<Board> board{ { user, VERRE, 0, LOCATION_HAND }, { user, POT, 0, LOCATION_HAND } };
		if(user) board.push_back({ user - 1, POT, 0, LOCATION_HAND });
		Game g(board, 40, teams);
		for(int t = 0; t < user; ++t) { if(t == user - 1) g.use_card(); g.end_turn(); }
		CHECK(g.effects.size() == 1, "%d teams, %c: last turn's Spell must not count", teams, 'A' + user);
		g.use_card(); // the only usable one is Pot of Greed
		const int before = g.cards(user, LOCATION_MZONE);
		g.use_card(); g.show("Verre");
		CHECK(g.cards(user, LOCATION_MZONE) == before + 1, "%d teams: %c cannot summon Verre", teams, 'A' + user);
	}
	std::printf("== battle restrictions are for the whole team\n");
	for(int teams : { 2, 3, 4 }) for(const bool restricted : { true, false }) {
		// S:P Little Knight, Link Summoned by B's second duelist with a Fusion Monster: its effect stops direct attacks
		constexpr uint32_t KNIGHT = 29301450;
		Game g({ { B, KNIGHT, 0, LOCATION_EXTRA, 1 }, { B, 3005, 0 }, { B, restricted ? 3006u : 3005u, 1 },
			{ B, 1010, 2 }, { A, 1000, 0, LOCATION_GRAVE } }, 40, teams);
		g.end_turn();
		pSetActor(g.duel, static_cast<uint8_t>(g.base + B), 1);
		CHECK(g.summons == 1, "%d teams: Little Knight cannot be summoned", teams);
		g.responses[B] = 1; g.log.clear(); g.put(1); g.run();
		g.show("Little Knight");
		CHECK(g.cards(A, LOCATION_GRAVE) == (restricted ? 0 : 1) && g.cards(B, LOCATION_MZONE) == 2, "%d teams: %d cards in A's GY, %d monsters", teams, g.cards(A, LOCATION_GRAVE), g.cards(B, LOCATION_MZONE));
		g.battle();
		const auto direct = std::count(g.attacks.begin(), g.attacks.end(), true);
		std::printf("  %d teams, effect %s: %d attackers, %d directly\n", teams, restricted ? "used" : "not used", static_cast<int>(g.attacks.size()), static_cast<int>(direct));
		CHECK(direct == (restricted ? 0 : 2), "%d teams: the teammate's monster too must not attack directly", teams);
	}
	for(int user : { A, C }) {
		// Final Countdown: its user wins after 20 turns
		Game g({ { user, 95308449, 0, LOCATION_HAND } });
		for(int t = 0; t < user; ++t) g.end_turn();
		g.use_card();
		int turns = 0;
		while(g.winner < 0 && turns < 30) { g.end_turn(); ++turns; }
		std::printf("  Final Countdown: %c wins after %d turns\n", Game::letter(g.winner), turns);
		CHECK(g.winner == 8 + user && turns == 20, "Final Countdown must win for %c after 20 turns", 'A' + user);
	}
	std::printf("== conditions met by one opponent\n");
	{
		constexpr uint32_t EVENLY = 15693423;
		struct Case { int own, next, last, removed_next, removed_last; bool set = false; } cases[] = {
			// B uses it. The next team is C, the last one A. "Until they control as many as you do":
			// Evenly Matched itself is on the field, so an empty user leaves each opponent 1 card
			{ 0, 5, 0, 4, 0 }, { 0, 0, 5, 0, 4 }, { 0, 5, 3, 4, 2 }, { 0, 1, 5, 0, 4 }, { 0, 1, 1, 0, 0 }, { 1, 2, 5, 0, 0 },
			// Set, with one monster: every opponent keeps 2
			{ 1, 0, 5, 0, 3, true }, { 1, 3, 5, 1, 3, true }, { 1, 2, 2, 0, 0, true },
		};
		for(auto& c : cases) {
			std::vector<Board> board{ { B, EVENLY, 0, static_cast<uint32_t>(c.set ? LOCATION_SZONE : LOCATION_HAND) } };
			for(int i = 0; i < c.own; ++i) board.push_back({ B, 1010 });
			for(int i = 0; i < c.next; ++i) board.push_back({ C, 1020 });
			for(int i = 0; i < c.last; ++i) board.push_back({ A, 1000 });
			Game g(board);
			g.end_turn(); g.responses[B] = 1; g.log.clear(); g.asked.clear();
			g.battle(); g.end_turn();
			const std::string what = "Evenly Matched, own field " + std::to_string(c.own) + ", opponents " + std::to_string(c.next) + " and " + std::to_string(c.last);
			g.show(what.c_str());
			const int used = 1 - g.responses[B], next = g.cards(C, LOCATION_REMOVED), last = g.cards(A, LOCATION_REMOVED);
			CHECK(used == (c.removed_next + c.removed_last > 0), "%s: %s", what.c_str(), used ? "must not be usable" : "must be usable");
			CHECK(next == c.removed_next && last == c.removed_last, "%s: banished %d and %d, want %d and %d", what.c_str(), next, last, c.removed_next, c.removed_last);
		}
	}
	{
		Game g({ { A, 3001 }, { B, 1010 } });
		CHECK(std::find(g.effects.begin(), g.effects.end(), 19u) == g.effects.end(), "an effect that cannot be paid for must not be usable");
	}
	{
		// Nibiru: one opponent must have summoned 5. Everything is tributed, and every opposing team that
		// lost monsters gets a token with the ATK of its own; the user (C) and the empty D get none
		constexpr uint32_t NIBIRU = 27204311;
		struct Case { uint32_t effect; int teams; bool usable; } cases[] = { { 16, 3, true }, { 17, 3, false }, { 18, 3, true }, { 16, 4, true } };
		for(auto& c : cases) {
			Game g({ { A, 3001 }, { B, 1010 }, { B, 1010 }, { C, 1020 }, { C, NIBIRU, 0, LOCATION_HAND } }, 40, c.teams);
			g.responses[C] = 1;
			g.use(c.effect);  // C may answer the next thing A does
			if(g.responses[C]) g.use(7);
			CHECK((g.responses[C] == 0) == c.usable, "Nibiru, case %u: wrongly %s", c.effect, c.usable ? "not usable" : "usable");
			for(int t = 0; t < c.teams && c.usable; ++t) {
				const int tokens = t == A || t == B, want = t == A ? 1000 : t == B ? 2000 : 0;
				const int monsters = g.cards(t, LOCATION_MZONE), atk = g.attack_sum(t);
				std::printf("  Nibiru, case %u, %d teams: %c has %d monsters, ATK %d\n", c.effect, c.teams, 'A' + t, monsters, atk);
				CHECK(monsters == (t == C ? 1 : tokens), "%c: %d monsters", 'A' + t, monsters);
				CHECK(t == C || atk == want, "%c's token has %d ATK, want %d", 'A' + t, atk, want);
			}
		}
	}
	std::printf("== four teams\n");
	{
		Game g({ { A, 3001 } }, 40, 4);
		for(int t : { A, B, C, D }) CHECK(g.cards(t, LOCATION_HAND) == 10, "team %c starts with %d cards, not 5 each", 'A' + t, g.cards(t, LOCATION_HAND));
		std::string order;
		for(int i = 0; i < 9; ++i) { order += Game::letter(g.player); g.end_turn(); }
		CHECK(order == "ABCDABCDA", "turn order was %s", order.c_str());
	}
	{
		Game g({ { A, 3001 }, { A, 3002 }, { B, 3002 }, { C, 3002 }, { D, 3002 } }, 40, 4);
		g.use(1);
		CHECK(g.asked.substr(0, 4) == "DCBA", "after A's card: D, C, B, A; was %s", g.asked.c_str());
	}
	{
		Game g({ { A, 3001 }, { A, 3002 }, { B, 3002 }, { C, 3002 }, { D, 3002 } }, 40, 4);
		g.responses[C] = 1;
		g.use(1);
		CHECK(g.asked.substr(0, 7) == "DC*BADC", "D passes, C responds: B, A, D, C; was %s", g.asked.c_str());
	}
	{
		// First attacks, and a token for each attacked team
		Game g({ { A, 1000 }, { B, 1010 }, { C, 1020 }, { D, 1030 } }, 40, 4);
		CHECK(!g.bp, "A must not attack on the first turn");
		g.end_turn(); g.battle(); g.attack(-1);
		CHECK(g.attack_options.empty() && g.count("attack B on A") == 1, "B can only attack A");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token A on") == 1, "A gets a token");
		g.battle(); g.attack(1); // A (token) and B are both empty now
		CHECK(g.attack_options.empty() && g.count("damage B 1000") == 1, "C can only attack B: A has a token, D had no turn yet");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token B on") == 1, "B gets a token");
		g.battle(); g.attack(2);
		CHECK(g.attack_options.empty() && g.count("attack D on C") == 1, "D can only attack C, as A and B have tokens");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token C on") == 1 && g.count("token A off") == 0, "C gets a token, A keeps its own");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token A off") == 1 && g.count("token B off") == 0, "A's token ends in A's End Phase");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token B off") == 1 && g.count("token C off") == 0, "B's token ends in B's End Phase");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token C off") == 1, "C's token ends in C's End Phase");
	}
	{
		// Attacked by the team just before it: the token must not outlast its own turn, although the attacker's
		// next turn is two turns away
		Game g({ { D, 1030 } }, 40, 4);
		g.end_turn(); g.end_turn(); g.end_turn(); // D's turn
		g.battle(); g.attack(A);
		CHECK(g.count("damage A 1000") == 1, "D attacks A directly");
		g.log.clear(); g.end_turn();
		CHECK(g.count("token A on") == 1 && g.count("token A off") == 0, "A gets a token and has it during its turn");
		g.log.clear(); g.end_turn();
		g.show("A's turn is over");
		CHECK(g.count("token A off") == 1, "A's token must end in A's End Phase, not on D's next turn");
	}
	{
		Game g({ { A, 3001 }, { B, 1010 }, { C, 1020 }, { D, 1030 } }, 40, 4);
		g.use(1);
		CHECK(g.count("damage B 500") == 1 && g.count("damage C 500") == 1 && g.count("damage D 500") == 1, "all three opponents take 500");
		g.use(7);
		CHECK(g.count("recover A 3000") == 1, "100 for each of the 30 cards in the opponents' hands");
		g.use(6);
		CHECK(g.choices == 3 && g.cards(B, LOCATION_MZONE) + g.cards(C, LOCATION_MZONE) + g.cards(D, LOCATION_MZONE) == 2, "one target among three teams");
		g.use(5);
		CHECK(g.cards(B, LOCATION_MZONE) + g.cards(C, LOCATION_MZONE) + g.cards(D, LOCATION_MZONE) == 0, "all monsters of three teams");
	}
	{
		// Neighbours share an Extra Monster Zone, opposite teams share none
		Game empty({ { A, 3001 } }, 40, 4);
		empty.use(15);
		CHECK(empty.blocked.size() == 4, "zones of 4 teams must be offered (%d)", static_cast<int>(empty.blocked.size()));
		for(int t : { A, B, C, D }) for(int z : { 5, 6 }) {
			Game g({ { A, 3001 }, { t, 1000, z } }, 40, 4);
			g.use(15);
			const int other = z == 5 ? (t + 1) % 4 : (t + 3) % 4;
			for(int u : { A, B, C, D }) for(int y : { 5, 6 }) {
				const bool taken = (u == t && y == z) || (u == other && y == 11 - z);
				CHECK(!(g.blocked[u] & (1 << y)) == !taken, "%c in zone %d: zone %d of %c is %s", 'A' + t, z, y, 'A' + u, taken ? "still open" : "blocked");
			}
		}
	}
	{
		// Out one by one; the turn order and the attacks close up
		Game g({ { A, 3001 }, { B, 3001 }, { C, 3001 }, { D, 3001 } }, 40, 4);
		g.use(3);
		CHECK(g.count("out B 1") == 1 && g.winner < 0, "B is out");
		g.end_turn(); CHECK(g.player == 10, "C follows A");
		g.use(3);
		CHECK(g.count("out D 1") == 1 && g.winner < 0, "D is out");
		g.end_turn(); CHECK(g.player == 8, "A follows C");
		g.use(3);
		CHECK(g.winner == 8, "A is the last team (winner %d)", g.winner);
	}
	std::printf(failures ? "FAILED (%d)\n" : "PASSED\n", failures);
	return failures ? 1 : 0;
}
