#include "native_impl.h"
#include "crash.h"
#include "toast.h"
#include <yurba/embed/curl.h>
#include <dxgi1_4.h>
#include <shellscalingapi.h>
#include <objbase.h>
#include <algorithm>
#include <cstring>
#include <yurba/html/codec.h>
#include <yurba/html/js/engine.h>

// in this file, not util.cpp: yurba-pack builds util.cpp without the engine
std::string yurba::native::util::origin_of(const std::string& url)
{
	// the same rule as the bridge's trust() check
	return yurba::embed::bridge::origin_of(url);
}

namespace yurba
{
	namespace native
	{
		const char* const app_origin = "https://app.localhost";

		namespace
		{
			app* g_app = nullptr;
			const ULONG_PTR copydata_args = 0x594E4152; // 'YNAR': a second instance's command line
			const UINT_PTR modal_timer = 1;

			std::wstring host_class(const app_options& o)
			{
				return L"YurbaNativeHost:" + util::safe_name(o.id.empty() ? o.name : o.id);
			}

			std::string html_escape(const std::string& s)
			{
				return html::codec::html_escape(s);
			}
		} // namespace

		app::app(const app_options& options) : m(new impl)
		{
#if !defined(YURBA_NATIVE_BUILD_DLL)
			html::js::answer_snapshot_switch();
#endif

			m->self = this;
			m->link->self = this;
			m->opt = options;
			if(m->opt.id.empty()) m->opt.id = m->opt.name;

			m->thread_id = GetCurrentThreadId();

			if(!g_app) g_app = this;

			m->ok = m->init();
		}

		app::~app()
		{
			{
				std::lock_guard<std::mutex> guard(m->link->lock);
				m->link->self = nullptr;
			}

			m->stop_watcher();

			// windows close before the engine stops
			for(auto& w : m->windows)
			{
				if(w->internal()->hwnd && !w->internal()->destroyed)
				{
					w->internal()->force_close = true;
					DestroyWindow(w->internal()->hwnd);
				}
			}

			m->reap();
			m->windows.clear();
			m->tray_remove();
			m->posted.clear();

			if(m->ok) embed::shutdown();
			m->host_window.reset();
			if(m->instance_mutex) CloseHandle(m->instance_mutex);

			// COM stays: the engine's static Direct2D/WIC objects need it at process exit
			(void) m->com;

			if(g_app == this) g_app = nullptr;
		}

		app* app::current()
		{
			return g_app;
		}

		bool app::ok() const
		{
			return m->ok;
		}

		bool app::primary() const
		{
			return m->primary;
		}

		const app_options& app::options() const
		{
			return m->opt;
		}

		const std::vector<std::string>& app::args() const
		{
			return m->args;
		}

		void app::set_accelerators(const json& list)
		{
			m->app_accels = list.is_array() ? list : json::array();
			m->rebuild_accelerators();
		}

		void app::clear_accelerators()
		{
			set_accelerators(json::array());
		}

		void app::impl::rebuild_accelerators()
		{
			accels.clear();
			std::vector<ACCEL> table;

			auto add = [&](const json& id, const std::string& key, int window_id)
			{
				unsigned char fvirt = 0;
				unsigned short vk = 0;
				if(id.is_null() || !util::parse_accelerator(key, fvirt, vk)) return;
				if(accels.size() >= 0x7000) return;

				ACCEL a{};
				a.fVirt = fvirt;
				a.key = vk;
				a.cmd = (WORD) (kAccelBase + accels.size());

				table.push_back(a);
				accels.push_back({id, window_id});
			};

			for(const auto& it : app_accels.items())
				add(it.contains("id") ? it["id"] : it["key"], it["key"].str(), 0);

			for(const auto& w : windows)
			{
				if(!w) continue;
				for(const auto& pair : w->m->menu_accels)
					add(pair.first, pair.second, w->id());
			}

			if(accel) DestroyAcceleratorTable(accel);
			accel = table.empty() ? nullptr : CreateAcceleratorTableW(table.data(), (int) table.size());
		}

