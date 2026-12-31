// The real client in a window that is never shown, clicking its way through a room and a duel with simulated players.
// Usage: teamplay_client_test.exe <workspace root> <teams> <duelists> <seed> <prompts> [observe]
// Run it in a folder prepared by the runner (its own config, no sound, no Discord, no downloads).
// Pictures of what the window would show are written to ./shots: they come from the game's own frame, never from the screen.
#include "teamplay_bots.h"
args_t cli_args;
namespace ygo { extern epro::thread::id main_thread_id; epro::thread::id main_thread_id = Utils::GetCurrThreadId(); }
#include <d3d9.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#include <atomic>
#include <csignal>
#include <exception>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <irrlicht.h>
#include <IVideoDriver.h>
#include <IGUIElement.h>
#include <IGUIButton.h>
#include <IGUIComboBox.h>
#include <IGUIEditBox.h>
#include <IGUIWindow.h>
#include <IGUIStaticText.h>
#include <ISceneManager.h>
#include <ISceneCollisionManager.h>
#include "client_card.h"
#include "client_updater.h"
#include "client_field.h"
#include "duelclient.h"
#include "materials.h"
#include "replay_mode.h"
#include "menu_handler.h"
#include "joystick_wrapper.h"
#include "CGUIFileSelectListBox/CGUIFileSelectListBox.h"
#include "CGUIImageButton/CGUIImageButton.h"

static HWND hidden_window;
namespace irr {
static IrrlichtDevice* HiddenDevice(SIrrlichtCreationParameters params) {
	WNDCLASSW wc{};
	wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandle(nullptr); wc.lpszClassName = L"TeamPlayHiddenTest";
	RegisterClassW(&wc);
	hidden_window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Team Play test", WS_POPUP, 0, 0, 1024, 640, nullptr, nullptr, wc.hInstance, nullptr);
	params.WindowId = hidden_window;
	params.Vsync = false;
	return createDeviceEx(params);
}
}
#undef MessageBox
#define MessageBox(owner, text, title, flags) (std::printf("ERROR WINDOW: %ls\n", text), std::fflush(stdout))
#define createDeviceEx HiddenDevice
#include "utils_gui.cpp"
#undef createDeviceEx
#undef MessageBox

int edopro_main(const args_t& args);

// ---- Work to do on the game's own thread, once per frame and outside its lock
static std::mutex work_lock;
static std::condition_variable work_done;
static std::deque<std::function<void()>> work;
static std::atomic<long> frames{ 0 };
static void OnMain(std::function<void()> f) {
	bool done = false;
	std::unique_lock<std::mutex> l(work_lock);
	work.push_back([&] { f(); std::lock_guard<std::mutex> g(work_lock); done = true; work_done.notify_all(); });
	work_done.wait(l, [&] { return done; });
}
JWrapper::JWrapper(irr::IrrlichtDevice*) {}
JWrapper::~JWrapper() {}
void JWrapper::ProcessEvents() {
	++frames;
	for(;;) {
		std::function<void()> f;
		{ std::lock_guard<std::mutex> g(work_lock); if(work.empty()) return; f = std::move(work.front()); work.pop_front(); }
		f();
	}
}

