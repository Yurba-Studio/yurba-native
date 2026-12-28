// yurba-native-client: the same C++ interface over yurba-native.dll. The DLL is taken from the folder of this exe, so
// run it where the build puts both (dist\<preset>). The windows stay hidden and get their input as window messages.
#include <yurba/native/client.h>

#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace native = yurba::native;

namespace
{
	int g_passed = 0;
	int g_total = 0;

	void check(const std::string& name, bool ok, const std::string& detail = {})
	{
		g_total++;
		if(ok) g_passed++;

		printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : " | ", detail.c_str());
	}

	std::wstring exe_path()
	{
		wchar_t path[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, path, MAX_PATH);
		return path;
	}

	std::wstring dll_beside_exe()
	{
		const std::wstring exe = exe_path();
		return exe.substr(0, exe.rfind(L'\\') + 1) + L"yurba-native.dll";
	}

	// The test's steps run on their own thread while the main one is in app::run(); everything they touch goes through
	// here to the app's thread.
	template<class F>
	auto on_app(native::app& app, F fn)
	{
		auto task = std::make_shared<std::packaged_task<std::invoke_result_t<F>()>>(std::move(fn));
		auto result = task->get_future();
		app.post([task] { (*task)(); });

		if(result.wait_for(std::chrono::seconds(60)) != std::future_status::ready)
		{
			printf("FAIL the app's thread does not answer\n");
			ExitProcess(1);
		}
		return result.get();
	}

	template<class F>
	bool wait_for(native::app& app, F cond, int ms = 5000)
	{
		const ULONGLONG end = GetTickCount64() + ms;
		while(GetTickCount64() < end)
		{
			if(on_app(app, cond)) return true;
			Sleep(10);
		}

		return false;
	}

	native::app_options options()
	{
		native::app_options o;
		o.name = "YurbaNative client test";
		o.id = "YurbaNativeClientTest";
		o.single_instance = true;
		o.network = false;
		o.toasts = false;
		return o;
	}

	int second_instance_main()
	{
		if(!native::load_engine(dll_beside_exe())) return 2;

		native::app app(options());
		return app.primary() || app.ok() ? 3 : 0;
	}

	// used on the app's thread only
	struct seen
	{
			std::map<std::string, native::json> messages;
			std::vector<std::string> second_args;
			std::vector<std::string> navigated;
			std::map<int, int> closed; // window id -> on_closed calls
			native::file_request asked;
			native::reply kept;
			bool finished = false;
			bool warned = false;
			int closes = 0;
			int from_second = 0;
	};

	void expose(native::app& app, seen& s, std::shared_ptr<int> token)
	{
		app.expose("test.add", [token](const native::json& a) { return a[0].number() + a[1].number(); });
		app.expose("test.nothing", [] {});
		app.expose("test.null", [] { return native::json(); });
		app.expose("test.echo", [](const native::json& a) { return a[0]; });
		app.expose("test.fail", []() -> native::json { throw native::error("on purpose"); });
		app.expose("test.drop", [](const native::json&, native::context& c) { c.defer(); });
		app.expose("test.keep", [&s](const native::json&, native::context& c) { s.kept = c.defer(); });
		app.expose("test.fromSecond", [&s](const native::json&, native::context& c) { s.from_second = c.win.id(); });

		app.expose("test.later",
		           [](const native::json& a, native::context& c)
		           {
					   std::thread(
						   [r = c.defer(), v = a[0].number()]
						   {
							   Sleep(50);
							   r.resolve(v * 2);
						   })
						   .detach();
				   });

		app.expose("test.twice",
		           [](const native::json&, native::context& c)
		           {
					   const native::reply r = c.defer();
					   r.resolve("first");
					   r.resolve("second");
					   r.reject("third");
				   });

		app.expose("test.deferAndFail",
		           [](const native::json&, native::context& c)
		           {
					   c.defer();
					   throw native::error("after defer");
				   });

		app.expose("test.context",
		           [](const native::json&, native::context& c) { return native::json::object({{"id", c.win.id()}, {"url", c.page_url}}); });

		app.expose("test.once",
		           [&app, token]
		           {
					   app.unexpose("test.once");
					   return *token == 5 ? "done" : "freed too early";
				   });

		app.expose("gone.function", [token] {});
		app.unexpose("gone.*");
	}

	void hook(native::window& w, seen& s)
	{
		w.on_message = [&s](native::window&, const std::string& type, const native::json& data)
		{
			if(type == "result")
				check("page: " + data["name"].str(), data["ok"].boolean(), data["detail"].str());
			else if(type == "finished")
				s.finished = true;
			else
				s.messages[type] = data;
		};

		w.on_console = [&s](native::window&, int level, const std::string& text)
		{
			if(level == 2 && text.contains("from the console")) s.warned = true;
			if(level == 3) printf("  console: %s\n", text.c_str());
		};

		w.on_navigate = [&s](native::window&, const std::string& url)
		{
			s.navigated.push_back(url);
			return false;
		};

		w.on_close = [&s](native::window& self)
		{
			s.closes++;
			self.hide();
			return false;
		};

		w.on_closed = [&s](native::window& self)
		{
			s.closed[self.id()]++;
		};
	}

	void test_window(native::app& app, native::window& w, seen& s)
	{
		const HWND hwnd = (HWND) w.hwnd();

		on_app(app,
		       [&]
		       {
				   check("find and windows", app.find(w.id()) == &w && !app.find(12345), std::to_string(app.windows().size()));
				   check("hidden", !w.visible() && !w.minimized() && !w.maximized() && !w.fullscreen());
				   check("url", w.url() == "https://app.localhost/index.html", w.url());

				   check("the page's title", w.title() == "client test", w.title());
				   w.set_title("Заголовок");
				   check("set_title", w.title() == "Заголовок", w.title());
				   w.set_title("");
				   check("the page's title again", w.title() == "client test", w.title());

				   w.set_size(500, 300);
				   RECT client = {};
				   GetClientRect(hwnd, &client);
				   const double expected = 500 * GetDpiForWindow(hwnd) / 96.0;
				   check("set_size", std::abs(client.right - expected) < 2, std::to_string(client.right));

				   native::print_options print;
				   print.margin_left = 20;
				   const int pages = w.print_page_count(print);
				   check("print_page_count", pages >= 1, std::to_string(pages));

				   w.send("ping", native::json::object({{"n", 7}}));
				   app.emit("nothing");
			   });

		on_app(app,
		       [&]
		       {
				   native::window_options o;
				   o.url = "about:blank";
				   o.frame = false;
				   o.show = false;
				   native::window& bare = app.open(o);

				   const auto on_close_button = [&]
				   {
					   RECT r;
					   GetWindowRect((HWND) bare.hwnd(), &r);
					   return SendMessageW((HWND) bare.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(r.right - 20, r.top + 15)) == HTCLOSE;
				   };

				   check("controls of a frameless window", on_close_button());
				   bare.set_controls(false);
				   check("set_controls", !on_close_button());
				   bare.close();
			   });

		check("send reaches the page", wait_for(app, [&] { return s.messages["pong"]["n"].number() == 7; }));
		check("emit reaches the page", wait_for(app, [&] { return s.messages["nothing"].boolean(); }));
		check("on_console", wait_for(app, [&] { return s.warned; }));

		on_app(app, [&] { w.eval("location.href = 'https://example.com/page'"); });
		check("on_navigate", wait_for(app, [&] { return !s.navigated.empty(); }));
		check("the page stays", on_app(app, [&] { return w.url(); }).contains("app.localhost"));

		on_app(app, [&] { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
		check("on_close", wait_for(app, [&] { return s.closes == 1; }));
		check("false keeps the window", on_app(app, [&] { return app.find(w.id()) == &w && s.closed.empty(); }));
	}

	void test_menus(native::app& app, native::window& w, seen& s)
	{
		const HWND hwnd = (HWND) w.hwnd();

		on_app(app,
		       [&]
		       {
				   using native::json;
				   const json item = json::object({{"id", "new"}, {"label", "New"}});
				   w.set_menu(json::array({json::object({{"label", "File"}, {"submenu", json::array({item})}})}));
				   check("set_menu", GetMenu(hwnd) != nullptr);
				   w.clear_menu();
				   check("clear_menu", GetMenu(hwnd) == nullptr);

				   app.set_accelerators(json::array({json::object({{"key", "Ctrl+Shift+K"}, {"id", "palette"}})}));
				   // what TranslateAccelerator sends for the first key
				   PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(0x8000, 1), 0);
			   });

		check("set_accelerators", wait_for(app, [&] { return s.messages["accelerator"]["id"].str() == "palette"; }));
		on_app(app, [&] { app.clear_accelerators(); });
	}

	void test_files(native::app& app, native::window& w, seen& s)
	{
		on_app(app,
		       [&]
		       {
				   w.on_choose_files =
					   [&](native::window&, const native::file_request& r, std::function<void(std::vector<std::string>)> done)
				   {
					   s.asked = r;

					   std::string path;
					   for(const wchar_t c : exe_path())
						   path += (char) c;
					   // later, as a program with its own dialog does
					   app.post([done, path] { done({path}); });
					   return true;
				   };

				   const HWND hwnd = (HWND) w.hwnd();
				   const float scale = GetDpiForWindow(hwnd) / 96.0f;
				   const LPARAM at = MAKELPARAM((int) (60 * scale), (int) (40 * scale));
				   SendMessageW(hwnd, WM_MOUSEMOVE, 0, at);
				   SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at);
				   SendMessageW(hwnd, WM_LBUTTONUP, 0, at);
			   });

		const bool chosen = wait_for(app, [&] { return s.messages["chosen"].str() == "native_client_test.exe"; });
		check("on_choose_files", chosen, on_app(app, [&] { return s.messages["chosen"].str() + " | " + s.asked.patterns; }));
	}

	void test_page_window(native::app& app, seen& s)
	{
		check("a window the page opened", wait_for(app, [&] { return s.from_second != 0; }));

		const int id = on_app(app, [&] { return s.from_second; });
		on_app(app,
		       [&]
		       {
				   check("its id", s.messages["window"].integer() == id, s.messages["window"].dump());

				   native::window* second = app.find(id);
				   check("find gives it", second && second->url().contains("second.html") && app.windows().size() == 2);
				   if(!second) return;

				   second->on_closed = [&s](native::window& self)
				   {
					   s.closed[self.id()]++;
				   };
				   second->close();
			   });

		check("on_closed once", wait_for(app, [&] { return s.closed[id] == 1; }));
		check("a closed window is not found", on_app(app, [&] { return !app.find(id) && app.windows().size() == 1; }));
	}

	void test_devtools(native::app& app, native::window& w, seen& s)
	{
		const int id = on_app(app,
		                      [&]
		                      {
								  native::window* tools = w.open_devtools(false);
								  if(!tools) return 0;

								  tools->on_closed = [&s](native::window& self)
								  {
									  s.closed[self.id()]++;
								  };
								  return tools->id();
							  });
		check("open_devtools", id && id != w.id() && on_app(app, [&] { return w.devtools_open(); }));

		on_app(app, [&] { w.close_devtools(); });
		check("close_devtools", wait_for(app, [&] { return s.closed[id] == 1 && !w.devtools_open(); }));
	}

	void test_second_instance(native::app& app, seen& s)
	{
		std::wstring line = L"\"" + exe_path() + L"\" --as-second hello";
		STARTUPINFOW si = {sizeof(si)};
		PROCESS_INFORMATION pi = {};
		DWORD code = 99;

		if(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
		{
			WaitForSingleObject(pi.hProcess, 20000);
			GetExitCodeProcess(pi.hProcess, &code);
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
		}
		check("a second copy is not the primary one", code == 0, std::to_string(code));
		check("on_second_instance", wait_for(app, [&] { return s.second_args.size() == 2 && s.second_args[1] == "hello"; }));
	}

	void test_no_engine()
	{
		check("no engine before load_engine", !native::engine_loaded());
		check("a missing DLL is refused", !native::load_engine(L"X:\\nowhere\\yurba-native.dll"));

		native::app app(options());
		check("an app without the engine", !app.ok() && app.primary() && !app.open().hwnd() && app.windows().empty() && app.run() == 0);
	}

	void delete_folder(const std::wstring& folder)
	{
		const std::wstring list = folder + L'\0';

		SHFILEOPSTRUCTW op = {};
		op.wFunc = FO_DELETE;
		op.pFrom = list.c_str();
		op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
		SHFileOperationW(&op);
	}
} // namespace

