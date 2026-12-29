#include <yurba/native/native.h>
#include "native_impl.h"
#include "toast.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <thread>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <atomic>
#include <functional>
#include <mutex>

namespace native = yurba::native;

static int g_pass = 0;
static int g_fail = 0;

static void check(const std::string& name, bool ok, const std::string& detail = "")
{
	if(ok)
		g_pass++;
	else
		g_fail++;

	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name.c_str(), detail.empty() ? "" : " | ", detail.c_str());
	fflush(stdout);
}

// CF_HDROP only, as Explorer offers files
class file_drag : public IDataObject
{
		LONG m_refs = 1;
		std::wstring m_list; // NUL-separated, ending with two NULs

	public:
		explicit file_drag(const std::vector<std::wstring>& paths)
		{
			for(const auto& p : paths)
			{
				m_list += p;
				m_list.push_back(L'\0');
			}

			m_list.push_back(L'\0');
		}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
		{
			if(riid == IID_IUnknown || riid == IID_IDataObject)
			{
				*ppv = static_cast<IDataObject*>(this);
				AddRef();
				return S_OK;
			}
			*ppv = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_refs); }

		ULONG STDMETHODCALLTYPE Release() override
		{
			LONG r = InterlockedDecrement(&m_refs);
			if(!r) delete this;
			return r;
		}

		HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* f) override
		{
			return f && f->cfFormat == CF_HDROP && (f->tymed & TYMED_HGLOBAL) ? S_OK : DV_E_FORMATETC;
		}

		HRESULT STDMETHODCALLTYPE GetData(FORMATETC* f, STGMEDIUM* m) override
		{
			if(QueryGetData(f) != S_OK) return DV_E_FORMATETC;

			HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + m_list.size() * sizeof(wchar_t));
			auto df = (DROPFILES*) GlobalLock(g);
			df->pFiles = sizeof(DROPFILES);
			df->fWide = TRUE;
			memcpy(df + 1, m_list.data(), m_list.size() * sizeof(wchar_t));
			GlobalUnlock(g);

			m->tymed = TYMED_HGLOBAL;
			m->hGlobal = g;
			m->pUnkForRelease = nullptr;

			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }

		HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override
		{
			if(out) out->ptd = nullptr;
			return E_NOTIMPL;
		}

		HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }

		HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC**) override { return E_NOTIMPL; }

		HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }

		HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }

		HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};

class notification_handler : public IUIAutomationNotificationEventHandler
{
		LONG m_refs = 1;
		std::function<void(const std::wstring&)> m_on;

	public:
		explicit notification_handler(std::function<void(const std::wstring&)> on) : m_on(std::move(on)) {}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
		{
			if(riid == IID_IUnknown || riid == __uuidof(IUIAutomationNotificationEventHandler))
			{
				*ppv = static_cast<IUIAutomationNotificationEventHandler*>(this);
				AddRef();
				return S_OK;
			}
			*ppv = nullptr;
			return E_NOINTERFACE;
		}

		ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_refs); }

		ULONG STDMETHODCALLTYPE Release() override
		{
			LONG r = InterlockedDecrement(&m_refs);
			if(!r) delete this;
			return r;
		}

		HRESULT STDMETHODCALLTYPE HandleNotificationEvent(IUIAutomationElement*, NotificationKind, NotificationProcessing, BSTR text,
		                                                  BSTR) override
		{
			m_on(text ? text : L"");
			return S_OK;
		}
};

static double cpu_ms()
{
	FILETIME c;
	FILETIME e;
	FILETIME k;
	FILETIME u;
	GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);

	auto ms = [](FILETIME f)
	{
		return (double) (((uint64_t) f.dwHighDateTime << 32) | f.dwLowDateTime) / 10000.0;
	};

	return ms(k) + ms(u);
}

static void json_tests()
{
	using native::json;
	json j = json::parse(R"({"a":[1,2.5,-3e2,true,null],"s":"при\u0432ет \ud83d\ude00 \"q\"\n","o":{}})");
	check("json parse", j["a"][1].number() == 2.5 && j["a"][2].number() == -300 && j["a"][3].boolean() && j["a"][4].is_null() &&
	                        j["s"].str() == "привет 😀 \"q\"\n" && j["o"].is_object());
	check("json round trip", json::parse(j.dump()) == j, j.dump());

	bool ok = true;
	json::parse("{\"a\":}", &ok);
	check("json malformed", !ok);

	check("json numbers", json(42).dump() == "42" && json(0.1).dump() == "0.1" && json(1e300).dump() == "1e+300", json(0.1).dump());

	std::string bin("\0\1\x7f\x80\xff", 5);
	json b = json::bytes(bin);
	check("json bytes", b.is_bytes() && b.bytes() == bin && json::parse(b.dump()).bytes() == bin, b.dump());

	json w;
	w["x"]["y"] = 1;
	w["list"].push_back("a");
	check("json build", w.dump() == R"({"x":{"y":1},"list":["a"]})", w.dump());
}

static void pack_tests()
{
	wchar_t tmp[MAX_PATH];
	GetTempPathW(MAX_PATH, tmp);
	std::wstring dir = std::wstring(tmp) + L"yn_pack_test_" + std::to_wstring(GetCurrentProcessId());

	native::util::make_dirs(dir + L"\\sub");

	std::string big(5000, 'x');
	native::util::write_file_atomic(dir + L"\\index.html", big);
	native::util::write_file_atomic(dir + L"\\sub\\пример.png", "PNGDATA");
	native::util::write_file_atomic(dir + L"\\.hidden", "no");

	std::string data;
	std::string error;
	size_t files = 0;
	bool packed = native::pack::pack_folder(dir, data, error, &files);

	native::pack::reader r;
	std::string a;
	std::string b;
	bool ok = packed && r.open(data.data(), data.size()) && r.read("index.html", a) && r.read("sub/пример.png", b);

	check("pack round trip", ok && a == big && b == "PNGDATA" && files == 2 && !r.has(".hidden") && data.size() < 1000,
	      error + " size " + std::to_string(data.size()));
	check("pack rejects garbage", !r.open("YNPK\1\0\0\0\5\0\0\0", 12));

	DeleteFileW((dir + L"\\index.html").c_str());
	DeleteFileW((dir + L"\\sub\\пример.png").c_str());
	DeleteFileW((dir + L"\\.hidden").c_str());
	RemoveDirectoryW((dir + L"\\sub").c_str());
	RemoveDirectoryW(dir.c_str());
}