// ---- Pictures: the game draws into a surface of ours, which is saved between two frames
static IDirect3DSurface9* canvas;
static void HookPictures() {
	auto* dev = mainGame->driver->getExposedVideoData().D3D9.D3DDev9;
	IDirect3DSurface9* back = nullptr;
	D3DSURFACE_DESC desc{};
	if(FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&desc))
	   || FAILED(dev->CreateRenderTarget(desc.Width, desc.Height, desc.Format, desc.MultiSampleType, desc.MultiSampleQuality, FALSE, &canvas, nullptr))
	   || FAILED(dev->SetRenderTarget(0, canvas)))
		Fail("no surface for pictures");
	if(back) back->Release();
}
static bool SavePicture(const std::string& name) {
	auto* dev = mainGame->driver->getExposedVideoData().D3D9.D3DDev9;
	IDirect3DSurface9 *now = nullptr, *copy = nullptr;
	D3DSURFACE_DESC desc{};
	D3DLOCKED_RECT r;
	bool ok = SUCCEEDED(dev->GetRenderTarget(0, &now)) && SUCCEEDED(now->GetDesc(&desc))
		&& SUCCEEDED(dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr))
		&& SUCCEEDED(dev->GetRenderTargetData(now, copy)) && SUCCEEDED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY));
	if(ok) {
		BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
		ih.biSize = sizeof(ih); ih.biWidth = desc.Width; ih.biHeight = -static_cast<LONG>(desc.Height); ih.biPlanes = 1; ih.biBitCount = 32;
		fh.bfType = 0x4d42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + desc.Width * desc.Height * 4;
		std::ofstream out("shots/" + name + ".bmp", std::ios::binary);
		out.write(reinterpret_cast<char*>(&fh), sizeof(fh)); out.write(reinterpret_cast<char*>(&ih), sizeof(ih));
		for(UINT y = 0; y < desc.Height; ++y) out.write(static_cast<char*>(r.pBits) + y * r.Pitch, desc.Width * 4);
		copy->UnlockRect();
	}
	if(copy) copy->Release();
	if(now) now->Release();
	return ok;
}

// The host's duel, to compare the client's board with
template<auto Member> struct Reveal { friend DuelMode** HostDuel() { return Member; } };
DuelMode** HostDuel();
template struct Reveal<&NetServer::duel_mode>;

template<auto Member> struct RevealQueue { friend std::deque<std::vector<uint8_t>>* ClientQueue() { return Member; } };
std::deque<std::vector<uint8_t>>* ClientQueue();
template struct RevealQueue<&DuelClient::to_analyze>;
template<auto Member> struct RevealBusy { friend epro::mutex* ClientBusy() { return Member; } };
epro::mutex* ClientBusy();
template struct RevealBusy<&DuelClient::analyzeMutex>;

