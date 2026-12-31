// What teamplay_client_test.cpp does in the game
//   play:    the simulated players play; the board is compared with the host's now and then
//   click:   zones, phases and undo are done with the mouse, everything else by the teammate
//   observe: as play, but the client watches
static uint8_t Asked(const Bot& b) { return b.open && b.held && !b.prompt.empty() ? b.prompt[0] : 0; }

// Our teammate leaves the zone to us: click one
static bool ClickZone(Bot& mate) {
	std::vector<uint8_t> m;
	{ std::lock_guard<std::mutex> g(room_lock); if(Asked(mate) != MSG_SELECT_PLACE) return false; m = mate.prompt; }
	Reader r{ m.data() + 1 };
	const auto asked = r.u8(); const auto count = r.u8(); const auto flag = r.u32();
	std::vector<std::array<int, 3>> open; // side, location, sequence
	auto add = [&](uint8_t team, uint32_t blocked) {
		int side = 0;
		OnMain([&] { for(int s = 0; s < mainGame->Sides(); ++s) if(mainGame->CoreTeam(s) == team) side = s; });
		for(int z = 0; z < 16; ++z) if(z != 7 && !((blocked >> z) & 1)) open.push_back({ side, z < 8 ? LOCATION_MZONE : LOCATION_SZONE, z % 8 });
	};
	if(room->teams > 2) { for(int n = r.u8(); n > 0; --n) { const auto team = r.u8(); add(team - 8, r.get<uint16_t>()); } }
	else { add(asked, flag & 0xffff); add(1 - asked, flag >> 16); }
	if(open.empty() || count > 1) return false;
	auto pick = open[room->rng() % open.size()];
	for(auto& z : open) if(z[1] == LOCATION_MZONE && z[2] >= 5) pick = z; // the shared zones are the interesting ones
	if(room->teams > 2) { Frames(3); Settle(); }
	irr::core::position2di p;
	OnMain([&] {
		p = OnScreen(pick[1] == LOCATION_MZONE ? matManager.vFieldMzone[pick[0]][pick[2]] : matManager.getSzone()[pick[0]][pick[2]]);
	});
	static int pictures = 0;
	OnMain([&] { if(!mainGame->Resize(304, 0, 1024, 640).isPointInside(p)) Fail("the zone to click is out of sight"); });
	if(pictures++ < 2) Shot("07_zones" + std::to_string(pictures));
	int taken; { std::lock_guard<std::mutex> g(room_lock); taken = mate.taken; }
	ClickAt(p.X, p.Y);
	const auto clicked_at = GetTickCount64();
	while(GetTickCount64() - clicked_at < 5000) { Sleep(10); std::lock_guard<std::mutex> g(room_lock); if(mate.prompt != m || !mate.held || mate.taken != taken) {
		if(mate.held && mate.prompt == m) std::printf("  (the same question again: that card has already left the zone)\n"); std::printf("  clicked zone %x-%d of side %d\n", pick[1], pick[2], pick[0]); return true; } }
	Fail("clicking zone " + std::to_string(pick[1]) + "-" + std::to_string(pick[2]) + " of side " + std::to_string(pick[0]) + " did nothing");
	{ std::lock_guard<std::mutex> g(room_lock); std::printf("  teammate: %d answers of ours seen since the click, asked %d more times\n", mate.taken - taken, mate.tries); }
	Shot("missing_zone");
	ClientState();
	return false;
}

struct EndState { std::array<int, 4> lp{}, monsters{}; int turn{}; };
static EndState Now() {
	EndState e;
	OnMain([&] {
		std::lock_guard<epro::mutex> g(mainGame->gMutex);
		e.turn = mainGame->dInfo.turn;
		for(int s = 0; s < mainGame->Sides(); ++s) {
			// By team, as a replay may be watched from another side
			const auto team = mainGame->CoreTeam(s);
			e.lp[team] = mainGame->dInfo.lp[s];
			auto& z = mainGame->dField.mzone[s];
			e.monsters[team] = static_cast<int>(std::count_if(z.begin(), z.end(), [](auto* c) { return c != nullptr; }));
		}
	});
	return e;
}