		void app::impl::accelerator_command(unsigned cmd)
		{
			size_t i = cmd - kAccelBase;
			if(i >= accels.size()) return;

			const accel_entry& e = accels[i];

			if(e.window_id == 0)
			{
				self->emit("app:accelerator", json::object({{"id", e.id}}));
				return;
			}

			if(window* w = find(e.window_id)) w->send("menu:click", json::object({{"id", e.id}}));
		}

		std::wstring app::data_dir() const
		{
			return m->data_dir;
		}

		std::wstring app::crash_dir() const
		{
			return m->opt.crash_reports ? crash::report_dir() : std::wstring();
		}

		std::wstring app::previous_crash_report() const
		{
			return crash::previous_report();
		}

		bool app::impl::init()
		{
			SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
			com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));

			// RegisterDragDrop needs OLE
			OleInitialize(nullptr);

			parse_command_line();

			std::wstring cls = host_class(opt);
			if(opt.single_instance)
			{
				std::wstring name = L"Local\\YurbaNative:" + util::safe_name(opt.id);
				instance_mutex = CreateMutexW(nullptr, TRUE, name.c_str());
				if(instance_mutex && GetLastError() == ERROR_ALREADY_EXISTS)
				{
					primary = false;

					json payload = json::object();
					payload["args"] = json(args);

					wchar_t cwd[MAX_PATH * 2] = {};
					GetCurrentDirectoryW(MAX_PATH * 2, cwd);
					payload["cwd"] = util::narrow(cwd);

					std::string text = payload.dump();

					// the first copy may still be starting
					for(int i = 0; i < 40; i++)
					{
						if(HWND first = FindWindowW(cls.c_str(), nullptr))
						{
							DWORD pid = 0;
							GetWindowThreadProcessId(first, &pid);
							AllowSetForegroundWindow(pid);

							COPYDATASTRUCT cd{copydata_args, (DWORD) text.size(), (void*) text.data()};
							DWORD_PTR result = 0;
							SendMessageTimeoutW(first, WM_COPYDATA, 0, (LPARAM) &cd, SMTO_ABORTIFHUNG, 3000, &result);
							break;
						}
						Sleep(50);
					}
					return false;
				}
			}

			display::window_options ho;
			ho.popup = true;
			ho.taskbar = false;
			ho.no_redirection = false;
			ho.width = ho.height = 0;
			ho.title = util::widen(opt.name);
			ho.class_name = cls.c_str();

			host_events_.a = this;
			host_window = display::window::create(ho, &host_events_);
			host = host_window ? host_window->hwnd() : nullptr;
			if(!host) return false;

			taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

			data_dir = util::known_folder("data") + L"\\" + util::safe_name(opt.id);
			util::make_dirs(data_dir);

			std::wstring local = util::known_folder("local") + L"\\" + util::safe_name(opt.id);

			if(opt.crash_reports) crash::install(opt.crash_dir.empty() ? local + L"\\Crashes" : opt.crash_dir, opt.name);
			if(opt.toasts) toast::prepare(opt.aumid.empty() ? "Yurba." + util::narrow(util::safe_name(opt.id)) : opt.aumid, opt.name);

			embed::settings s;
			s.jit = opt.jit;
			if(opt.network) s.transport = embed::curl_transport();
			s.cache_dir = local + L"\\Cache";
			s.storage_dir = data_dir + L"\\WebStorage";
			if(!embed::initialize(s)) return false;

			if(remote_port >= 0 && opt.devtools) embed::start_remote_debugging(remote_port);

			bridge->trust(app_origin);
			for(const auto& o : opt.trusted_origins)
			{
				if(!o.empty()) bridge->trust(o);
			}

			load_ui();
			if(opt.builtins) register_builtins(*self);
			if(dev && !ui_dir.empty()) start_watcher();