static void serve_tests(native::app& app)
{
	auto* a = app.internal();
	std::string data;
	std::string mime;

	check("serve index", a->serve("https://app.localhost/", data, mime) && data.contains("native test") && mime.starts_with("text/html"));
	check("serve route fallback", a->serve("https://APP.localhost/some/route?x=1", data, mime) && data.contains("native test"));
	check("serve 404", a->serve("https://app.localhost/missing.png", data, mime) && data.contains("404"));
	check("serve no escape", a->serve("https://app.localhost/../secret.txt", data, mime) && data.contains("400"));
	check("serve other hosts", !a->serve("https://example.com/", data, mime));
	check("trusted", a->trusted("https://app.localhost/x") && a->trusted("https://app.localhost:443/") &&
	                     a->trusted("http://localhost:5173/a") && !a->trusted("https://evil.example/") &&
	                     !a->trusted("http://localhost:5174/") && !a->trusted("file:///C:/x.html"));
}

static int second_instance_main()
{
	native::app_options o;
	o.name = "YurbaNative test";
	o.id = "YurbaNativeTest";
	o.single_instance = true;

	native::app app(o);
	return app.primary() ? 3 : 0;
}

static int crash_main(const std::wstring& dir)
{
	native::app_options o;
	o.name = "CrashTest";
	o.id = "YurbaNativeTest";
	o.network = false;
	o.crash_dir = dir;

	native::app app(o);
	if(!app.ok()) return 2;

	// volatile, so the optimizer keeps it
	*(volatile int*) nullptr = 1;
	return 0;
}

// what a page gets on Windows N, which has no Media Foundation
static int no_media_main()
{
	_putenv_s("YURBA_HTML_NO_MEDIA_FOUNDATION", "1");

	native::app_options o;
	o.name = "NoMediaTest";
	o.id = "YurbaNativeTest";
	o.network = false;
	o.toasts = false;

	native::app app(o);
	if(!app.ok()) return 2;

	app.expose("test.result",
	           [](const native::json& a)
	           {
				   printf("%s %s\n", a[1].boolean() ? "ok" : "FAIL", a[0].str().c_str());
				   if(!a[1].boolean()) g_fail++;
			   });
	app.expose("test.done", [&app] { app.quit(g_fail ? 1 : 0); });

	native::window_options wo;
	wo.url = "no-media.html";
	wo.show = false;
	app.open(wo);

	return app.run();
}

static std::vector<std::wstring> list_files(const std::wstring& dir)
{
	std::vector<std::wstring> out;
	WIN32_FIND_DATAW fd;
	HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
	if(find == INVALID_HANDLE_VALUE) return out;

	do
	{
		if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(fd.cFileName);
	} while(FindNextFileW(find, &fd));

	FindClose(find);
	return out;
}

// whether this program's delay import table has the DLL
static bool delay_loads(const char* dll)
{
	const auto base = (const BYTE*) GetModuleHandleW(nullptr);
	const auto dos = (const IMAGE_DOS_HEADER*) base;
	const auto nt = (const IMAGE_NT_HEADERS*) (base + dos->e_lfanew);
	const IMAGE_DATA_DIRECTORY& at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
	if(!at.VirtualAddress) return false;

	for(auto d = (const IMAGE_DELAYLOAD_DESCRIPTOR*) (base + at.VirtualAddress); d->DllNameRVA; d++)
	{
		if(_stricmp((const char*) base + d->DllNameRVA, dll) == 0) return true;
	}
	return false;
}

// What the picture of the buttons must have, with the places and colors read from a system title bar of Windows 11.
static void controls_picture(float scale, bool dark)
{
	native::caption_buttons b;
	b.shown = true;
	b.active = true;
	b.dark = dark;
	b.scale = scale;
	b.right = 600;
	b.bottom = 400;
	b.hover = native::caption_button::close;

	const RECT r = b.strip();
	const int w = r.right - r.left;
	const uint32_t page = dark ? 0xff202020 : 0xfff3f3f3;

	std::vector<uint32_t> pixels((size_t) w * r.bottom, page);
	const bool drawn = b.paint(pixels.data());

	// the box that differs from the button's background
	const auto symbol = [&](native::caption_button which)
	{
		const RECT c = b.bounds(which);
		const uint32_t back = pixels[c.left - r.left + 1 + w];
		RECT box{w, r.bottom, 0, 0};

		for(int y = 0; y < c.bottom; y++)
		{
			for(int x = c.left - r.left; x < c.right - r.left; x++)
			{
				if(pixels[(size_t) y * w + x] == back) continue;
				box = {std::min<LONG>(box.left, x), std::min<LONG>(box.top, y), std::max<LONG>(box.right, x + 1),
				       std::max<LONG>(box.bottom, y + 1)};
			}
		}

		return box;
	};

	const RECT close = b.bounds(native::caption_button::close);
	const RECT square = symbol(native::caption_button::maximize);
	const RECT line = symbol(native::caption_button::minimize);
	const int size = (int) std::lround(10 * scale);
	const std::string name = "buttons at " + std::to_string((int) (scale * 100)) + (dark ? " %, dark" : " %, light");

	check(name + ": the close button is red", drawn && pixels[close.left - r.left + 1 + w] == 0xffc42b1c);
	check(name + ": icons",
	      square.right - square.left == size && square.bottom - square.top == size && line.right - line.left == size &&
	          line.bottom - line.top <= std::ceil(scale),
	      std::to_string(square.right - square.left) + "x" + std::to_string(square.bottom - square.top) + ", " +
	          std::to_string(line.right - line.left) + "x" + std::to_string(line.bottom - line.top));

	if(scale == 1)
		check(name + ": where Windows has them",
		      w == 138 && r.bottom == 31 && square.left == 63 && square.top == 10 && line.left == 18 && line.top == 15,
		      std::to_string(square.left) + "," + std::to_string(square.top) + " " + std::to_string(line.left) + "," +
		          std::to_string(line.top));
}