static void WatchReplay(bool old_kind, const EndState& expected) {
	const char* name = old_kind ? "replay by replaying the answers" : "replay by messages";
	if(!Click(mainGame->btnReplayMode, "Replay")) return;
	Wait(900);
	OnMain([&] {
		mainGame->lstReplayList->setSelected(0);
		if(mainGame->lstReplayList->isDirectory(0)) mainGame->lstReplayList->setSelected(static_cast<irr::s32>(mainGame->lstReplayList->getItemCount()) - 1);
		irr::SEvent e{}; e.EventType = irr::EET_GUI_EVENT; e.GUIEvent.Caller = mainGame->lstReplayList; e.GUIEvent.EventType = irr::gui::EGET_LISTBOX_CHANGED;
		mainGame->device->postEventFromUser(e);
		mainGame->chkYrp->setChecked(old_kind);
		mainGame->ebRepStartTurn->setText(std::to_wstring(std::max(1, expected.turn)).data());
	});
	Wait(200);
	Shot(old_kind ? "12_replays_old" : "12_replays");
	if(!Click(mainGame->btnLoadReplay, "Load Replay")) return;
	if(!WaitFor([] { return mainGame->dInfo.isReplay && mainGame->dInfo.isInDuel; }, 8000, name)) return;
	Wait(3000);
	State(name);
	Shot(old_kind ? "13_replay_old" : "13_replay");
	// Not on the victory screen: Play would then also close the message at the end
	bool won = false; OnMain([&] { won = mainGame->dInfo.curMsg == MSG_WIN; });
	if(!won && Shown(mainGame->btnReplayPause) && !Shown(mainGame->wMessage)) {
		Click(mainGame->btnReplayPause, "Pause");
		Wait(1500);
		if(Shown(mainGame->btnReplayUndo) && !Shown(mainGame->wMessage)) {
			Click(mainGame->btnReplayUndo, "Step back");
			Wait(1500);
			State("one step back");
		}
		if(Shown(mainGame->btnReplayStart)) Click(mainGame->btnReplayStart, "Play");
	}
	EndState e;
	bool same = false;
	const bool ended = WaitFor([] { return mainGame->wMessage->isTrulyVisible(); }, 45000, "the end of the replay");
	if(!ended) ClientState();
	e = Now(); same = ended && e.lp == expected.lp && e.monsters == expected.monsters && e.turn == expected.turn;
	std::printf("  %s: turn %d of %d, LP %d %d %d, %s\n", name, e.turn, expected.turn, e.lp[0], e.lp[1], e.lp[2], same ? "reached the same end" : "ended DIFFERENTLY"); std::fflush(stdout);
	if(!same) { Fail(std::string(name) + " does not end like the duel"); Shot("missing_replay_end"); }
	if(Shown(mainGame->btnReplaySwap)) { Click(mainGame->btnReplaySwap, "Swap"); Wait(500); Shot(old_kind ? "14_replay_swapped_old" : "14_replay_swapped"); }
	for(int i = 0; i < 3 && Shown(mainGame->wMessage); ++i) { Click(mainGame->btnMsgOK, "OK"); Wait(900); }
	if(Shown(mainGame->btnReplayExit)) Click(mainGame->btnReplayExit, "Exit");
	WaitFor([] { return !mainGame->dInfo.isReplay && mainGame->wReplay->isVisible(); }, 5000, "the replay to close");
	Wait(800);
	Click(mainGame->btnReplayCancel, "Exit");
	Wait(800);
}

// An update whose files are taken away or cannot start: the old version stays, and the player is told
static void BlockedUpdate() {
	if(!WaitFor([] { return mainGame->wQuery->isTrulyVisible(); }, 15000, "the update question")) return;
	Wait(500);
	if(!Click(mainGame->btnYes, "Yes")) return;
	if(!WaitFor([] { return gClientUpdater->UpdateBlocked() && mainGame->wMessage->isTrulyVisible(); }, 30000, "the message about the blocked update")) return;
	Wait(500); Shot("20_update_blocked");
	if(Shown(mainGame->updateWindow)) Fail("the progress window is still there");
	if(!Click(mainGame->btnMsgOK, "OK")) return;
	Wait(500);
	if(!Shown(mainGame->wMainMenu)) Fail("no main menu after the message");
	Shot("21_update_menu");
}