static void Wait(int ms) { Sleep(ms); }
static void Frames(long n) { const long until = frames + n; while(frames < until) Sleep(1); }
static void Shot(const std::string& name) {
	Frames(3);
	bool ok = false;
	OnMain([&] { ok = SavePicture(name); });
	std::printf("  %s %s\n", ok ? "picture" : "NO picture", name.c_str()); std::fflush(stdout);
}
static void Mouse(irr::EMOUSE_INPUT_EVENT what, int x, int y) {
	OnMain([=] {
		irr::SEvent e{};
		e.EventType = irr::EET_MOUSE_INPUT_EVENT; e.MouseInput.Event = what; e.MouseInput.X = x; e.MouseInput.Y = y;
		e.MouseInput.ButtonStates = what == irr::EMIE_LMOUSE_PRESSED_DOWN ? irr::EMBSM_LEFT : 0;
		mainGame->device->postEventFromUser(e);
	});
}
static void ClickAt(int x, int y) { Mouse(irr::EMIE_MOUSE_MOVED, x, y); Frames(1); Mouse(irr::EMIE_LMOUSE_PRESSED_DOWN, x, y); Frames(1); Mouse(irr::EMIE_LMOUSE_LEFT_UP, x, y); Frames(2); }
static bool Shown(irr::gui::IGUIElement* e) { bool v = false; OnMain([&] { v = e->isTrulyVisible(); }); return v; }
static bool Click(irr::gui::IGUIElement* e, const char* what) {
	bool ok = false; irr::core::position2di p;
	OnMain([&] { ok = e->isTrulyVisible() && e->isEnabled(); p = e->getAbsolutePosition().getCenter(); });
	if(!ok) { Fail(std::string("cannot click ") + what); return false; }
	ClickAt(p.X, p.Y);
	return true;
}
static bool WaitFor(const std::function<bool()>& f, int ms, const char* what) {
	for(int t = 0; t < ms; t += 10) { bool v = false; OnMain([&] { v = f(); }); if(v) return true; Sleep(10); }
	Fail(std::string("waited in vain for ") + what);
	Shot(std::string("missing_") + std::to_string(frames.load()));
	return false;
}
static Room* room;
static bool Shown(irr::gui::IGUIElement* e);
static bool Click(irr::gui::IGUIElement* e, const char* what);
// Until the client has shown everything it was sent
static void Idle() {
	int quiet = 0; size_t left = 0, before = 0;
	auto moved = GetTickCount64(); // when the number of messages last changed
	if(room && room->bots.back().over) { Wait(3000); return; } // it waits for the replay to be saved
	for(int t = 0; quiet < 40 && GetTickCount64() - moved < 20000; ++t) {
		if(room && room->bots.back().over) { Wait(3000); return; }
		Sleep(10); OnMain([&] { left = ClientQueue()->size(); });
		if(ClientBusy()->try_lock()) ClientBusy()->unlock(); else ++left; // still showing one
		if(left != before || !left) { before = left; moved = GetTickCount64(); }
		quiet = left ? 0 : quiet + 1;
		// Windows that only want an OK
		if(left && t % 60 == 59) {
			if(Shown(mainGame->wCardDisplay)) Click(mainGame->btnDisplayOK, "OK");
			else if(Shown(mainGame->wMessage)) Click(mainGame->btnMsgOK, "OK");
			else if(mainGame->dInfo.curMsg == MSG_CONFIRM_CARDS && Shown(mainGame->wCardSelect) && Shown(mainGame->btnSelectOK)) Click(mainGame->btnSelectOK, "OK"); // several cards from a Deck
		}
	}
	if(quiet < 40) OnMain([] {
		auto* e = mainGame->btnDisplayOK; const auto p = e->getAbsolutePosition().getCenter(); auto* top = mainGame->env->getRootGUIElement()->getElementFromPoint(p); auto* focus = mainGame->env->getFocus();
		std::printf("  message %d, cards shown %d (enabled %d, button %d), message window %d, fading %d, on top type %d id %d%s, focus type %d id %d\n", mainGame->dInfo.curMsg, mainGame->wCardDisplay->isTrulyVisible(), mainGame->wCardDisplay->isEnabled(), e->isTrulyVisible() && e->isEnabled(),
			mainGame->wMessage->isTrulyVisible(), (int)mainGame->fadingList.size(), top ? top->getType() : -1, top ? top->getID() : -1, top == e ? " (OK)" : "", focus ? focus->getType() : -1, focus ? focus->getID() : -1);
	});
	if(quiet < 40) Fail("the client is stuck with " + std::to_string(left) + " messages to show");
}
static irr::core::position2di OnScreen(const irr::video::S3DVertex* quad) {
	irr::core::vector3df c;
	for(int i = 0; i < 4; ++i) c += quad[i].Pos;
	c /= 4.f;
	return mainGame->smgr->getSceneCollisionManager()->getScreenCoordinatesFrom3DPosition(c, mainGame->camera);
}
// Every zone on the board: pointing at its middle has to find that zone
// (only = one side, whose zones must also be in sight and clear of everything else on the screen)
static void CheckHover(int only = -1) {
	int bad = 0, all = 0;
	OnMain([&] {
		auto& field = mainGame->dField;
		auto check = [&](const irr::video::S3DVertex* quad, int side, int location, uint32_t sequence, const char* name) {
			const auto p = OnScreen(quad);
			if(only >= 0) {
				if(side != only) return;
				auto* root = mainGame->env->getRootGUIElement();
				const auto board = mainGame->Resize(304, 0, 1024, 615);
				auto* top = root->getElementFromPoint(p);
				if(!board.isPointInside(p) || (top != root && top != mainGame->wPhase)) {
					++bad;
					std::printf("    %s %u of side %d at %d,%d is covered (type %d id %d)\n", name, sequence, side, p.X, p.Y, top ? top->getType() : -1, top ? top->getID() : -1);
				}
			}
			field.GetHoverField(irr::core::vector2di(p.X, p.Y));
			++all;
			if(field.hovered_location == LOCATION_HAND) return; // a card in hand on top
			const bool shared = location == LOCATION_MZONE && sequence >= 5;
			if(field.hovered_location != location || (!shared && (field.hovered_controler != side || ((location & (LOCATION_MZONE | LOCATION_SZONE)) && field.hovered_sequence != sequence)))) {
				++bad;
				std::printf("    %s of side %d zone %u at %d,%d: found side %d location %x zone %u\n", name, side, sequence, p.X, p.Y, field.hovered_controler, field.hovered_location, field.hovered_sequence);
			}
		};
		for(int s = 0; s < mainGame->Sides(); ++s) {
			for(uint32_t i = 0; i < 7; ++i) check(matManager.vFieldMzone[s][i], s, LOCATION_MZONE, i, "Monster Zone");
			for(uint32_t i = 0; i < 6; ++i) check(matManager.getSzone()[s][i], s, LOCATION_SZONE, i, "Spell & Trap Zone");
			check(matManager.getDeck()[s], s, LOCATION_DECK, 0, "Deck"); check(matManager.getExtra()[s], s, LOCATION_EXTRA, 0, "Extra Deck");
			check(matManager.getGrave()[s], s, LOCATION_GRAVE, 0, "GY"); check(matManager.getRemove()[s], s, LOCATION_REMOVED, 0, "banished pile");
		}
	});
	std::printf("  pointing: %d zones checked, %d wrong\n", all, bad);
	if(bad) Fail("pointing at a zone finds another one");
}