int wmain(int argc, wchar_t** argv)
{
	SetConsoleOutputCP(CP_UTF8);
	if(argc > 1 && std::wstring(argv[1]) == L"--as-second") return second_instance_main();
	if(argc > 2 && std::wstring(argv[1]) == L"--as-crash") return crash_main(argv[2]);
	if(argc > 1 && std::wstring(argv[1]) == L"--as-no-media") return no_media_main();

	json_tests();
	pack_tests();

	native::app_options o;
	o.name = "YurbaNative test";
	o.id = "YurbaNativeTest";
	o.single_instance = true;
	o.network = false;
	o.trusted_origins = {"http://localhost:5173"};

	std::wstring data_dir;
	{
		native::app app(o);
		check("app starts", app.ok() && app.primary());
		if(!app.ok()) return 1;

		data_dir = app.data_dir();

		serve_tests(app);

		app.expose("test.add", [](const native::json& a) { return a[0].number() + a[1].number(); });
		app.expose("test.whoami", [](const native::json&, native::context& c) { return c.win.id(); });
		app.expose("test.slow",
		           [](const native::json& a, native::context& c)
		           {
					   native::reply r = c.defer();
					   double v = a[0].number();

					   std::thread(
						   [r, v]
						   {
							   Sleep(50);
							   r.resolve(v * 2);
						   })
						   .detach();
				   });
		app.expose("test.fail", [](const native::json&) -> native::json { throw native::error("boom"); });
		app.expose("test.drop", [](const native::json&, native::context& c) { c.defer(); });
		app.expose("test.echo", [](const native::json& a) { return a[0]; });
		app.expose("test.nothing", [] {});
		app.expose("test.title", [](const native::json&, native::context& c) { return c.win.title(); });

		std::vector<std::string> second_args;
		app.on_second_instance = [&](const std::vector<std::string>& args, const std::string&)
		{
			second_args = args;
		};

		native::window_options wo;
		wo.width = 640;
		wo.height = 400;
		wo.x = 40;
		wo.y = 40;
		wo.frame = false;
		wo.controls = false;
		wo.show = false; // never takes the focus from whoever runs the test

		native::window& w = app.open(wo);
		HWND hwnd = (HWND) w.hwnd();
		check("window created", hwnd != nullptr);

		bool ready = false;
		bool clicked = false;
		native::json dropped;
		native::json menu_click;
		native::json accel_fired;
		std::string typed;
		std::string navigated;
		std::string page_drop;
		std::string chosen;
		std::string held;
		std::string from_thread;
		int results = 0;

		w.on_message = [&](native::window&, const std::string& type, const native::json& d)
		{
			if(type == "result")
			{
				results++;
				check("page: " + d["name"].str(), d["ok"].boolean(), d["detail"].str());
			}
			else if(type == "ready")
			{
				ready = true;
			}
			else if(type == "clicked")
			{
				clicked = true;
			}
			else if(type == "from-thread")
			{
				from_thread = d.str();
			}
			else if(type == "held")
			{
				held += d.str() + ";";
			}
			else if(type == "menu")
			{
				menu_click = d;
			}
			else if(type == "accel")
			{
				accel_fired = d;
			}
			else if(type == "dropped")
			{
				dropped = d;
			}
			else if(type == "page-drop")
			{
				page_drop = d.str();
			}
			else if(type == "chosen")
			{
				chosen = d.str();
			}
			else if(type == "typed" || type == "field")
			{
				typed = d.str();
			}
		};

		w.on_navigate = [&](native::window&, const std::string& url)
		{
			navigated = url;
			return false;
		};

		auto wait_for = [&](const std::function<bool()>& cond, int ms)
		{
			ULONGLONG end = GetTickCount64() + ms;
			while(!cond() && GetTickCount64() < end)
			{
				app.post([] {});

				MSG msg;
				while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
				{
					TranslateMessage(&msg);
					DispatchMessageW(&msg);
				}

				app.internal()->run_posted();
				app.internal()->tick();
				Sleep(5);
			}

			return cond();
		};

		bool ran = wait_for([&] { return ready; }, 20000);
		check("page ran", ran, std::to_string(results) + " results");

		std::thread([&] { app.emit("from-thread", "sent"); }).join();
		const bool early = !from_thread.empty();
		check("emit from another thread",
		      !early && !app.internal()->posted.empty() && wait_for([&] { return from_thread == "sent"; }, 3000),
		      early ? "the page ran on that thread" : from_thread);

		float s = GetDpiForWindow(hwnd) / 96.0f;
		auto S = [s](int css)
		{
			return (int) (css * s + 0.5f);
		};

		RECT wr;
		GetClientRect(hwnd, &wr);
		MapWindowPoints(hwnd, nullptr, (POINT*) &wr, 2);

		auto hit = [&](int x, int y)
		{
			return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(wr.left + S(x), wr.top + S(y)));
		};

		check("drag region", hit(100, 20) == HTCAPTION, std::to_string(hit(100, 20)));
		check("button in the bar is no-drag", hit(240, 20) == HTCLIENT);
		check("app-region: no-drag", hit(310, 20) == HTCLIENT, std::to_string(hit(310, 20)));
		check("page body is client", hit(300, 300) == HTCLIENT);
		const auto pixel = [&](int x, int y)
		{
			return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(x, y));
		};
		check("resize edges", pixel(wr.left - 1, wr.top + S(200)) == HTLEFT && pixel(wr.right, wr.top + S(200)) == HTRIGHT &&
		                          pixel(wr.left + S(320), wr.bottom) == HTBOTTOM && pixel(wr.left + S(320), wr.top + 1) == HTTOP);
		check("the page up to the window's edges",
		      pixel(wr.right - 1, wr.top + S(200)) == HTCLIENT && pixel(wr.left + S(320), wr.bottom - 1) == HTCLIENT);

		SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(S(60), S(100)));
		SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(S(60), S(100)));
		SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(S(60), S(100)));
		check("click", wait_for([&] { return clicked; }, 3000));

		// Alt and the Windows key are read from the keyboard, so they are not looked at here
		w.eval("for(const t of ['mousedown', 'mouseup']) addEventListener(t, e => yurba.send('held', [+e.ctrlKey, +e.shiftKey, "
		       "e.buttons].join(' ')))");
		SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON | MK_CONTROL, MAKELPARAM(S(300), S(300)));
		SendMessageW(hwnd, WM_LBUTTONUP, MK_SHIFT, MAKELPARAM(S(300), S(300)));
		check("keys and buttons of the mouse events", wait_for([&] { return held == "1 0 1;0 1 0;"; }, 3000), held);

		SendMessageW(hwnd, WM_SETFOCUS, 0, 0);
		SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(S(100), S(155)));
		SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(S(100), S(155)));

		for(wchar_t c : std::wstring(L"hi ю"))
		{
			SendMessageW(hwnd, WM_CHAR, c, 0);
		}

		check("typing", wait_for([&] { return typed == "hi ю"; }, 3000), typed);

		{
			wchar_t tmp[MAX_PATH];
			GetTempPathW(MAX_PATH, tmp);

			std::wstring real = std::wstring(tmp) + L"yn_drop_" + std::to_wstring(GetCurrentProcessId()) + L".txt";
			native::util::write_file_atomic(real, "dropped text");

			IDropTarget* target = w.internal()->drop;
			check("drop target registered", target != nullptr);

			auto screen = [&](int x, int y)
			{
				POINT p = {S(x), S(y)};
				ClientToScreen(hwnd, &p);
				return POINTL{p.x, p.y};
			};

			const DWORD all = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
			if(target)
			{
				auto* data = new file_drag({L"C:\\Темп\\a.md", L"D:\\b.txt"});
				DWORD e1 = all;
				DWORD e2 = all;

				target->DragEnter(data, MK_LBUTTON, screen(30, 60), &e1);
				target->Drop(data, MK_LBUTTON, screen(30, 60), &e2);
				data->Release();

				wait_for([&] { return !dropped.is_null(); }, 3000);
				check("files dropped",
				      e1 == DROPEFFECT_COPY && e2 == DROPEFFECT_COPY && dropped["paths"].size() == 2 &&
				          dropped["paths"][0].str() == "C:\\Темп\\a.md" && std::abs(dropped["x"].number() - 30) < 1 &&
				          std::abs(dropped["y"].number() - 60) < 1,
				      dropped.dump());

				dropped = native::json();
				data = new file_drag({real});
				e1 = all;
				e2 = all;
				DWORD e3 = all;

				target->DragEnter(data, MK_LBUTTON, screen(340, 120), &e1);
				target->DragOver(MK_LBUTTON, screen(350, 130), &e2);
				target->Drop(data, MK_LBUTTON, screen(350, 130), &e3);
				data->Release();

				wait_for([&] { return !page_drop.empty(); }, 3000);

				std::string name = native::util::narrow(real.substr(real.find_last_of(L'\\') + 1));
				check("drop on the page: dataTransfer.files", page_drop == name + "=dropped text" && e3 == DROPEFFECT_COPY, page_drop);
				check("drop on the page: no window event", dropped.is_null(), dropped.dump());

				data = new file_drag({real});
				e1 = all;

				target->DragEnter(data, MK_LBUTTON, screen(340, 120), &e1);
				target->DragLeave();
				data->Release();
			}

			native::embed::file_request asked;
			w.on_choose_files =
				[&](native::window&, const native::embed::file_request& r, std::function<void(std::vector<std::string>)> done)
			{
				asked = r;
				done({native::util::narrow(real)});
				return true;
			};

			SendMessageW(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(S(370), S(215)));
			SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(S(370), S(215)));
			SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(S(370), S(215)));
			wait_for([&] { return !chosen.empty(); }, 3000);
			check("file input: the chosen file", asked.accept == ".txt" && asked.patterns == "*.txt" && chosen.contains("=dropped text"),
			      chosen + " | " + asked.patterns);

			w.on_choose_files = nullptr;
			DeleteFileW(real.c_str());
		}

		w.eval("location.href = 'https://example.com/page'");
		check("external navigation", wait_for([&] { return !navigated.empty(); }, 3000) && w.url().contains("app.localhost"), navigated);

		{
			STARTUPINFOW si{sizeof(si)};
			PROCESS_INFORMATION pi{};

			std::wstring cmd = L"\"" + native::util::exe_path() + L"\" --as-second hello";
			bool started = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
			DWORD code = 99;

			if(started)
			{
				// it waits for our answer to WM_COPYDATA, so keep the loop running
				wait_for([&] { return WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0; }, 10000);
				GetExitCodeProcess(pi.hProcess, &code);
				CloseHandle(pi.hProcess);
				CloseHandle(pi.hThread);
			}

			wait_for([&] { return !second_args.empty(); }, 3000);
			check("second instance", started && code == 0 && second_args.size() == 2 && second_args[1] == "hello",
			      "exit " + std::to_string(code));
		}

		{
			// its lines go to this program's output
			STARTUPINFOW si{sizeof(si)};
			PROCESS_INFORMATION pi{};

			std::wstring cmd = L"\"" + native::util::exe_path() + L"\" --as-no-media";
			bool started = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi) != FALSE;
			DWORD code = 99;

			if(started)
			{
				if(WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 98);
				GetExitCodeProcess(pi.hProcess, &code);
				CloseHandle(pi.hProcess);
				CloseHandle(pi.hThread);
			}

			check("pages without Media Foundation", started && code == 0, "exit " + std::to_string(code));
			check("Media Foundation is loaded on demand", delay_loads("mfplat.dll") && delay_loads("mfreadwrite.dll"));
		}

		{
			// Only counted, not pumped: a WM_PAINT that stays in the queue would hang the loops of this test.
			HDC dc = CreateCompatibleDC(nullptr);
			PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT);
			DeleteDC(dc);

			int paints = 0;
			MSG msg;
			while(paints < 50 && PeekMessageW(&msg, hwnd, WM_PAINT, WM_PAINT, PM_REMOVE))
			{
				DispatchMessageW(&msg);
				paints++;
			}

			check("PrintWindow on a hidden window ends", !IsWindowVisible(hwnd) && paints < 50, std::to_string(paints) + " WM_PAINT");

			if(paints == 50)
			{
				PAINTSTRUCT ps;
				BeginPaint(hwnd, &ps);
				EndPaint(hwnd, &ps);
			}
		}

		{
			std::wstring dir = app.data_dir() + L"\\CrashTest";
			native::util::make_dirs(dir);

			for(const std::wstring& old : list_files(dir))
				DeleteFileW((dir + L"\\" + old).c_str());

			STARTUPINFOW si{sizeof(si)};
			PROCESS_INFORMATION pi{};

			std::wstring cmd = L"\"" + native::util::exe_path() + L"\" --as-crash \"" + dir + L"\"";
			bool started = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;

			std::string report;
			if(started)
			{
				WaitForSingleObject(pi.hProcess, 30000);
				CloseHandle(pi.hProcess);
				CloseHandle(pi.hThread);
				for(const std::wstring& name : list_files(dir))
				{
					std::string text;
					if(native::util::read_file(dir + L"\\" + name, text) && text.contains("CRASH: exception")) report = text;
				}
			}
			check("crash report", !report.empty() && report.contains("native_test!"),
			      report.empty() ? "no report" : report.substr(0, report.find('\n')));
		}

		{
			unsigned char fvirt = 0;
			unsigned short vk = 0;

			bool keys = native::util::parse_accelerator("Ctrl+S", fvirt, vk) && vk == 'S' && (fvirt & FCONTROL) && !(fvirt & FSHIFT);
			keys =
				keys && native::util::parse_accelerator("Ctrl+Shift+P", fvirt, vk) && vk == 'P' && (fvirt & FCONTROL) && (fvirt & FSHIFT);
			keys = keys && native::util::parse_accelerator("F5", fvirt, vk) && vk == VK_F5;
			keys = keys && native::util::parse_accelerator("Alt+Enter", fvirt, vk) && vk == VK_RETURN && (fvirt & FALT);
			keys = keys && !native::util::parse_accelerator("Cmd+S", fvirt, vk);
			keys = keys && !native::util::parse_accelerator("Nonsense", fvirt, vk);
			check("accelerator keys", keys);

			w.set_menu(native::json::array({
				native::json::object(
					{{"label", "File"},
			         {"submenu", native::json::array({native::json::object({{"id", "new"}, {"label", "New"}, {"accelerator", "Ctrl+N"}}),
			                                          native::json("-"), native::json::object({{"id", "quit"}, {"label", "Quit"}})})}}),
			}));

			HMENU bar = GetMenu((HWND) w.hwnd());
			check("menu bar", bar != nullptr && GetMenuItemCount(bar) == 1 && GetMenuItemCount(GetSubMenu(bar, 0)) == 3,
			      bar ? std::to_string(GetMenuItemCount(bar)) : "none");

			SendMessageW((HWND) w.hwnd(), WM_COMMAND, MAKEWPARAM(1, 0), 0);
			wait_for([&] { return !menu_click.is_null(); }, 2000);
			check("menu item click", menu_click["id"].str() == "new", menu_click.dump());

			app.set_accelerators(native::json::array({native::json::object({{"key", "Ctrl+Shift+K"}, {"id", "palette"}})}));
			// the key itself would need the real message loop
			SendMessageW((HWND) w.hwnd(), WM_COMMAND, MAKEWPARAM(0x8000, 1), 0);
			wait_for([&] { return !accel_fired.is_null(); }, 2000);
			check("accelerator event", accel_fired["id"].str() == "palette", accel_fired.dump());

			w.clear_menu();
			check("menu removed", GetMenu((HWND) w.hwnd()) == nullptr);
		}

		{
			std::wstring pdf = native::embed::pdf_printer();
			wchar_t tmpdir[MAX_PATH] = {};
			GetTempPathW(MAX_PATH, tmpdir);
			std::wstring path = std::wstring(tmpdir) + L"yurbanative_test_print.pdf";
			DeleteFileW(path.c_str());

			int pages = w.print_page_count();
			bool made = false;
			std::string detail;

			if(!pdf.empty())
			{
				bool asked = w.print_to_pdf(path);

				std::string head;
				if(FILE* f = _wfopen(path.c_str(), L"rb"))
				{
					char buf[8] = {};
					head.assign(buf, fread(buf, 1, 5, f));
					fclose(f);
				}

				detail = "asked=" + std::to_string(asked) + " head=" + head +
				         " exists=" + std::to_string(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) +
				         " path=" + native::util::narrow(path);
				made = asked && head.starts_with("%PDF");
				DeleteFileW(path.c_str());
			}

			check("print: page count", pages >= 1, std::to_string(pages));
			check("print to PDF", pdf.empty() || made, pdf.empty() ? "no PDF printer" : detail);
			check("print: the window keeps its page", w.hwnd() != nullptr && !w.url().empty(), w.url());
		}

		{
			HWND hw = (HWND) w.hwnd();
			std::atomic<bool> done{false};
			bool button = false;
			bool invoked = false;
			bool field = false;
			bool set = false;
			std::wstring button_name;
			std::wstring doc_type;

			clicked = false;
			typed.clear();

			std::thread client(
				[&]
				{
					CoInitializeEx(nullptr, COINIT_MULTITHREADED);
					{
						using Microsoft::WRL::ComPtr;
						ComPtr<IUIAutomation> ua;

						if(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))))
						{
							ComPtr<IUIAutomationElement> win;
							ua->ElementFromHandle(hw, &win);

							auto by_id = [&](const wchar_t* id)
							{
								ComPtr<IUIAutomationElement> el;

								VARIANT v;
								v.vt = VT_BSTR;
								v.bstrVal = SysAllocString(id);

								ComPtr<IUIAutomationCondition> cond;
								ua->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, &cond);
								VariantClear(&v);
								if(win && cond) win->FindFirst(TreeScope_Descendants, cond.Get(), &el);

								return el;
							};

							ComPtr<IUIAutomationTreeWalker> walker;
							ua->get_ControlViewWalker(&walker);

							ComPtr<IUIAutomationElement> doc;
							if(walker && win) walker->GetFirstChildElement(win.Get(), &doc);
							if(doc)
							{
								BSTR t = nullptr;
								doc->get_CurrentLocalizedControlType(&t);
								if(t) doc_type = t;
								SysFreeString(t);
							}

							if(auto b = by_id(L"click"))
							{
								CONTROLTYPEID ct = 0;
								b->get_CurrentControlType(&ct);

								BSTR name = nullptr;
								b->get_CurrentName(&name);
								if(name) button_name = name;
								SysFreeString(name);

								button = ct == UIA_ButtonControlTypeId;

								ComPtr<IUIAutomationInvokePattern> inv;
								if(SUCCEEDED(b->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&inv))) && inv)
									invoked = SUCCEEDED(inv->Invoke());
							}
							if(auto f = by_id(L"field"))
							{
								CONTROLTYPEID ct = 0;
								f->get_CurrentControlType(&ct);

								field = ct == UIA_EditControlTypeId;

								ComPtr<IUIAutomationValuePattern> val;
								if(SUCCEEDED(f->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&val))) && val)
									set = SUCCEEDED(val->SetValue(SysAllocString(L"uia")));
							}
						}
					}
					CoUninitialize();
					done = true;
				});
			// the client's calls arrive on this thread
			wait_for([&] { return done.load(); }, 30000);
			client.join();
			wait_for([&] { return clicked && typed == "uia"; }, 3000);

			check("uia: the document", !doc_type.empty(), native::util::narrow(doc_type));
			check("uia: a button by its id", button, native::util::narrow(button_name));
			check("uia: invoke presses it", invoked && clicked);
			check("uia: an edit field by its id", field);
			check("uia: set a value types it", set && typed == "uia", typed);
		}

		{
			HWND hw = (HWND) w.hwnd();
			std::atomic<bool> done{false};
			std::wstring doc_text;
			std::wstring line_text;
			std::wstring word_owner;
			int word_boxes = -1;
			int caret_at_end = -1;

			std::thread client(
				[&]
				{
					CoInitializeEx(nullptr, COINIT_MULTITHREADED);
					{
						using Microsoft::WRL::ComPtr;
						ComPtr<IUIAutomation> ua;
						if(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))))
						{
							ComPtr<IUIAutomationElement> win;
							ComPtr<IUIAutomationElement> doc;
							ComPtr<IUIAutomationElement> field;
							ua->ElementFromHandle(hw, &win);

							ComPtr<IUIAutomationTreeWalker> walker;
							ua->get_ControlViewWalker(&walker);
							if(walker && win) walker->GetFirstChildElement(win.Get(), &doc);

							auto text_of = [](IUIAutomationTextRange* r)
							{
								BSTR s = nullptr;
								std::wstring out;
								if(r && SUCCEEDED(r->GetText(-1, &s)) && s) out = s;
								SysFreeString(s);

								return out;
							};

							ComPtr<IUIAutomationTextPattern> tp;
							if(doc) doc->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tp));
							if(tp)
							{
								ComPtr<IUIAutomationTextRange> all;
								ComPtr<IUIAutomationTextRange> word;
								tp->get_DocumentRange(&all);
								doc_text = text_of(all.Get());

								BSTR what = SysAllocString(L"for");
								if(all) all->FindText(what, FALSE, FALSE, &word);
								SysFreeString(what);

								if(word)
								{
									SAFEARRAY* rects = nullptr;
									if(SUCCEEDED(word->GetBoundingRectangles(&rects)) && rects)
									{
										LONG hi = -1;
										SafeArrayGetUBound(rects, 1, &hi);
										word_boxes = (int) (hi + 1) / 4;
										SafeArrayDestroy(rects);
									}

									ComPtr<IUIAutomationElement> owner;
									word->GetEnclosingElement(&owner);

									BSTR name = nullptr;
									if(owner && SUCCEEDED(owner->get_CurrentName(&name)) && name) word_owner = name;
									SysFreeString(name);

									word->ExpandToEnclosingUnit(TextUnit_Line);
									line_text = text_of(word.Get());
								}
							}

							// the earlier check typed "uia" into the field
							VARIANT v;
							v.vt = VT_BSTR;
							v.bstrVal = SysAllocString(L"field");
							ComPtr<IUIAutomationCondition> cond;
							ua->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, &cond);
							VariantClear(&v);
							if(win && cond) win->FindFirst(TreeScope_Descendants, cond.Get(), &field);

							ComPtr<IUIAutomationTextPattern> ftp;
							if(field) field->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&ftp));

							if(ftp)
							{
								ComPtr<IUIAutomationTextRangeArray> sel;
								ComPtr<IUIAutomationTextRange> all;
								ComPtr<IUIAutomationTextRange> caret;

								ftp->GetSelection(&sel);
								ftp->get_DocumentRange(&all);

								int n = 0;
								if(sel) sel->get_Length(&n);
								if(n == 1 && SUCCEEDED(sel->GetElement(0, &caret)) && caret && all)
								{
									int a = 1;
									int b = 1;

									caret->CompareEndpoints(TextPatternRangeEndpoint_Start, all.Get(), TextPatternRangeEndpoint_End, &a);
									caret->CompareEndpoints(TextPatternRangeEndpoint_End, all.Get(), TextPatternRangeEndpoint_End, &b);

									caret_at_end = a == 0 && b == 0 ? 1 : 0;
								}
							}
						}
					}
					CoUninitialize();
					done = true;
				});
			wait_for([&] { return done.load(); }, 30000);
			client.join();

			check("uia text: the document's text", doc_text.contains(L"Plain text for reading"),
			      native::util::narrow(doc_text.substr(0, 120)));
			check("uia text: a word's box", word_boxes == 1, std::to_string(word_boxes));
			check("uia text: the line around a word", line_text == L"Plain text for reading", native::util::narrow(line_text));
			check("uia text: the element of a word", word_owner == L"Plain text for reading", native::util::narrow(word_owner));
			check("uia text: a field's caret", caret_at_end == 1, std::to_string(caret_at_end));
		}

		{
			HWND hw = (HWND) w.hwnd();
			std::atomic<bool> registered{false};
			std::atomic<bool> finished{false};
			std::atomic<bool> heard{false};
			std::wstring heard_text;
			std::mutex heard_lock;

			std::thread client(
				[&]
				{
					CoInitializeEx(nullptr, COINIT_MULTITHREADED);
					{
						using Microsoft::WRL::ComPtr;
						ComPtr<IUIAutomation5> ua;
						ComPtr<IUIAutomationElement> win;

						auto* handler = new notification_handler(
							[&](const std::wstring& text)
							{
								std::lock_guard<std::mutex> g(heard_lock);
								heard_text = text;
								heard = true;
							});

						if(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))))
						{
							ua->ElementFromHandle(hw, &win);
							if(win && SUCCEEDED(ua->AddNotificationEventHandler(win.Get(), TreeScope_Subtree, nullptr, handler)))
							{
								registered = true;
								for(int i = 0; i < 1000 && !heard; i++)
									Sleep(10);

								ua->RemoveNotificationEventHandler(win.Get(), handler);
							}
						}
						handler->Release();
					}
					CoUninitialize();
					finished = true;
				});
			wait_for([&] { return registered.load() || finished.load(); }, 10000);
			w.eval("document.getElementById('status').textContent = 'Saved'");
			wait_for([&] { return heard.load() || finished.load(); }, 10000);

			client.join();
			std::lock_guard<std::mutex> g(heard_lock);

			check("uia live: a status change is announced", registered && heard_text == L"Saved", native::util::narrow(heard_text));
		}

		{
			native::window* d = w.open_devtools(false);
			std::string seen;

			if(d)
			{
				// the tools' page isn't trusted, so it reports through the console
				d->on_console = [&](native::window&, int, const std::string& text)
				{
					if(text.starts_with("DT "))
						seen = text.substr(3);
					else if(getenv("YN_DT_DEBUG"))
						printf("  [devtools console] %s\n", text.c_str());
				};

				for(int i = 0; i < 30 && !seen.contains("field"); i++)
				{
					wait_for([] { return false; }, 300);
					d->eval(getenv("YN_DT_DEBUG")
					            ? "console.log('DTX ' + JSON.stringify({len: document.body && document.body.innerHTML.length, "
					              "host: typeof DevToolsHost, url: location.href, ready: document.readyState, "
					              "text: document.body && document.body.textContent.slice(0, 300)}))"
					            : "console.log('DT ' + (document.body ? document.body.textContent : ''))");
					wait_for([&] { return !seen.empty(); }, 300);
				}
			}

			check("devtools window", d != nullptr && w.devtools_open());
			check("devtools shows the page", seen.contains("field"),
			      (d ? d->url() : std::string("no window")) + " | " + seen.substr(0, 160));

			w.close_devtools();
			wait_for([&] { return !w.devtools_open(); }, 2000);
			check("devtools closed", !w.devtools_open());
		}

		{
			bool ready = native::toast::available();
			bool shown = false;

			if(ready)
			{
				native::toast::options t;
				t.title = "YurbaNative test";
				t.body = "A notification with a button";
				t.silent = true;
				t.buttons.push_back({"ok", "OK"});
				shown = native::toast::show(t, nullptr, nullptr);
				native::toast::clear_history();
				native::toast::uninstall_shortcut("YurbaNative test");
			}

			// notifications may be off for the whole system
			check("windows notification", !ready || shown, ready ? "shown" : "notifications unavailable");
		}

		{
			wait_for([] { return false; }, 300);

			double before = cpu_ms();
			ULONGLONG end = GetTickCount64() + 1500;
			while(GetTickCount64() < end)
			{
				int wait = app.internal()->tick();
				app.internal()->run_posted();
				MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) std::max(1, wait), QS_ALLINPUT, MWMO_INPUTAVAILABLE);

				MSG msg;
				while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
					DispatchMessageW(&msg);
			}

			double used = cpu_ms() - before;
			check("idle CPU", used < 150, std::to_string((int) used) + " ms of CPU in 1.5 s");
		}

		for(const float scale : {1.f, 1.5f})
		{
			controls_picture(scale, false);
			controls_picture(scale, true);
		}

		{
			native::window_options co;
			co.url = "controls.html";
			co.width = 600;
			co.height = 300;
			co.frame = false;
			co.show = false;

			native::window& c = app.open(co);
			const HWND ch = (HWND) c.hwnd();

			native::json area;
			int reports = 0;
			const auto listen = [&](native::window&, const std::string& type, const native::json& d)
			{
				if(type != "area") return;
				area = d;
				reports++;
			};

			const auto is = [&](const char* what, double x, double y, double width, double height)
			{
				const native::json& a = area[what];
				return std::abs(a[0].number() - x) < 1 && std::abs(a[1].number() - y) < 1 && std::abs(a[2].number() - width) < 1.5 &&
				       std::abs(a[3].number() - height) < 1.5;
			};

			// DIPs from the right edge and the top
			const auto at = [&](native::window& of, int from_right, int y)
			{
				RECT r;
				GetClientRect((HWND) of.hwnd(), &r);
				MapWindowPoints((HWND) of.hwnd(), nullptr, (POINT*) &r, 2);
				return SendMessageW((HWND) of.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(r.right - S(from_right), r.top + S(y)));
			};

			c.on_message = listen;
			wait_for([&] { return reports > 0; }, 10000);
			check("controls: the page's area", area["visible"].boolean() && is("area", 0, 0, 600 - 138, 31), area.dump());
			check("controls: env()", is("bar", 0, 0, 600 - 138, 31) && std::abs(area["sum"].number() - (600 - 148)) < 1.5, area.dump());

			// the frame that shows the page
			wait_for([&] { return c.internal()->presented; }, 5000);
			check("controls: hit test",
			      at(c, 115, 15) == HTMINBUTTON && at(c, 70, 15) == HTMAXBUTTON && at(c, 23, 15) == HTCLOSE &&
			          at(c, 150, 15) == HTCAPTION && at(c, 70, 40) == HTCLIENT,
			      std::to_string(at(c, 115, 15)) + " " + std::to_string(at(c, 70, 15)) + " " + std::to_string(at(c, 23, 15)));
			check("controls: the edge resizes", at(c, 70, 1) == HTTOP && at(c, 1, 1) == HTTOPRIGHT && at(c, -1, 20) == HTRIGHT);
			check("controls: close reaches the edge", at(c, 1, 20) == HTCLOSE);

			{
				std::wstring names;
				std::atomic<bool> finished{false};
				std::thread client(
					[&]
					{
						CoInitializeEx(nullptr, COINIT_MULTITHREADED);
						{
							using Microsoft::WRL::ComPtr;
							ComPtr<IUIAutomation> ua;
							ComPtr<IUIAutomationElement> win;
							ComPtr<IUIAutomationTreeWalker> walker;
							ComPtr<IUIAutomationElement> el;

							if(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))) &&
						       SUCCEEDED(ua->ElementFromHandle(ch, &win)) && SUCCEEDED(ua->get_ControlViewWalker(&walker)))
								walker->GetLastChildElement(win.Get(), &el);

							for(int i = 0; i < 3 && el; i++)
							{
								CONTROLTYPEID type = 0;
								BSTR name = nullptr;
								BSTR id = nullptr;
								ComPtr<IUIAutomationInvokePattern> invoke;
								el->get_CurrentControlType(&type);
								el->get_CurrentName(&name);
								el->get_CurrentAutomationId(&id);
								el->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke));

								if(type == UIA_ButtonControlTypeId && name && *name && invoke)
									names += std::wstring(id ? id : L"") + L"=" + name + L" ";
								SysFreeString(name);
								SysFreeString(id);

								ComPtr<IUIAutomationElement> before;
								walker->GetPreviousSiblingElement(el.Get(), &before);
								el = before;
							}
						}
						CoUninitialize();
						finished = true;
					});
				wait_for([&] { return finished.load(); }, 15000);
				client.join();
				check("controls: UI Automation", names.contains(L"Close=") && names.contains(L"Maximize=") && names.contains(L"Minimize="),
				      native::util::narrow(names));
			}

			const auto look = [&](const std::function<void()>& change)
			{
				const int before = reports;
				change();
				return wait_for([&] { return reports > before; }, 5000);
			};

			bool told = look([&] { c.eval("yurba.native.window.setControls({ height: 52 })"); });
			check("controls: height from the page",
			      told && area["event"].str() == "geometrychange" && area["same"].boolean() && is("area", 0, 0, 600 - 138, 52) &&
			          is("bar", 0, 0, 600 - 138, 52) && at(c, 70, 48) == HTMAXBUTTON,
			      area.dump());

			told = look([&] { c.set_size(500, 300); });
			check("controls: the area follows the window", told && is("area", 0, 0, 500 - 138, 52) && is("bar", 0, 0, 500 - 138, 52),
			      area.dump());

			// the style alone: a hidden window can't be maximized without showing it
			const LONG_PTR style = GetWindowLongPtrW(ch, GWL_STYLE);
			SetWindowLongPtrW(ch, GWL_STYLE, style | WS_MAXIMIZE);
			c.internal()->update_controls();
			const std::wstring restore = c.internal()->controls.name(native::caption_button::maximize);
			const bool top = at(c, 70, 0) == HTMAXBUTTON;
			SetWindowLongPtrW(ch, GWL_STYLE, style);
			c.internal()->update_controls();
			check("controls: restore while maximized",
			      top && !restore.empty() && restore != c.internal()->controls.name(native::caption_button::maximize),
			      native::util::narrow(restore));

			told = look([&] { c.set_controls(false); });
			check("controls: off",
			      told && !area["visible"].boolean(true) && is("area", 0, 0, 0, 0) && is("bar", 5, 6, 250, 77) &&
			          std::abs(area["sum"].number() - 100) < 1 && at(c, 23, 15) == HTCLIENT,
			      area.dump());
			look([&] { c.set_controls(true); });

			int closes = 0;
			c.on_close = [&](native::window&)
			{
				closes++;
				return closes > 1;
			};
			const auto press = [&](WPARAM down, WPARAM up)
			{
				SendMessageW(ch, WM_NCLBUTTONDOWN, down, 0);
				SendMessageW(ch, WM_NCLBUTTONUP, up, 0);
				wait_for([] { return false; }, 100);
			};

			press(HTCLOSE, HTMINBUTTON);
			check("controls: let go elsewhere", closes == 0);
			press(HTCLOSE, HTCLOSE);
			check("controls: close asks on_close", closes == 1 && IsWindow(ch));
			press(HTCLOSE, HTCLOSE);
			check("controls: close", closes == 2 && !IsWindow(ch));

			co.resizable = false;
			reports = 0;
			native::window& fixed = app.open(co);
			fixed.on_message = listen;
			wait_for([&] { return reports > 0; }, 10000);
			check("controls: no maximize button in a fixed window",
			      is("area", 0, 0, 600 - 92, 31) && at(fixed, 70, 15) == HTMINBUTTON && at(fixed, 23, 15) == HTCLOSE, area.dump());
			fixed.close();

			// the C API's default
			native::app_options& options = app.internal()->opt;
			options.window_controls = false;
			const auto from = [&](const char* text)
			{
				return native::window_options_from(native::json::parse(text), app.internal()->window_defaults()).controls;
			};
			check("controls: options", !from("{}").visible && from("{\"controls\":true}").visible &&
			                               from("{\"controls\":{\"height\":40}}").visible &&
			                               from("{\"controls\":{\"height\":40}}").height == 40);
			options.window_controls = true;
			check("controls: on by default", from("{}").visible && !from("{\"controls\":false}").visible);
		}

		w.eval("yurba.native.window.close()");

		ULONGLONG t0 = GetTickCount64();
		int code = app.run();

		check("closed from the page", code == 0 && app.windows().empty() && GetTickCount64() - t0 < 5000);
	}

	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW((data_dir + L"\\WebStorage\\localstorage\\*").c_str(), &fd);
	int files = 0;

	if(h != INVALID_HANDLE_VALUE)
	{
		do
		{
			if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files++;
		} while(FindNextFileW(h, &fd));
		FindClose(h);
	}
	check("localStorage on disk", files > 0);

	std::wstring list = data_dir + L'\0';
	SHFILEOPSTRUCTW op{};
	op.wFunc = FO_DELETE;
	op.pFrom = list.c_str();
	op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
	SHFileOperationW(&op);

	printf("passed %d of %d\n", g_pass, g_pass + g_fail);
	return g_fail ? 1 : 0;
}