// A teammate takes an action back while we look through a pile: the pile closes, and nothing in it is used again
static void UndoWhileBrowsing(Room& r, Bot& mate, const std::function<void()>& answer_one, const std::function<bool()>& menu) {
	for(const int location : { LOCATION_EXTRA, LOCATION_GRAVE }) {
		if(!menu()) return;
		{ std::lock_guard<std::mutex> g(room_lock); answer_one(); } // something to take back
		if(!menu()) return;
		Idle();
		bool open = false;
		OnMain([&] {
			for(int side = 0; side < mainGame->Sides() && !open; ++side) {
				const auto& pile = location == LOCATION_EXTRA ? mainGame->dField.extra[side] : mainGame->dField.grave[side];
				if(pile.empty()) continue;
				mainGame->dField.ShowPileDisplayCards(location, side);
				open = true;
			}
		});
		if(!open) { std::printf("  no pile %d to look through\n", location); continue; }
		Wait(600);
		irr::core::position2di p; OnMain([&] { p = mainGame->btnCardDisplay[2]->getAbsolutePosition().getCenter(); });
		Mouse(irr::EMIE_MOUSE_MOVED, p.X, p.Y); Frames(3);
		Shot(location == LOCATION_EXTRA ? "15_browse_extra" : "15_browse_grave");
		const auto before = r.undos_done;
		int left = 0, turn = 0; OnMain([&] { left = mainGame->dInfo.time_left[0]; turn = mainGame->dInfo.turn; });
		{ std::lock_guard<std::mutex> g(room_lock); const uint8_t ask = 0; mate.Send(CTOS_TEAM_UNDO, &ask, 1); }
		for(int i = 0; i < 150; ++i) { // the mouse keeps moving over the cards and the scroll bar
			Mouse(irr::EMIE_MOUSE_MOVED, p.X + (i % 5 - 2) * 125, p.Y + i % 7);
			OnMain([&] {
				irr::SEvent e{}; e.EventType = irr::EET_GUI_EVENT; e.GUIEvent.Caller = mainGame->scrDisplayList; e.GUIEvent.EventType = irr::gui::EGET_SCROLL_BAR_CHANGED;
				if(mainGame->scrDisplayList->isTrulyVisible()) mainGame->device->postEventFromUser(e);
			});
			Sleep(10);
		}
		Idle();
		const bool undone = r.undos_done > before;
		std::printf("  undo while browsing pile %d: %s\n", location, undone ? "done" : "nothing to undo");
		if(!undone) continue;
		if(Shown(mainGame->wCardDisplay)) Fail("the pile is still open after the undo");
		int left_after = 0, turn_after = 0; OnMain([&] { left_after = mainGame->dInfo.time_left[0]; turn_after = mainGame->dInfo.turn; });
		std::printf("  our clock: %d seconds in turn %d, %d in turn %d after the undo\n", left, turn, left_after, turn_after);
		if(left_after > left && turn_after == turn) Fail("the undo gave time back");
		CompareBoards("after the undo while browsing");
	}
}