// Three or four teams: zooming, moving, one team's field and back
static Game::BoardView View() { Game::BoardView v; OnMain([&] { v = mainGame->board_view; }); return v; }
static void Settle() { WaitFor([] { return mainGame->board_view == mainGame->board_view_target; }, 3000, "the board to stop moving"); Frames(2); }
static void Drag(int x1, int y1, int x2, int y2) {
	Mouse(irr::EMIE_MOUSE_MOVED, x1, y1); Mouse(irr::EMIE_LMOUSE_PRESSED_DOWN, x1, y1); Frames(1);
	for(int i = 1; i <= 5; ++i) {
		OnMain([=] {
			irr::SEvent e{}; e.EventType = irr::EET_MOUSE_INPUT_EVENT; e.MouseInput.Event = irr::EMIE_MOUSE_MOVED; e.MouseInput.ButtonStates = irr::EMBSM_LEFT;
			e.MouseInput.X = x1 + (x2 - x1) * i / 5; e.MouseInput.Y = y1 + (y2 - y1) * i / 5; mainGame->device->postEventFromUser(e);
		});
		Frames(1);
	}
	Mouse(irr::EMIE_LMOUSE_LEFT_UP, x2, y2); Frames(2);
}
static void Key(irr::EKEY_CODE key) {
	OnMain([=] {
		mainGame->env->setFocus(mainGame->env->getRootGUIElement());
		for(bool down : { true, false }) { irr::SEvent e{}; e.EventType = irr::EET_KEY_INPUT_EVENT; e.KeyInput.Key = key; e.KeyInput.PressedDown = down; mainGame->device->postEventFromUser(e); }
	});
}
static void CheckView() {
	int sides = 0; OnMain([&] { sides = mainGame->Sides(); });
	auto Where = [](int side, int zone) { irr::core::position2di p; OnMain([&] { p = OnScreen(matManager.vFieldMzone[side][zone]); }); return p; };
	// The wheel: what is under the mouse stays there
	const auto before = Where(0, 1);
	for(int i = 0; i < 4; ++i) OnMain([&] {
		irr::SEvent e{}; e.EventType = irr::EET_MOUSE_INPUT_EVENT; e.MouseInput.Event = irr::EMIE_MOUSE_WHEEL; e.MouseInput.Wheel = 1.f; e.MouseInput.X = before.X; e.MouseInput.Y = before.Y;
		mainGame->device->postEventFromUser(e);
	});
	Settle();
	const auto after = Where(0, 1);
	if(View().zoom < 1.5f) Fail("the wheel does not zoom");
	if(std::abs(after.X - before.X) > 2 || std::abs(after.Y - before.Y) > 2) Fail("zooming moves the point under the mouse");
	Shot("05_view_wheel");
	Drag(620, 300, 680, 350);
	const auto moved = Where(0, 1);
	if(std::abs(moved.X - after.X - 60) > 2 || std::abs(moved.Y - after.Y - 50) > 2) { std::printf("    moved by %d,%d\n", moved.X - after.X, moved.Y - after.Y); Fail("the board does not follow the mouse"); }
	Drag(620, 300, 623, 302); // an unsteady click
	if(Where(0, 1) != moved) Fail("a click moves the board");
	for(int i = 0; i < 6; ++i) Drag(980, 300, 320, 300); // it can't be lost
	bool seen = false;
	OnMain([&] { for(int s = 0; s < sides; ++s) for(int z = 0; z < 7; ++z) seen = seen || mainGame->Resize(304, 0, 1024, 640).isPointInside(OnScreen(matManager.vFieldMzone[s][z])); });
	if(!seen) Fail("the board was moved out of sight");
	Click(mainGame->btnViewMine, "My field"); Settle();
	Shot("05_view_mine");
	CheckHover(0);
	for(int s = 1; s < sides; ++s) {
		irr::core::position2di p; int number = 0;
		OnMain([&] { p = mainGame->TeamPanelRect(s).getCenter(); number = mainGame->dInfo.LobbyTeam(mainGame->CoreTeam(s)); });
		if(s == 1) ClickAt(p.X, p.Y); else Key(static_cast<irr::EKEY_CODE>(irr::KEY_KEY_0 + number));
		Settle();
		Shot("05_view_side" + std::to_string(s));
		int shown = -1; OnMain([&] { shown = mainGame->board_view_side; });
		if(shown != s) Fail("side " + std::to_string(s) + " cannot be shown by itself");
		CheckHover(s);
		if(s == 1) { ClickAt(p.X, p.Y); Settle(); if(View() != Game::BoardView{}) Fail("clicking the panel again does not show every field"); }
	}
	const float zoom = View().zoom;
	Click(mainGame->btnViewIn, "+"); Settle(); if(View().zoom <= zoom) Fail("+ does not zoom in");
	Click(mainGame->btnViewOut, "-"); Click(mainGame->btnViewOut, "-"); Settle();
	if(View().zoom >= zoom) Fail("the buttons do not zoom");
	Click(mainGame->btnViewFull, "Full field"); Settle();
	if(View() != Game::BoardView{}) Fail("the full field is not shown again");
	if(Where(0, 1) != before) Fail("the full field is not where it was");
	std::printf("  board view checked\n");
}

