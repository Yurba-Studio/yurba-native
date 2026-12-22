#include "crash.h"
#include "util.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <csignal>
#include <cstdio>
#include <algorithm>
#include <vector>

#pragma comment(lib, "dbghelp.lib")

namespace yurba
{
	namespace native
	{
		namespace crash
		{
			namespace
			{
				struct state
				{
						std::wstring dir;
						std::string name;
						int keep = 20;
						EXCEPTION_POINTERS* info = nullptr;
						DWORD thread_id = 0;
						std::wstring report;
						std::wstring previous;
						bool installed = false;
				};

				state g;

				std::wstring report_name(const SYSTEMTIME& t)
				{
					std::wstring app = util::safe_name(g.name).substr(0, 64);
					wchar_t name[160];
					swprintf_s(name, L"%ls_crash_%04u%02u%02u_%02u%02u%02u_%lu.txt", app.c_str(), t.wYear, t.wMonth, t.wDay, t.wHour,
					           t.wMinute, t.wSecond, GetCurrentProcessId());
					return name;
				}

				// oldest first
				std::vector<std::pair<ULONGLONG, std::wstring>> reports()
				{
					std::vector<std::pair<ULONGLONG, std::wstring>> out;

					WIN32_FIND_DATAW fd;
					HANDLE find = FindFirstFileW((g.dir + L"\\*_crash_*.txt").c_str(), &fd);
					if(find == INVALID_HANDLE_VALUE) return out;
					do
					{
						if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
						ULONGLONG t = ((ULONGLONG) fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
						out.emplace_back(t, g.dir + L"\\" + fd.cFileName);
					} while(FindNextFileW(find, &fd));

					FindClose(find);
					std::sort(out.begin(), out.end());

					return out;
				}

				void trim_old()
				{
					auto list = reports();

					for(size_t i = 0; i + (size_t) std::max(1, g.keep) < list.size(); i++)
						DeleteFileW(list[i].second.c_str());
				}

				void write_modules(FILE* f, HANDLE process)
				{
					HMODULE mods[256];
					DWORD needed = 0;
					if(!EnumProcessModules(process, mods, sizeof(mods), &needed)) return;

					fputs("modules:\n", f);
					for(DWORD i = 0; i < needed / sizeof(HMODULE) && i < 256; i++)
					{
						wchar_t path[MAX_PATH] = {};
						MODULEINFO mi = {};
						if(!GetModuleFileNameExW(process, mods[i], path, MAX_PATH) ||
						   !GetModuleInformation(process, mods[i], &mi, sizeof(mi)))
							continue;
						fprintf(f, "  %p-%p %ls\n", mi.lpBaseOfDll, (char*) mi.lpBaseOfDll + mi.SizeOfImage, path);
					}
				}

				DWORD WINAPI write_report(LPVOID)
				{
					EXCEPTION_POINTERS* info = g.info;
					DWORD code = info->ExceptionRecord->ExceptionCode;

					SYSTEMTIME now;
					GetLocalTime(&now);

					util::make_dirs(g.dir);
					std::wstring path = g.dir + L"\\" + report_name(now);

					FILE* f = _wfsopen(path.c_str(), L"w", _SH_DENYNO);
					if(f) g.report = path;

					char line[1024];
					wchar_t exe[MAX_PATH] = {};
					GetModuleFileNameW(nullptr, exe, MAX_PATH);
					snprintf(line, sizeof(line), "CRASH: exception 0x%08lX in thread %lu at %p (%04u-%02u-%02u %02u:%02u:%02u, %ls)\n",
					         code, g.thread_id, info->ExceptionRecord->ExceptionAddress, now.wYear, now.wMonth, now.wDay, now.wHour,
					         now.wMinute, now.wSecond, exe);

					OutputDebugStringA(line);
					if(f) fputs(line, f);

					HANDLE process = GetCurrentProcess();
					SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
					SymInitialize(process, nullptr, TRUE);

					CONTEXT ctx = *info->ContextRecord;
					STACKFRAME64 frame = {};

#if defined(_M_X64)
					DWORD machine = IMAGE_FILE_MACHINE_AMD64;
					frame.AddrPC.Offset = ctx.Rip;
					frame.AddrFrame.Offset = ctx.Rbp;
					frame.AddrStack.Offset = ctx.Rsp;
#elif defined(_M_ARM64)
					DWORD machine = IMAGE_FILE_MACHINE_ARM64;
					frame.AddrPC.Offset = ctx.Pc;
					frame.AddrFrame.Offset = ctx.Fp;
					frame.AddrStack.Offset = ctx.Sp;
#else
					DWORD machine = IMAGE_FILE_MACHINE_I386;
					frame.AddrPC.Offset = ctx.Eip;
					frame.AddrFrame.Offset = ctx.Ebp;
					frame.AddrStack.Offset = ctx.Esp;
#endif

					frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;

					HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, g.thread_id);

					char buf[sizeof(SYMBOL_INFO) + 256] = {};
					auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
					sym->SizeOfStruct = sizeof(SYMBOL_INFO);
					sym->MaxNameLen = 255;

					for(int i = 0; i < 60 &&
					               StackWalk64(machine, process, thread ? thread : GetCurrentThread(), &frame, &ctx, nullptr,
					                           SymFunctionTableAccess64, SymGetModuleBase64, nullptr) &&
					               frame.AddrPC.Offset;
					    i++)
					{
						DWORD64 addr = frame.AddrPC.Offset;
						DWORD64 disp = 0;

						IMAGEHLP_LINE64 src = {sizeof(src)};
						DWORD line_disp = 0;
						IMAGEHLP_MODULE64 mod = {sizeof(mod)};

						const char* module = SymGetModuleInfo64(process, addr, &mod) ? mod.ModuleName : "?";
						const char* name = SymFromAddr(process, addr, &disp, sym) ? sym->Name : "?";

						if(SymGetLineFromAddr64(process, addr, &line_disp, &src))
							snprintf(line, sizeof(line), "  %s!%s  %s:%lu\n", module, name, src.FileName, src.LineNumber);
						else
							snprintf(line, sizeof(line), "  %s!%s+0x%llx\n", module, name, (unsigned long long) disp);

						OutputDebugStringA(line);
						if(f) fputs(line, f);
					}

					if(thread) CloseHandle(thread);

					if(f)
					{
						write_modules(f, process);
						fclose(f);
					}

					trim_old();
					return 0;
				}