int wmain(int argc, wchar_t** argv)
{
	if(argc > 1 && std::wstring(argv[1]) == L"--as-second") return second_instance_main();

	SetConsoleOutputCP(CP_UTF8);
	setvbuf(stdout, nullptr, _IONBF, 0); // a crash keeps the lines printed so far

	test_no_engine();

	if(!native::load_engine(dll_beside_exe()))
	{
		printf("FAIL load_engine | %ls is missing or of another version\n", dll_beside_exe().c_str());
		return 1;
	}
	check("load_engine", native::engine_loaded());

	seen s;
	auto token = std::make_shared<int>(5);
	std::wstring data_dir;
	int main_id = 0;
	bool late = false;

	{
		native::app app(options());
		check("the app starts", app.ok() && app.primary() && native::app::current() == &app);
		if(!app.ok()) return 1;

		data_dir = app.data_dir();
		check("data_dir", data_dir.ends_with(L"\\YurbaNativeClientTest") && app.crash_dir().ends_with(L"\\Crashes"));

		expose(app, s, token);
		app.on_second_instance = [&s](const std::vector<std::string>& args, const std::string&)
		{
			s.second_args = args;
		};

		native::window_options o;
		o.width = 640;
		o.height = 400;
		o.x = 40;
		o.y = 40;
		o.show = false; // never takes the focus from whoever runs the test

		native::window& w = app.open(o);
		check("the window opens", w.hwnd() != nullptr && w.id() != 0);
		if(!w.hwnd()) return 1;

		main_id = w.id();
		hook(w, s);

		std::thread steps(
			[&]
			{
				check("the page's calls are answered", wait_for(app, [&] { return s.finished; }, 20000));
				test_window(app, w, s);
				test_page_window(app, s);
				test_menus(app, w, s);
				test_files(app, w, s);
				test_devtools(app, w, s);
				test_second_instance(app, s);
				app.post([&app] { app.quit(7); });
			});

		const int code = app.run();
		steps.join();
		check("run returns the code of quit", code == 7, std::to_string(code));

		// the loop is over, so this is freed with the app, unused
		app.post([token, &late] { late = true; });

		w.on_close = [](native::window&) -> bool
		{
			throw native::error("from a callback");
		};
		SendMessageW((HWND) w.hwnd(), WM_CLOSE, 0, 0);

		std::string thrown;
		try
		{
			app.run();
		}
		catch(const native::error& e)
		{
			thrown = e.what();
		}
		check("run throws what a callback threw", thrown == "from a callback" && app.find(main_id) == &w, thrown);
	}

	check("destroying the app closes its window once", s.closed[main_id] == 1, std::to_string(s.closed[main_id]));
	check("the app frees its handlers and posted functions", token.use_count() == 1 && !late, std::to_string(token.use_count()));
	check("no current app", native::app::current() == nullptr);

	s.kept.resolve("too late");
	check("an answer after the app is gone", s.kept.settled());

	delete_folder(data_dir);

	printf("passed %d of %d\n", g_passed, g_total);
	return g_passed == g_total ? 0 : 1;
}