static std::mutex room_lock;
static std::atomic<bool> hold{ false }, stop_pump{ false };
static void PumpThread() {
	while(!stop_pump) { bool any; { std::lock_guard<std::mutex> g(room_lock); any = room->Pump(); if(!hold) room->Release(); } if(!any) Sleep(2); }
}
// The board the client shows against the one in the host's engine; nobody may be answering meanwhile
static int face_down_seen = 0; // most face-down banished cards of our own team at once
static void CompareBoards(const char* when) {
	int wrong = 0;
	for(int attempt = 0; attempt < 40; ++attempt) {
		Sleep(100);
		wrong = 0;
		const bool report = attempt == 39;
		OnMain([&] {
			auto* host = *HostDuel();
			if(!host || !host->pduel || !mainGame->dInfo.isInDuel) return;
			std::lock_guard<epro::mutex> g(mainGame->gMutex);
			auto& f = mainGame->dField;
			for(int s = 0; s < mainGame->Sides(); ++s) {
				const auto team = static_cast<uint8_t>(mainGame->CoreTeam(s));
				const struct { const char* name; uint32_t loc; std::vector<ClientCard*>& cards; } lists[] = {
					{ "Deck", LOCATION_DECK, f.deck[s] }, { "hand", LOCATION_HAND, f.hand[s] }, { "Monster Zones", LOCATION_MZONE, f.mzone[s] }, { "Spell & Trap Zones", LOCATION_SZONE, f.szone[s] },
					{ "GY", LOCATION_GRAVE, f.grave[s] }, { "banished", LOCATION_REMOVED, f.remove[s] }, { "Extra Deck", LOCATION_EXTRA, f.extra[s] } };
				for(auto& l : lists) {
					const auto mine = static_cast<uint32_t>(std::count_if(l.cards.begin(), l.cards.end(), [](auto* c) { return c != nullptr; }));
					const auto real = host->pduel->DuelQueryCount(team, l.loc);
					if(mine != real) { ++wrong; if(report) std::printf("    side %d (team %d) %s: %u shown, %u in the duel\n", s, team, l.name, mine, real); continue; }
					// Cards our side may look at at any time, on anybody's turn: which ones they are
					if(l.loc != LOCATION_GRAVE && (s != 0 || mainGame->dInfo.IsObserver() || l.loc == LOCATION_DECK)) continue;
					uint32_t len = 0;
					OCG_QueryInfo info{ QUERY_CODE, team, l.loc };
					const auto* found = static_cast<const uint8_t*>(host->pduel->DuelQueryLocation(&len, &info));
					if(!len) continue;
					// For each card { size, flag, value }..., the last flag being QUERY_END; just a size of 0 for an empty zone
					size_t at = 0; int unknown = 0, face_down = 0;
					for(uint32_t i = 4; i + 2 <= len && at < l.cards.size();) {
						const auto* card = l.cards[at++];
						uint32_t code = 0; bool empty = false;
						for(;;) {
							uint16_t part; std::memcpy(&part, found + i, 2); i += 2;
							if(!part) { empty = true; break; }
							uint32_t flag; std::memcpy(&flag, found + i, 4);
							if(flag == QUERY_CODE) std::memcpy(&code, found + i + 4, 4);
							i += part;
							if(flag == QUERY_END) break;
						}
						if(!card || empty) continue;
						if(card->code != code) ++unknown;
						if(l.loc == LOCATION_REMOVED && (card->position & POS_FACEDOWN)) ++face_down;
					}
					face_down_seen = std::max(face_down_seen, face_down);
					if(unknown) { ++wrong; if(report) std::printf("    side %d (team %d) %s: %d of %d cards are not the ones in the duel (%d face-down)\n", s, team, l.name, unknown, (int)at, face_down); }
				}
			}
		});
		if(!wrong) break;
	}
	std::printf("  boards compared %s: %s\n", when, wrong ? "DIFFERENT" : "same"); std::fflush(stdout);
	if(wrong) Fail(std::string("the client's board differs ") + when);
}
static void State(const char* when) {
	OnMain([&] {
		auto& d = mainGame->dInfo;
		std::printf("  %s: turn %d, sides %d, my team %d, LP", when, d.turn, mainGame->Sides(), d.my_team);
		for(int s = 0; s < mainGame->Sides(); ++s) std::printf(" %d%s%s", d.lp[s], d.battle_token[s] ? " token" : "", d.team_out[s] ? " out" : "");
		std::printf(", message %d\n", d.curMsg); std::fflush(stdout);
	});
}