				LONG WINAPI handler(EXCEPTION_POINTERS* info)
				{
					DWORD code = info->ExceptionRecord->ExceptionCode;
					// illegal instructions and breakpoints are how failed checks trap
					if(code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
					   !(code == EXCEPTION_BREAKPOINT && !IsDebuggerPresent()))
					{
						return EXCEPTION_CONTINUE_SEARCH;
					}

					static LONG reported = 0;
					if(InterlockedExchange(&reported, 1)) return EXCEPTION_CONTINUE_SEARCH;

					g.info = info;
					g.thread_id = GetCurrentThreadId();

					// another thread: the stack may have overflowed; bounded wait: we may hold the loader lock
					HANDLE thread = CreateThread(nullptr, 0, write_report, nullptr, 0, nullptr);
					if(thread)
					{
						WaitForSingleObject(thread, 30000);
						CloseHandle(thread);
					}
					else if(code != EXCEPTION_STACK_OVERFLOW)
					{
						write_report(nullptr);
					}

					return EXCEPTION_CONTINUE_SEARCH; // Windows Error Reporting still gets its dump
				}
			} // namespace

			void install(const std::wstring& dir, const std::string& name, int keep)
			{
				if(g.installed) return;
				g.installed = true;
				g.dir = dir;
				g.name = name.empty() ? "app" : name;
				g.keep = keep;

				// only a report this app hasn't announced yet, i.e. from a run that crashed since the last start
				auto before = reports();
				if(!before.empty())
				{
					const std::wstring& newest = before.back().second;
					std::wstring seen_path = g.dir + L"\\last_seen_crash.txt";

					std::wstring seen;
					if(FILE* f = _wfopen(seen_path.c_str(), L"rb"))
					{
						wchar_t buf[MAX_PATH * 2] = {};
						size_t n = fread(buf, sizeof(wchar_t), MAX_PATH * 2 - 1, f);
						seen.assign(buf, n);
						fclose(f);
					}

					if(seen != newest)
					{
						g.previous = newest;
						if(FILE* f = _wfopen(seen_path.c_str(), L"wb"))
						{
							fwrite(newest.data(), sizeof(wchar_t), newest.size(), f);
							fclose(f);
						}
					}
				}

				// unhandled only: first-chance faults that a __try recovers from aren't crashes
				SetUnhandledExceptionFilter(handler);

				// the unhandled filter may not run on an overflowed stack
				AddVectoredExceptionHandler(1,
				                            [](EXCEPTION_POINTERS* info) -> LONG
				                            {
												return info->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW
					                                       ? handler(info)
					                                       : EXCEPTION_CONTINUE_SEARCH;
											});

				// abort() becomes a crash with a report instead of a quiet exit
				signal(SIGABRT, [](int) { *(volatile int*) nullptr = 0; });
			}

			std::wstring last_report()
			{
				return g.report;
			}

			std::wstring report_dir()
			{
				return g.dir;
			}

			std::wstring previous_report()
			{
				return g.previous;
			}
		} // namespace crash
	} // namespace native
} // namespace yurba