static void Script(int teams, int size, uint32_t seed, int prompts, const std::string& mode) {
	const uint16_t port = static_cast<uint16_t>(21000 + seed % 10000);
	static constexpr ClientVersion version{ EXPAND_VERSION(CLIENT_VERSION) };
	const bool watching = mode == "observe", clicking = mode == "click";
	Wait(500);
	if(mode == "update") return BlockedUpdate();
	if(mode == "replay") { WatchReplay(false, {}); WatchReplay(true, {}); return; } // the first one in the replay folder
	if(!Click(mainGame->btnLanMode, "LAN mode")) return;
	Wait(400);
	OnMain([] { mainGame->ebNickName->setText(L"Me"); });
	if(!Click(mainGame->btnCreateHost, "Host")) return;
	Wait(400);
	OnMain([&] {
		if(mainGame->cbHostMode->getSelected() != Game::HOST_MODE_TEAM_PLAY) Fail("Team Play is not the default mode");
		if(teams > 2) mainGame->cbHostMode->setSelected(teams == 4 ? Game::HOST_MODE_FOUR_WAY : Game::HOST_MODE_THREE_WAY);
		irr::SEvent e{}; e.EventType = irr::EET_GUI_EVENT; e.GUIEvent.Caller = mainGame->cbHostMode; e.GUIEvent.EventType = irr::gui::EGET_COMBO_BOX_CHANGED;
		mainGame->device->postEventFromUser(e);
		mainGame->ebTeam1->setText(std::to_wstring(size).data());
		mainGame->ebTeam2->setText(std::to_wstring(size).data());
		mainGame->ebHostPort->setText(std::to_wstring(port).data());
		mainGame->ebTimeLimit->setText(L"180");
		mainGame->ebServerName->setText(L"Test room");
	});
	if(mode == "gone") OnMain([&] { mainGame->ebStartLP->setText(std::to_wstring(300 + seed % 4 * 500).data()); });
	OnMain([&] {
		if(mainGame->chkUndoAsk->isChecked() || !mainGame->chkUndoAsk->isVisible()) Fail("undo without asking must be the default, and shown for Team Play");
		mainGame->chkUndoAsk->setChecked(seed % 2 && mode != "click");
	});
	Shot("02_host");
	if(!Click(mainGame->btnHostConfirm, "OK")) return;
	if(!WaitFor([] { return mainGame->wHostPrepare->isVisible() && mainGame->dInfo.isInLobby; }, 5000, "the room")) return;
	Wait(800); // the window unfolds first
	static Room r(teams, size, seed);
	r.desires = seed >= 900; // face-down banished cards
	room = &r;
	const int seats = r.Seats();
	if(watching) {
		if(!Click(mainGame->btnHostPrepOB, "Spectate")) return;
		Wait(500);
		r.bots.resize(seats + 2);
	}
	const int first = 1, last = watching ? seats + 1 : seats; // the last one only watches
	const int spectator = last;
	for(int i = first; i <= last; ++i) {
		auto& b = r.bots[i]; b.id = i == spectator ? seats : watching ? 100 + i : i;
		if(!b.Connect(port)) { Fail("a player cannot connect"); return; }
		CTOS_JoinGame j{}; j.version = PRO_VERSION; j.version2 = version;
		b.Send(CTOS_JOIN_GAME, &j, sizeof(j));
		if(!r.Until([&] { return b.type >= 0; }, 5000, "a seat")) return;
	}
	std::thread(PumpThread).detach();
	{ std::lock_guard<std::mutex> g(room_lock); for(int i = first; i < spectator; ++i) { r.Deck(r.bots[i]); r.bots[i].Send(CTOS_HS_READY); } }
	if(!watching && !Click(mainGame->btnHostPrepReady, "Ready")) return;
	Wait(500);
	Shot("04_ready");
	hold = true;
	Bot& mate = r.bots[1];
	static std::atomic<bool> stop_menu{ false };
	r.may_answer = [clicking, &mate](Bot& b, const uint8_t* m) { return !hold && !(clicking && b.team == mate.team && (m[0] == MSG_SELECT_PLACE || (stop_menu && m[0] == MSG_SELECT_IDLECMD))); };
	r.release_filter = r.may_answer;
	r.out_and_gone = mode == "gone"; // knocked-out players leave, and the others undo a lot
	r.limit = r.out_and_gone ? 1 << 30 : 0; // else the simulated players ask for no undo themselves
	int next_out = teams - 1;
	r.client_picks = clicking;
	if(!Click(mainGame->btnHostPrepStart, "Start")) return;
	if(teams > 2) {
		Wait(500); Shot("04_dice_rolling");
		// Every teammate of the winner is asked; the duel starts with the first answer
		for(int t = 0; t < 300; ++t) {
			bool started = false; OnMain([&] { started = mainGame->dInfo.isStarted; });
			if(started) break;
			if(Shown(mainGame->wFTSelect) && clicking) {
				Wait(400); Shot("04_dice_pick");
				// Not simply clockwise: from some team on, backwards. Changes its mind about the first one once.
				uint8_t order[4]{};
				for(int i = 0; i < teams; ++i) order[i] = static_cast<uint8_t>((seed + teams - i) % teams);
				{ std::lock_guard<std::mutex> g(room_lock); r.order_pick = PackTeamOrder(order, teams); }
				Click(mainGame->btnFirstTeam[order[1]], "who goes first");
				Click(mainGame->btnFirstTeam[order[1]], "taking that back");
				for(int i = 0; i < teams - 1; ++i) {
					Click(mainGame->btnFirstTeam[order[i]], "the turn order");
					if(!i) { Wait(200); Shot("04_dice_pick_2"); }
				}
				break;
			}
			if(t == 12) Shot("04_dice_result");
			Wait(50);
		}
	}
	if(!WaitFor([] { return mainGame->dInfo.isInDuel; }, 8000, "the duel")) return;
	if(teams > 2) {
		int shown = 0, picked = 0;
		// The client is "in the duel" from the dice on: give the host's answer time to come back
		for(int t = 0; t < 500; ++t) {
			OnMain([&] { shown = PackTeamOrder(mainGame->dInfo.team_order, teams); });
			{ std::lock_guard<std::mutex> g(room_lock); picked = r.order_pick; }
			if(shown == picked) break;
			Sleep(10);
		}
		if(shown != picked) Fail("the client shows turn order " + std::to_string(shown) + " instead of " + std::to_string(picked));
	}
	if(teams == 2) { // rock-paper-scissors and who goes first
		for(int t = 0; t < 100; ++t) {
			if(Shown(mainGame->wHand)) Click(mainGame->btnHand[r.rng() % 3], "a hand");
			{ // it may be closing already: no failure then
				bool ready = false; irr::core::position2di p;
				OnMain([&] { ready = mainGame->wFTSelect->isTrulyVisible() && mainGame->btnFirst->isTrulyVisible() && mainGame->btnFirst->isEnabled(); p = mainGame->btnFirst->getAbsolutePosition().getCenter(); });
				if(ready) ClickAt(p.X, p.Y);
			}
			bool started = false; OnMain([&] { started = mainGame->dInfo.isStarted && mainGame->dField.deck[1].size() > 0; });
			if(started) break;
			Wait(100);
		}
	} else if(!WaitFor([] { return mainGame->dInfo.isStarted && mainGame->dInfo.turn > 0; }, 20000, "the first turn")) return;
	Wait(1500); Idle();
	State("start");
	Shot("05_start");
	CompareBoards("at the start");
	CheckHover();
	if(teams > 2) {
		CheckView();
		// Play on with only our field, or another one: whatever is to be clicked has to come into sight
		if(clicking) { OnMain([&] { mainGame->ShowSideOnly(seed % 2 ? 0 : 1); }); Settle(); }
	}
	Mouse(irr::EMIE_MOUSE_MOVED, 480, 634); // off the zones
	const int steps = 4;
	int zones = 0, zones_asked = 0;
	int chain_off_turn = 0, tips = 0;
	for(int i = 1; (i <= steps || (clicking && zones < 3 && i <= 12)) && !r.bots[spectator].over; ++i) {
		int target;
		{ std::lock_guard<std::mutex> g(room_lock); target = r.prompts + prompts / steps; }
		hold = false;
		for(int t = 0; t < 2000; ++t) {
			Sleep(10);
			bool zone = false;
			if(r.out_and_gone && t % 10 == 0) {
				int own = 0; OnMain([&] { own = mainGame->CoreTeam(0); });
				{ std::lock_guard<std::mutex> g(room_lock); r.OutAndGone(next_out, 1, own); }
				bool asked = false; OnMain([&] { asked = DuelClient::team_undo_query && mainGame->btnYes->isTrulyVisible(); });
				if(asked) Click(mainGame->btnYes, "Yes, undo");
			}
			{ std::lock_guard<std::mutex> g(room_lock); if(r.prompts >= target || r.bots[spectator].over) break; zone = clicking && Asked(mate) == MSG_SELECT_PLACE; }
			if(zone) { ++zones_asked; Idle(); if(ClickZone(mate)) ++zones; else { std::lock_guard<std::mutex> g(room_lock); if(mate.held) { answer(mate.prompt.data(), teams, r.rng, mate.tries, mate.out); r.Answer(mate); } } }
		}
		hold = true;
		Idle();
		const auto name = "after " + std::to_string(r.prompts) + " prompts";
		State(name.c_str());
		Shot("06_play" + std::to_string(i));
		// The mouse over each team's name: total ATK and restrictions
		for(int side = 0; side < teams && !r.bots[spectator].over; ++side) {
			irr::core::vector2di at; OnMain([&] { at = (teams > 2 ? mainGame->TeamPanelRect(side) : side ? mainGame->Resize(689, 8, 991, 51) : mainGame->Resize(327, 8, 630, 51)).getCenter(); });
			bool restricted = false;
			Mouse(irr::EMIE_MOUSE_MOVED, 480, 634); Frames(1); Mouse(irr::EMIE_MOUSE_MOVED, at.X, at.Y); Frames(2);
			OnMain([&] {
				restricted = false; int64_t want = 0;
				for(auto* c : mainGame->dField.mzone[side]) if(c && (c->position & POS_FACEUP_ATTACK)) want += std::max(0, c->attack);
				const std::wstring tip = mainGame->stTip->isVisible() ? mainGame->stTip->getText() : L"";
				if(tip.find(epro::format(L"Total ATK: {} ", want)) == std::wstring::npos) Fail("no total ATK over a team's name");
				restricted = tip.find(L"No restrictions") == std::wstring::npos;
				std::printf("  tip of side %d: %s\n", side, BufferIO::EncodeUTF8(tip).data());
			});
			if(restricted && tips++ < 3) Shot("06_tip" + std::to_string(i) + "_" + std::to_string(side));
		}
		Mouse(irr::EMIE_MOUSE_MOVED, 480, 634); Frames(1);
		// "Chain off" ends when the own turn begins
		OnMain([&] {
			auto* off = mainGame->btnChainIgnore;
			if(mainGame->dInfo.player_type >= mainGame->dInfo.team1 + mainGame->dInfo.team2) return;
			if(chain_off_turn && mainGame->dInfo.team_turn_mine && mainGame->dInfo.turn > chain_off_turn) {
				std::printf("  own turn: chain off is %s\n", off->isPressed() ? "still on" : "back to normal");
				if(off->isPressed()) Fail("chain off outlasts the start of the own turn");
				chain_off_turn = 0;
			} else if(!mainGame->dInfo.team_turn_mine) {
				off->setPressed(true); off->setSubElement(true); chain_off_turn = mainGame->dInfo.turn;
			}
		});
		if(r.bots[spectator].over) break;
		CompareBoards(name.c_str());
		DrawingSpeed(400);
	}
	if(r.out_and_gone) std::printf("  undone after somebody left: %d\n", r.undone_after_leaving);
	if(r.bots[spectator].over) std::printf("  the duel ended early: %s\n", r.retries ? "too many wrong answers" : "won");
	if(clicking && !r.bots[spectator].over) {
		std::printf("  %d zones clicked, %d asked\n", zones, zones_asked);
		if(!zones && zones_asked) Fail("no zone was clicked");
		// Our action menu: undo, then the End Phase button
		stop_menu = true; hold = false;
		auto Menu = [&] {
			for(int t = 0; t < 2500; ++t) {
				Sleep(10);
				std::lock_guard<std::mutex> g(room_lock);
				if(r.bots[spectator].over) return false;
				if(Asked(mate) == MSG_SELECT_IDLECMD) return true;
				if(Asked(mate) == MSG_SELECT_PLACE) { answer(mate.prompt.data(), teams, r.rng, mate.tries, mate.out); r.Answer(mate); }
			}
			return false;
		};
		UndoWhileBrowsing(r, mate, [&] { answer(mate.prompt.data(), teams, r.rng, mate.tries, mate.out); r.Answer(mate); }, Menu);
		if(Menu()) {
			// One action, so that there is something to take back
			{ std::lock_guard<std::mutex> g(room_lock); answer(mate.prompt.data(), teams, r.rng, mate.tries, mate.out); r.Answer(mate); }
			if(Menu()) {
				Idle();
				const auto before = r.undos_done;
				bool mine = false; OnMain([&] { mine = mainGame->btnTeamUndo->isTrulyVisible() && mainGame->btnTeamUndo->isEnabled(); });
				std::printf("  Undo button %s\n", mine ? "ready" : "not available");
				if(mine && !r.bots[spectator].over) {
					Shot("08_menu");
					Click(mainGame->btnTeamUndo, "Undo");
					Wait(1500); Idle();
					hold = true; Idle();
					std::printf("  undo: %s\n", r.undos_done > before ? "done" : r.undos_rejected ? "refused" : "nothing happened");
					bool nothing = false; OnMain([&] { nothing = !std::wcscmp(mainGame->stHintMsg->getText(), L"Nothing to undo this turn"); }); // the action before ended the turn
					if(r.undos_done == before && !r.undos_rejected && !nothing) Fail("the undo went nowhere");
					Shot("09_after_undo");
					CompareBoards("after the undo");
					hold = false;
				}
			}
			if(Menu()) {
				Idle();
				if(Shown(mainGame->btnEP)) {
					Shot("09_end_phase");
					OnMain([] { auto p = mainGame->btnEP->getAbsolutePosition().getCenter(); auto* e = mainGame->env->getRootGUIElement()->getElementFromPoint(p);
						std::printf("  End Phase at %d,%d: message %d, on top %s type %d id %d, fading %d, catching up %d\n", p.X, p.Y, mainGame->dInfo.curMsg, e == mainGame->btnEP ? "the button" : "something else", e ? e->getType() : -1, e ? e->getID() : -1, (int)mainGame->fadingList.size(), mainGame->dInfo.isCatchingUp); });
					const int turn_before = Now().turn;
					int prompts_before; { std::lock_guard<std::mutex> g(room_lock); prompts_before = r.prompts; }
					Click(mainGame->btnEP, "End Phase"); Wait(800); Shot("09_end_phase_after");
					std::lock_guard<std::mutex> g(room_lock);
					if(!r.bots[spectator].over && Asked(mate) == MSG_SELECT_IDLECMD && Shown(mainGame->btnEP) && Now().turn == turn_before
						&& r.prompts == prompts_before) { // else somebody responded with an effect, and the Main Phase goes on
						Fail("the End Phase button did nothing");
						std::printf("  teammate: prompt %d asked %d times\n", mate.prompt[0], mate.tries + 1);
						OnMain([] { std::printf("  now: message %d, End Phase %s, hint %s \"%ls\", turn %d\n", mainGame->dInfo.curMsg, mainGame->btnEP->isTrulyVisible() ? "shown" : "hidden", mainGame->stHintMsg->isVisible() ? "shown" : "hidden", mainGame->stHintMsg->getText(), mainGame->dInfo.turn); });
					} else std::printf("  End Phase clicked\n");
				} else std::printf("  End Phase not allowed now\n");
			}
		} else if(!r.bots[spectator].over) Fail("our turn never came");
		stop_menu = false; hold = true; Idle();
	}
	if(r.desires) { std::printf("  face-down banished cards of our team compared: up to %d; %d of other teams looked at, %d shown\n", face_down_seen, r.face_down_checked, r.leaks); if(r.leaks) Fail("hidden cards were sent to another team"); if(!face_down_seen) Fail("nothing was banished face-down"); }
	// The other teams give up, the one after us first
	EndState end = Now();
	if(!r.bots[spectator].over) {
		for(int side = 1; side < teams; ++side) {
			uint8_t team = 0; OnMain([&] { team = mainGame->CoreTeam(side); });
			end = Now();
			{ std::lock_guard<std::mutex> g(room_lock); for(int i = first; i < spectator; ++i) if(r.bots[i].team == team) { r.bots[i].Send(CTOS_SURRENDER); break; } }
			if(side == teams - 1) break;
			// An undo right after it went out goes back to just before that: the next action takes it out again
			for(int again = 0; again < 8; ++again) {
				const auto undos = r.undos_done;
				hold = false;
				for(int t = 0; t < 1500; ++t) { Sleep(10); std::lock_guard<std::mutex> g(room_lock); if(r.team_out[team] || r.bots[spectator].over) break;
					if(clicking && mate.held) { answer(mate.prompt.data(), teams, r.rng, mate.tries, mate.out); r.Answer(mate); } }
				hold = true;
				Idle();
				if(r.team_out[team] || r.bots[spectator].over || r.undos_done == undos) break;
				std::printf("  team %d was out, and an undo went back to before that\n", team);
			}
			State("a team gave up");
			Shot("10_team_out");
			if(!r.team_out[team] && !r.bots[spectator].over) { // over: it was the last one but one
				Fail("the team that gave up is still in");
				std::lock_guard<std::mutex> g(room_lock);
				std::printf("  team %d; %d prompts, %d undos done, %d asked\n", team, r.prompts, r.undos_done, r.undos_asked);
				for(auto& b : r.bots) std::printf("  bot %d: team %d, open %d, over %d, catching %d, held %d, prompt %d\n", b.id, b.team, b.open, b.over, b.catching, b.held, b.prompt.empty() ? -1 : b.prompt[0]);
			}
			if(!r.bots[spectator].over) CompareBoards("with a team out");
		}
	}
	// Result, saving the replay, no rematch
	bool saved = false;
	Shot("11_result");
	bool final_board = false;
	for(int t = 0; t < 200; ++t) {
		Wait(100);
		if(!final_board && Shown(mainGame->wFileSave)) { end = Now(); final_board = true; }
		if(watching && t == 60) { std::lock_guard<std::mutex> g(room_lock); const uint8_t no = 0; for(int i = first; i < spectator; ++i) r.bots[i].Send(CTOS_REMATCH_RESPONSE, &no, 1); }
		if(t % 8 == 7 && Shown(mainGame->wFileSave)) { OnMain([] { mainGame->ebFileSaveName->setText(L"test duel"); }); Click(mainGame->btnFileSaveYes, "Save"); saved = true; continue; }
		if(t % 8 == 3 && Shown(mainGame->wQuery)) { Click(mainGame->btnNo, "No rematch"); continue; }
		if(t % 8 == 5 && Shown(mainGame->wMessage)) { Click(mainGame->btnMsgOK, "OK"); continue; }
		if(Shown(mainGame->wLanWindow)) break;
	}
	stop_pump = true;
	Wait(1000);
	OnMain([] {
		struct { irr::gui::IGUIElement* w; irr::gui::IGUIStaticText* t; const char* n; } open[] = { { mainGame->wMessage, mainGame->stMessage, "message" }, { mainGame->wQuery, mainGame->stQMessage, "question" } };
		for(auto& o : open) if(o.w->isVisible()) std::printf("  left open: %s \"%ls\"\n", o.n, o.t->getText());
		for(auto* e : mainGame->env->getRootGUIElement()->getChildren()) if(e->isTrulyVisible()) std::printf("  window type %d id %d %d,%d %ls\n", e->getType(), e->getID(), e->getAbsolutePosition().UpperLeftCorner.X, e->getAbsolutePosition().UpperLeftCorner.Y, e->getText());
	});
	if(Shown(mainGame->wMessage)) Click(mainGame->btnMsgOK, "OK");
	if(!saved) Fail("no replay was offered");
	if(!Shown(mainGame->wLanWindow)) { Fail("not back in the menu"); Shot("missing_menu"); return; }
	Wait(800);
	Click(mainGame->btnJoinCancel, "Cancel");
	Wait(500);
	Wait(500);
	WatchReplay(false, end);
	WatchReplay(true, end);
	Shot("15_menu_again");
}