static void DrawingSpeed(int ms);
// For a failed check: what the client is waiting for, and what is under the mouse
static void ClientState() {
	OnMain([] {
		const auto p = mainGame->device->getCursorControl()->getPosition();
		auto* top = mainGame->env->getRootGUIElement()->getElementFromPoint(p); auto* focus = mainGame->env->getFocus();
		std::printf("  client: message %d, turn %d, queue %d, selectable %llx selected %llx, hovered %d:%x-%d, fading %d, hint %s \"%ls\", paused %d, focus type %d id %d, at %d,%d type %d id %d\n", mainGame->dInfo.curMsg, mainGame->dInfo.turn, (int)ClientQueue()->size(),
			(unsigned long long)mainGame->dField.selectable_field, (unsigned long long)mainGame->dField.selected_field, mainGame->dField.hovered_controler, mainGame->dField.hovered_location, (int)mainGame->dField.hovered_sequence, (int)mainGame->fadingList.size(),
			mainGame->stHintMsg->isVisible() ? "shown" : "hidden", mainGame->stHintMsg->getText(), mainGame->btnReplayStart->isTrulyVisible(), focus ? focus->getType() : -1, focus ? focus->getID() : -1, p.X, p.Y, top ? top->getType() : -1, top ? top->getID() : -1);
		for(auto* e : mainGame->env->getRootGUIElement()->getChildren()) if(e->isTrulyVisible()) std::printf("    open: type %d id %d %d,%d %ls\n", e->getType(), e->getID(), e->getAbsolutePosition().UpperLeftCorner.X, e->getAbsolutePosition().UpperLeftCorner.Y, e->getText());
	});
	std::fflush(stdout);
}
#include "teamplay_client_script.h"

