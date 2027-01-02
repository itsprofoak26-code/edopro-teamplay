// Says where a test crashed (32-bit Windows)
#pragma once
#include <windows.h>
#include <dbghelp.h>
#include <cstdio>
#include <tlhelp32.h>
#pragma comment(lib, "dbghelp.lib")
static void PrintStack(CONTEXT c, HANDLE thread) {
	const auto process = GetCurrentProcess();
	SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
	SymInitialize(process, nullptr, TRUE);
	STACKFRAME64 f{};
	f.AddrPC.Offset = c.Eip; f.AddrFrame.Offset = c.Ebp; f.AddrStack.Offset = c.Esp;
	f.AddrPC.Mode = f.AddrFrame.Mode = f.AddrStack.Mode = AddrModeFlat;
	for(int i = 0; i < 25 && StackWalk64(IMAGE_FILE_MACHINE_I386, process, thread, &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); ++i) {
		alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256]{};
		auto* s = reinterpret_cast<SYMBOL_INFO*>(buf);
		s->SizeOfStruct = sizeof(SYMBOL_INFO); s->MaxNameLen = 255;
		DWORD64 off = 0; DWORD col = 0; IMAGEHLP_LINE64 line{ sizeof(line) };
		const bool named = SymFromAddr(process, f.AddrPC.Offset, &off, s);
		const bool lined = SymGetLineFromAddr64(process, static_cast<DWORD>(f.AddrPC.Offset), &col, &line);
		std::printf("  %s %s:%lu\n", named ? s->Name : "?", lined ? line.FileName : "", lined ? line.LineNumber : 0);
	}
	std::fflush(stdout);
}
// What every other thread is doing
static void PrintThreads() {
	const auto snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	THREADENTRY32 t{ sizeof(t) };
	for(BOOL more = Thread32First(snap, &t); more; more = Thread32Next(snap, &t)) {
		if(t.th32OwnerProcessID != GetCurrentProcessId() || t.th32ThreadID == GetCurrentThreadId()) continue;
		const auto thread = OpenThread(THREAD_ALL_ACCESS, FALSE, t.th32ThreadID);
		if(!thread) continue;
		SuspendThread(thread);
		CONTEXT c{}; c.ContextFlags = CONTEXT_FULL;
		const bool got = GetThreadContext(thread, &c) != 0;
		ResumeThread(thread);
		std::printf("thread %lu\n", t.th32ThreadID);
		if(got) PrintStack(c, thread);
		CloseHandle(thread);
	}
	CloseHandle(snap);
}
static LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
	const auto code = info->ExceptionRecord->ExceptionCode;
	if(code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != 0xc0000374 && code != 0xc0000409) return EXCEPTION_CONTINUE_SEARCH;
	std::printf("CRASH %08lx\n", code);
	PrintStack(*info->ContextRecord, GetCurrentThread());
	_exit(3);
}