			return true;
		}

		void app::impl::parse_command_line()
		{
			int argc = 0;
			LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

			dev = opt.dev;
			ui_dir = opt.ui_dir;

			for(int i = 1; argv && i < argc; i++)
			{
				std::wstring a = argv[i];
				if(a == L"--dev")
				{
					dev = true;
				}
				else if(a == L"--ui" && i + 1 < argc)
				{
					ui_dir = argv[++i];
				}
				else if(a.compare(0, 5, L"--ui=") == 0)
				{
					ui_dir = a.substr(5);
				}
				else if(a == L"--remote-debugging-port" && i + 1 < argc)
				{
					remote_port = _wtoi(argv[++i]);
				}
				else if(a.compare(0, 24, L"--remote-debugging-port=") == 0)
				{
					remote_port = _wtoi(a.c_str() + 24);
				}
				else
				{
					args.push_back(util::narrow(a));
				}
			}

			if(argv) LocalFree(argv);

			// a value that doesn't fit returns the needed size and leaves buf unset
			wchar_t buf[MAX_PATH * 2];
			DWORD n = ui_dir.empty() ? GetEnvironmentVariableW(L"YURBA_NATIVE_UI", buf, MAX_PATH * 2) : 0;
			if(n && n < MAX_PATH * 2) ui_dir = buf;

			n = GetEnvironmentVariableW(L"YURBA_NATIVE_DEV", buf, MAX_PATH * 2);
			if(n && n < MAX_PATH * 2 && buf[0] != L'0') dev = true;

			if(dev && GetStdHandle(STD_ERROR_HANDLE) == nullptr) AttachConsole(ATTACH_PARENT_PROCESS);
		}

		bool app::impl::load_ui()
		{
			if(!ui_dir.empty())
			{
				wchar_t full[MAX_PATH * 2];
				DWORD n = GetFullPathNameW(ui_dir.c_str(), MAX_PATH * 2, full, nullptr);
				if(n && n < MAX_PATH * 2) ui_dir = full;
				while(!ui_dir.empty() && (ui_dir.back() == L'\\' || ui_dir.back() == L'/'))
					ui_dir.pop_back();
				return true;
			}

			if(HRSRC r = FindResourceW(nullptr, L"YURBA_NATIVE_UI", MAKEINTRESOURCEW(10)))
			{
				HGLOBAL g = LoadResource(nullptr, r);
				const void* data = g ? LockResource(g) : nullptr;
				if(data && pack.open(data, SizeofResource(nullptr, r)))
				{
					has_pack = true;
					return true;
				}
			}

			std::wstring exe = util::exe_path();
			std::wstring dir = exe.substr(0, exe.find_last_of(L"\\/")) + L"\\ui";
			DWORD attr = GetFileAttributesW(dir.c_str());

			if(attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
			{
				ui_dir = dir;
				return true;
			}

			log(2, "No UI: neither a packed one (yurba-pack) nor a ui folder next to the exe; pages show 404");
			return false;
		}

		void app::impl::log(int level, const std::string& text) const
		{
			if(!dev) return;

			static const char* names[] = {"log", "info", "warn", "error", "debug"};
			std::string line = std::string("[") + names[std::clamp(level, 0, 4)] + "] " + text + "\n";
			std::wstring w = util::widen(line);
			OutputDebugStringW(w.c_str());

			HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
			if(err && err != INVALID_HANDLE_VALUE)
			{
				DWORD mode = 0;
				DWORD n = 0;
				if(GetConsoleMode(err, &mode))
					WriteConsoleW(err, w.data(), (DWORD) w.size(), &n, nullptr);
				else
					WriteFile(err, line.data(), (DWORD) line.size(), &n, nullptr);
			}
		}

		bool app::impl::serve(const std::string& url, std::string& data, std::string& mime) const
		{
			if(util::origin_of(url) != app_origin) return false;

			size_t start = url.find('/', strlen("https://"));
			std::string path = start == std::string::npos ? std::string() : url.substr(start + 1);
			path = path.substr(0, path.find_first_of("?#"));
			path = util::url_decode(path);
			if(path.empty() || path.back() == '/') path += "index.html";

			// no way out of the UI folder
			if(path.contains("..") || path.contains('\\') || path.contains(':'))
			{
				data = "<!doctype html><title>400</title><p>Bad path";
				mime = "text/html; charset=utf-8";
				return true;
			}

			auto read = [&](const std::string& p)
			{
				if(!ui_dir.empty())
				{
					std::wstring file = ui_dir + L"\\" + util::widen(p);
					std::replace(file.begin(), file.end(), L'/', L'\\');
					return util::read_file(file, data);
				}
				return has_pack && pack.read(p, data);
			};

			if(read(path))
			{
				mime = util::mime_of(path);
				return true;
			}

			// a route of a single-page app
			size_t slash = path.find_last_of('/');
			if(path.find('.', slash == std::string::npos ? 0 : slash) == std::string::npos && read("index.html"))
			{
				mime = util::mime_of("index.html");
				return true;
			}

			// escaped: this page has the app's origin and can call native functions
			data = "<!doctype html><meta charset=utf-8><title>404</title><body style=\"font: 14px sans-serif; padding: 24px\">"
			       "<h2>404</h2><p>The application has no file <code>" +
			       html_escape(path) + "</code>";
			mime = "text/html; charset=utf-8";
			return true;
		}

		bool app::impl::trusted(const std::string& page_url) const
		{
			return bridge->trusted(page_url);
		}

		window* app::impl::window_of(const embed::view* v) const
		{
			for(const auto& w : windows)
			{
				if(w->internal()->view.get() == v && !w->internal()->destroyed) return w.get();
			}
			return nullptr;
		}

		window* app::impl::find(int id) const
		{
			for(const auto& w : windows)
			{
				if(w->internal()->id == id && !w->internal()->destroyed) return w.get();
			}
			return nullptr;
		}

		void app::impl::wake()
		{
			if(!wake_pending.exchange(true)) PostMessageW(host, WM_YN_WAKE, 0, 0);
		}

		void app::impl::run_posted()
		{
			for(int round = 0; round < 64; round++)
			{
				std::deque<std::function<void()>> tasks;
				{
					std::lock_guard<std::mutex> guard(post_lock);
					tasks.swap(posted);
				}

				if(tasks.empty()) return;

				for(auto& t : tasks)
					t();
			}
		}

		int app::impl::tick()
		{
			if(in_tick) return 16;

			int wait = 250;
			bool any_present = false;

			for(size_t i = 0; i < windows.size(); i++)
			{
				window* w = windows[i].get();
				if(w->internal()->destroyed || !w->internal()->view) continue;

				bool p = false;
				wait = std::min(wait, w->internal()->tick(p));
				any_present = any_present || p;
			}

			// work pending without a new frame: poll, but not in a busy loop
			if(wait == 0 && !any_present) wait = 4;
			return wait;
		}

		void app::impl::reap()
		{
			if(in_tick) return;

			bool closed = false;
			for(size_t i = 0; i < windows.size();)
			{
				if(!windows[i]->internal()->destroyed)
				{
					i++;
					continue;
				}

				std::unique_ptr<window> w = std::move(windows[i]);
				windows.erase(windows.begin() + i);

				if(window* d = find(w->internal()->devtools_window)) d->close();
				w->internal()->destroy_view();
				if(w->on_closed) w->on_closed(*w);
				closed = true;
			}

			if(closed) rebuild_accelerators();
		}

		void app::impl::second_instance(const std::string& payload)
		{
			json p = json::parse(payload);
			std::vector<std::string> a;
			for(const auto& x : p["args"].items())
				a.push_back(x.str());
			std::string cwd = p["cwd"].str();

			self->post(
				[this, a, cwd, p]
				{
					for(auto& w : windows)
					{
						if(w->internal()->destroyed || !IsWindowVisible(w->internal()->hwnd)) continue;
						if(IsIconic(w->internal()->hwnd)) ShowWindow(w->internal()->hwnd, SW_RESTORE);
						SetForegroundWindow(w->internal()->hwnd);
						break;
					}

					self->emit("app:second-instance", p);
					if(self->on_second_instance) self->on_second_instance(a, cwd);
				});
		}

		LRESULT app::impl::host_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
		{
			switch(msg)
			{
			case WM_YN_WAKE:
				wake_pending = false;
				// inside a modal loop of ours the main loop doesn't run
				if(modal) tick();
				return 0;
			case WM_TIMER:
				if(wp == modal_timer)
				{
					tick();
					return 0;
				}
				break;
			case WM_COPYDATA:
			{
				auto cd = (const COPYDATASTRUCT*) lp;
				if(cd && cd->dwData == copydata_args)
				{
					second_instance(std::string((const char*) cd->lpData, cd->cbData));
					return TRUE;
				}
			}
			break;
			case WM_YN_TRAY:
				tray_event(wp, lp);
				return 0;
			default:
				if(msg == taskbar_created && taskbar_created)
				{
					// Explorer restarted: the icon is gone
					tray_added = false;
					if(tray_wanted) tray_update();
					return 0;
				}
			}
			return DefWindowProcW(h, msg, wp, lp);
		}

		namespace
		{
			// display::d3d11::device's lock is the engine's device_lock, which can be taken again on the same thread
			thread_local std::vector<std::unique_ptr<embed::device_lock>> held_locks;
		} // namespace

		bool app::impl::ensure_device()
		{
			ComPtr<ID3D11Device> engine;
			engine.Attach(embed::d3d_device());
			if(gpu)
			{
				// the engine made a new device (it lost the old one): windows move to it
				if(!engine || engine.Get() == gpu->d3d()) return true;
				device_lost();
			}

			// The engine's own device: frames are drawn straight into the window's texture. A second device would hold ~40 MB
			// of driver memory more, copy every frame across, and on a hybrid laptop could load the other GPU's driver too.
			if(engine)
			{
				gpu = display::d3d11::device::adopt(
					engine.Get(), [] { held_locks.push_back(std::make_unique<embed::device_lock>()); }, [] { held_locks.pop_back(); });
			}

			shares_engine_device = gpu != nullptr;
			if(!gpu)
			{
				// on the engine's GPU: on a hybrid laptop the one that drives the panel
				display::d3d11::device::options o;
				o.adapter_luid = embed::adapter_luid();
				gpu = display::d3d11::device::create(o);
			}

			if(!gpu || !gpu->composition())
			{
				gpu.reset();
				shares_engine_device = false;
				return false;
			}

			device_generation++;
			return true;
		}

		void app::impl::device_lost()
		{
			for(auto& w : windows)
			{
				w->internal()->surface.reset();
				w->internal()->ui.Reset();
			}

			gpu.reset();
			shares_engine_device = false;
		}

		void app::impl::start_watcher()
		{
			watch_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);

			std::wstring dir = ui_dir;
			HANDLE stop = watch_stop;
			app* a = self;

			watcher = std::thread(
				[dir, stop, a]
				{
					HANDLE h = CreateFileW(dir.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
					if(h == INVALID_HANDLE_VALUE) return;

					OVERLAPPED ov{};
					ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
					alignas(DWORD) char buf[16384];

					for(;;)
					{
						ResetEvent(ov.hEvent);
						DWORD got = 0;

						if(!ReadDirectoryChangesW(h, buf, sizeof(buf), TRUE,
					                              FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
					                                  FILE_NOTIFY_CHANGE_LAST_WRITE,
					                              nullptr, &ov, nullptr))
						{
							break;
						}

						HANDLE waits[2] = {stop, ov.hEvent};
						if(WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) break;

						GetOverlappedResult(h, &ov, &got, FALSE);

						// editors save in several steps: wait for the burst to end
						for(;;)
						{
							if(WaitForSingleObject(stop, 150) == WAIT_OBJECT_0) goto done;

							ResetEvent(ov.hEvent);
							if(!ReadDirectoryChangesW(h, buf, sizeof(buf), TRUE,
						                              FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
						                                  FILE_NOTIFY_CHANGE_LAST_WRITE,
						                              nullptr, &ov, nullptr))
							{
								goto done;
							}

							if(WaitForSingleObject(ov.hEvent, 200) != WAIT_OBJECT_0)
							{
								CancelIoEx(h, &ov);
								GetOverlappedResult(h, &ov, &got, TRUE);
								break;
							}
						}

						a->post(
							[a]
							{
								for(window* w : a->windows())
									w->reload();
							});
					}
				done:
					CancelIoEx(h, &ov);

					DWORD dummy = 0;
					GetOverlappedResult(h, &ov, &dummy, TRUE);

					CloseHandle(ov.hEvent);
					CloseHandle(h);
				});
		}

		void app::impl::stop_watcher()
		{
			if(!watcher.joinable()) return;
			SetEvent(watch_stop);
			watcher.join();
			CloseHandle(watch_stop);
			watch_stop = nullptr;
		}

		modal_scope::modal_scope(app::impl* app) : a(app)
		{
			if(a->modal++ == 0) SetTimer(a->host, modal_timer, 16, nullptr);
		}

		modal_scope::~modal_scope()
		{
			if(--a->modal == 0) KillTimer(a->host, modal_timer);
		}

		window& app::open(const window_options& options)
		{
			std::unique_ptr<window> w(new window);
			w->internal()->self = w.get();
			w->internal()->a = m.get();
			w->internal()->id = m->next_window_id++;
			w->internal()->opt = options;

			window& ref = *w;
			m->windows.push_back(std::move(w));
			m->had_window = true;

			ref.internal()->create();
			return ref;
		}

		window* app::find(int id) const
		{
			return m->find(id);
		}

		std::vector<window*> app::windows() const
		{
			std::vector<window*> out;
			for(const auto& w : m->windows)
			{
				if(!w->internal()->destroyed) out.push_back(w.get());
			}
			return out;
		}

		void app::add_handler(const std::string& name, handler h)
		{
			app::impl* a = m.get();

			m->bridge->set(name,
			               [a, h = std::move(h)](const json& args, yurba::embed::call& c) -> json
			               {
							   window* w = a->window_of(&c.source);
							   if(!w) throw error("the window is closed");

							   native::context ctx(*w, c);
							   return h(args, ctx);
						   });
		}

		void app::unexpose(const std::string& name)
		{
			m->bridge->unexpose(name);
		}

		void app::emit(const std::string& type, const json& data)
		{
			// the pages' JavaScript runs on the app's thread only
			if(GetCurrentThreadId() != m->thread_id)
			{
				post([this, type, data] { emit(type, data); });
				return;
			}

			for(window* w : windows())
				w->send(type, data);
		}

		void app::post(std::function<void()> fn)
		{
			{
				std::lock_guard<std::mutex> guard(m->post_lock);
				m->posted.push_back(std::move(fn));
			}
			m->wake();
		}

		int app::run()
		{
			if(!m->primary || !m->ok) return 0;

			while(!m->quitting)
			{
				MSG msg;
				while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
				{
					if(msg.message == WM_QUIT)
					{
						m->quitting = true;
						m->exit_code = (int) msg.wParam;
						break;
					}

					if(m->accel && msg.hwnd && TranslateAcceleratorW(GetAncestor(msg.hwnd, GA_ROOT), m->accel, &msg)) continue;
					TranslateMessage(&msg);
					DispatchMessageW(&msg);
				}

				if(m->quitting) break;

				m->run_posted();
				m->reap();
				if(m->had_window && m->windows.empty() && m->opt.quit_on_last_window_closed) break;

				int wait = m->tick();

				m->run_posted();
				m->reap();
				if(m->quitting) break;

				{
					std::lock_guard<std::mutex> guard(m->post_lock);
					if(!m->posted.empty()) wait = 0;
				}

				if(wait > 0) MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			}
			return m->exit_code;
		}

		void app::quit(int code)
		{
			m->exit_code = code;
			m->quitting = true;
			m->wake();
		}
	} // namespace native
} // namespace yurba