#include "teamplay_crash.h"

// What the game's main thread is busy with: how often each function was found on its stack
static void Profile(int samples) {
	DWORD id = 0; OnMain([&] { id = GetCurrentThreadId(); });
	const auto h = OpenThread(THREAD_ALL_ACCESS, FALSE, id);
	if(!h) return;
	const auto process = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	static const bool ready = SymInitialize(process, nullptr, TRUE); (void)ready;
	std::vector<std::vector<DWORD64>> stacks(samples);
	for(auto& stack : stacks) {
		stack.reserve(64);
		CONTEXT c{}; c.ContextFlags = CONTEXT_FULL;
		// Frame pointers only, read without any lock: the thread may hold the heap's
		SuspendThread(h);
		if(GetThreadContext(h, &c)) {
			stack.push_back(c.Eip);
			DWORD bp = c.Ebp;
			for(int i = 0; i < 60 && bp; ++i) {
				DWORD at[2]; SIZE_T got = 0;
				if(!ReadProcessMemory(process, reinterpret_cast<void*>(bp), at, sizeof(at), &got) || got != sizeof(at)) break;
				stack.push_back(at[1]);
				if(at[0] <= bp) break;
				bp = at[0];
			}
		}
		ResumeThread(h);
		Sleep(3);
	}
	CloseHandle(h);
	std::map<std::string, int> found;
	for(auto& stack : stacks) {
		std::set<std::string> names;
		for(const auto address : stack) {
			alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256]{};
			auto* s = reinterpret_cast<SYMBOL_INFO*>(buf); s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 255;
			DWORD64 off = 0; DWORD col = 0; IMAGEHLP_LINE64 line{ sizeof(line) };
			if(!SymFromAddr(process, address, &off, s)) continue;
			std::string name = s->Name;
			if(SymGetLineFromAddr64(process, static_cast<DWORD>(address), &col, &line)) name += ":" + std::to_string(line.LineNumber);
			names.insert(name);
		}
		for(auto& name : names) ++found[name];
	}
	std::vector<std::pair<int, std::string>> top;
	for(auto& [name, n] : found) top.push_back({ n, name });
	std::sort(top.rbegin(), top.rend());
	for(size_t i = 0; i < top.size() && i < 45; ++i) std::printf("    %3d%% %s\n", top[i].first * 100 / samples, top[i].second.c_str());
	std::fflush(stdout);
}
// How fast could it draw this board, without waiting between frames?
static void DrawingSpeed(int ms) {
	const int cap = gGameConfig->maxFPS;
	OnMain([] { gGameConfig->maxFPS = -1; }); Sleep(100);
	const auto start = GetTickCount64(); const long before = frames;
	Sleep(ms);
	const long drawn = std::max(1L, frames - before); const double took = static_cast<double>(GetTickCount64() - start);
	std::printf("  drawing speed: %.0f frames a second, %.2f ms each\n", drawn * 1000 / took, took / drawn);
	if(took / drawn > 10) { Fail("drawing is slow"); Profile(300); }
	OnMain([cap] { gGameConfig->maxFPS = cap; });
}

