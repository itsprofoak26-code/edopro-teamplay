// Random answers to the engine's prompts, for the testers that play whole duels
#ifndef TEAMPLAY_ANSWERS_H
#define TEAMPLAY_ANSWERS_H
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <map>
#include <vector>
#include "ocgapi_constants.h"

static std::map<uint32_t, uint32_t> card_type;
static std::vector<uint32_t> main_pool, extra_pool; // cards to name when a card has to be declared

struct Reader {
	const uint8_t* p;
	template<typename T> T get() { T v; std::memcpy(&v, p, sizeof(T)); p += sizeof(T); return v; }
	uint8_t u8() { return get<uint8_t>(); }
	uint32_t u32() { return get<uint32_t>(); }
};
// Whether a card may be declared; anything but types and names counts as true
static bool declarable(const uint8_t* m, uint32_t code) {
	std::vector<uint64_t> stack;
	auto pop = [&stack] { uint64_t v = 1; if(!stack.empty()) { v = stack.back(); stack.pop_back(); } return v; };
	for(int i = 0; i < m[2]; ++i) {
		uint64_t op; std::memcpy(&op, m + 3 + 8 * i, 8);
		if(op == OPCODE_ISTYPE) stack.push_back((card_type[code] & pop()) != 0);
		else if(op == OPCODE_ISCODE) stack.push_back(code == pop());
		else if(op == OPCODE_AND) { const auto a = pop(), b = pop(); stack.push_back(a && b); }
		else if(op == OPCODE_OR) { const auto a = pop(), b = pop(); stack.push_back(a || b); }
		else if(op == OPCODE_NOT) stack.push_back(!pop());
		else stack.push_back(op);
	}
	return stack.empty() || stack.back();
}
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
	case MSG_ANNOUNCE_CARD:
		for(int guard = 0; guard < 3000; ++guard) {
			const auto& pool = guard % 2 ? main_pool : extra_pool;
			const auto code = pool[rng() % pool.size()];
			if(declarable(m, code)) { put(static_cast<int32_t>(code)); return true; }
		}
		put(static_cast<int32_t>(tries % 2 ? main_pool[rng() % main_pool.size()] : extra_pool[rng() % extra_pool.size()])); return true;
	case MSG_ROCK_PAPER_SCISSORS: put(static_cast<int32_t>(1 + rng() % 3)); return true;
	default: return false;
	}
}

#endif