// Where every thread is, once the game stops answering
static void Watchdog() {
	int last = -1, same = 0;
	for(;;) {
		Sleep(1000);
		const int now = frames;
		same = now == last ? same + 1 : 0;
		last = now;
		// Before the first frame it loads the card databases, which takes a while from a cold disk
		const int limit = now ? 15 : 90;
		if(same < limit) continue;
		std::printf("HANG: no new frame for %d seconds\n", limit);
		const auto me = GetCurrentThreadId();
		const auto snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		THREADENTRY32 t{ sizeof(t) };
		for(BOOL more = Thread32First(snap, &t); more; more = Thread32Next(snap, &t)) {
			if(t.th32OwnerProcessID != GetCurrentProcessId() || t.th32ThreadID == me) continue;
			const auto h = OpenThread(THREAD_ALL_ACCESS, FALSE, t.th32ThreadID);
			if(!h) continue;
			CONTEXT c{}; c.ContextFlags = CONTEXT_FULL;
			std::printf(" thread %lu\n", t.th32ThreadID);
			std::fflush(stdout);
			SuspendThread(h);
			const bool got = GetThreadContext(h, &c);
			ResumeThread(h); // it is stuck anyway, and may hold a lock printing needs
			if(got) PrintStack(c, h);
			CloseHandle(h);
		}
		std::fflush(stdout);
		_exit(4);
	}
}

int main(int argc, char** argv) {
	if(argc < 6) { std::printf("see the top of teamplay_client_test.cpp\n"); return 2; }
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	AddVectoredExceptionHandler(1, OnCrash);
	CreateDirectoryA("shots", nullptr);
	auto aborted = [] { std::printf("CRASH: the program gave up\n"); if(const auto e = std::current_exception()) { try { std::rethrow_exception(e); } catch(const std::exception& x) { std::printf("  %s\n", x.what()); } catch(...) {} }
		CONTEXT c{}; RtlCaptureContext(&c); PrintStack(c, GetCurrentThread()); _exit(3); };
	std::set_terminate(aborted);
	signal(SIGABRT, [](int) { std::printf("CRASH: abort\n"); CONTEXT c{}; RtlCaptureContext(&c); PrintStack(c, GetCurrentThread()); _exit(3); });
	std::atexit([] { std::printf("EXIT\n"); CONTEXT c{}; RtlCaptureContext(&c); PrintStack(c, GetCurrentThread()); });
	const std::string root = argv[1];
	LoadPools(root);
	if(staples.empty()) { std::printf("no cards\n"); return 2; }
	wchar_t here[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, here);
	std::thread([=] {
		while(frames < 5) Sleep(10);
		OnMain([&] {
			auto wide = [](const std::string& s) { return epro::path_string(s.begin(), s.end()); };
			mainGame->script_dirs = { wide(root + "/run/repositories/cardscripts/"), wide(root + "/run/repositories/cardscripts/official/"), wide(root + "/run/repositories/cardscripts/pre-release/") };
			HookPictures();
		});
		Script(std::atoi(argv[2]), std::atoi(argv[3]), std::atoi(argv[4]), std::atoi(argv[5]), argc > 6 ? argv[6] : "");
		if(IsWindowVisible(hidden_window)) Fail("the test window became visible");
		std::printf(failures ? "%d FAILED\n" : "PASSED\n", failures);
		std::fflush(stdout);
		_exit(failures ? 1 : 0);
	}).detach();
	std::thread(Watchdog).detach();
	args_t args;
	args[LAUNCH_PARAM::WORK_DIR].enabled = true; args[LAUNCH_PARAM::WORK_DIR].argument = here;
	args[LAUNCH_PARAM::MUTE].enabled = true;
	// The update test: a check file served by tests/runners/update.ps1
	static wchar_t update[200];
	if(GetEnvironmentVariableW(L"TEAMPLAY_TEST_UPDATE", update, 200)) { args[LAUNCH_PARAM::OVERRIDE_UPDATE_URL].enabled = true; args[LAUNCH_PARAM::OVERRIDE_UPDATE_URL].argument = update; }
	cli_args = args;
	return edopro_main(args);
}
