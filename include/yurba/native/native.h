#pragma once

// Everything runs on the thread that created the app, except reply and app::post, which work from any thread.

#include <yurba/embed/embed.h>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace yurba
{
	namespace native
	{
		using json = yurba::embed::json;
		using error = yurba::embed::error;
		using reply = yurba::embed::reply;

		class app;
		class window;

		class context
		{
			public:
				window& win;
				const std::string& page_url; // the calling page or frame

				// the handler's return value is ignored once deferred
				reply defer() { return m_call.defer(); }

				bool deferred() const { return m_call.deferred(); }

				// the page gets undefined
				void no_result() { m_call.no_result(); }

				bool has_result() const { return m_call.has_result(); }

				context(window& w, yurba::embed::call& c) : win(w), page_url(c.page_url), m_call(c) {}

			private:
				yurba::embed::call& m_call;
		};

		using handler = std::function<json(const json& args, context& ctx)>;

		enum class backdrop
		{
			none,
			mica,        // Windows 11
			acrylic,     // Windows 11
			transparent, // frameless windows only
		};

		enum class theme
		{
			system,
			light,
			dark,
		};

		// sizes in DIPs
		struct window_options
		{
				std::string title;              // empty: the page's <title>
				std::string url = "index.html"; // relative to https://app.localhost/
				int width = 1024;
				int height = 720;
				int min_width = 200;
				int min_height = 120;
				int x = INT32_MIN; // screen px; INT32_MIN: centered on the cursor's monitor
				int y = INT32_MIN;
				bool resizable = true;
				// false: the page draws its own title bar with app-region: drag
				bool frame = true;
				backdrop background = backdrop::none;
				theme title_theme = theme::system;
				bool show = true; // shown once the first page is drawn
				bool maximized = false;
				bool always_on_top = false;
				bool taskbar = true;
		};

		class window
		{
			public:
				~window();
				window(const window&) = delete;
				window& operator=(const window&) = delete;

				int id() const;
				void* hwnd() const;

				void load(const std::string& url);
				void reload();
				std::string url() const;
				// to the page's yurba.on(type, fn)
				void send(const std::string& type, const json& data = json());
				void eval(const std::string& script);

				void set_title(const std::string& title);
				std::string title() const;
				void show();
				void hide();
				bool visible() const;
				void focus();
				void minimize();
				void maximize();
				void restore();
				bool maximized() const;
				bool minimized() const;
				void set_fullscreen(bool on);
				bool fullscreen() const;
				void set_always_on_top(bool on);
				// DIPs of the client area
				void set_size(int width, int height);
				void center();
				// each blocks for as long as the printer driver takes
				bool print(const embed::print_options& o = embed::print_options());
				bool print_dialog(const embed::print_options& o = embed::print_options());
				bool print_to_pdf(const std::wstring& path, const embed::print_options& o = embed::print_options());
				int print_page_count(const embed::print_options& o = embed::print_options());
				// null if app_options::devtools is off
				window* open_devtools(bool show = true);
				void close_devtools();
				bool devtools_open() const;
				// [{label, submenu: [{id, label, accelerator?, checked?, enabled?} or "-"]}]; frameless windows have none
				void set_menu(const json& items);
				void clear_menu();
				// ignores preventClose; safe inside a handler
				void close();

				// false keeps the window open; not called for close()
				std::function<bool(window&)> on_close;
				std::function<void(window&)> on_closed;
				std::function<void(window&, const std::string& type, const json& data)> on_message;
				// non-app URLs; true lets the window navigate, by default they open in the default browser
				std::function<bool(window&, const std::string& url)> on_navigate;
				// level 0 log, 1 info, 2 warn, 3 error, 4 debug
				std::function<void(window&, int level, const std::string& text)> on_console;
				// return true and call done later on the app's thread (empty: cancelled); false shows the open dialog
				std::function<bool(window&, const embed::file_request& request, std::function<void(std::vector<std::string>)> done)>
					on_choose_files;

				struct impl;

				impl* internal() const { return m.get(); }

			private:
				friend class app;
				window();
				std::unique_ptr<impl> m;
		};

		struct app_options
		{
				std::string name = "YurbaNative app";
				// data folder name and single-instance key; empty: name
				std::string id;
				// a second copy hands its command line to the first and gets primary() == false
				bool single_instance = false;
				bool quit_on_last_window_closed = true;
				bool jit = true;
				bool network = true; // false: pages get only the app's files
				bool builtins = true;
				// also --ui <folder> or YURBA_NATIVE_UI
				std::wstring ui_dir;
				// also --dev or YURBA_NATIVE_DEV=1
				bool dev = false;
				bool devtools = true;
				// other origins whose pages may call native functions
				std::vector<std::string> trusted_origins;
				// writes a Start menu shortcut; without toasts a notification is a tray balloon
				bool toasts = true;
				std::string aumid; // empty: "Yurba." + id
				bool crash_reports = true;
				std::wstring crash_dir; // empty: %LOCALAPPDATA%\<id>\Crashes
		};

		class app
		{
			public:
				explicit app(const app_options& options = app_options());
				~app();
				app(const app&) = delete;
				app& operator=(const app&) = delete;

				static app* current();

				// false: the engine couldn't start, or another copy runs (single_instance)
				bool ok() const;
				bool primary() const;
				const app_options& options() const;
				// UTF-8, without the exe and the options the app itself takes
				const std::vector<std::string>& args() const;
				std::wstring data_dir() const;
				std::wstring crash_dir() const;
				// a report of a crash since the last start, given once; empty otherwise
				std::wstring previous_crash_report() const;

				window& open(const window_options& options = window_options());
				window* find(int id) const;
				std::vector<window*> windows() const;

				// yurba.native.<name>(...args); fn takes (args), (args, context&) or nothing; throwing rejects
				template<class F>
				void expose(const std::string& name, F&& fn)
				{
					add_handler(name, wrap(std::forward<F>(fn)));
				}

				// "fs.*" removes a whole module
				void unexpose(const std::string& name);

				void emit(const std::string& type, const json& data = json());
				// runs fn on the app's thread after the current handler or event
				void post(std::function<void()> fn);

				// [{key: "Ctrl+S", id}]; pages get "app:accelerator" with {id}
				void set_accelerators(const json& list);
				void clear_accelerators();

				// returns the code of quit(); 0 at once when !primary()
				int run();
				void quit(int code = 0);

				std::function<void(const std::vector<std::string>& args, const std::string& cwd)> on_second_instance;

				struct impl;

				impl* internal() const { return m.get(); }

			private:
				void add_handler(const std::string& name, handler h);

				template<class F>
				static handler wrap(F&& fn)
				{
					using fn_t = std::decay_t<F>;
					if constexpr(std::is_invocable_v<fn_t&, const json&, context&>)
					{
						return [f = std::forward<F>(fn)](const json& a, context& c) mutable -> json
						{
							if constexpr(std::is_void_v<std::invoke_result_t<fn_t&, const json&, context&>>)
							{
								f(a, c);
								c.no_result();
								return json();
							}
							else
							{
								return json(f(a, c));
							}
						};
					}
					else if constexpr(std::is_invocable_v<fn_t&, const json&>)
					{
						return [f = std::forward<F>(fn)](const json& a, context& c) mutable -> json
						{
							if constexpr(std::is_void_v<std::invoke_result_t<fn_t&, const json&>>)
							{
								f(a);
								c.no_result();
								return json();
							}
							else
							{
								return json(f(a));
							}
						};
					}
					else
					{
						static_assert(std::is_invocable_v<fn_t&>, "a handler takes (const json&), (const json&, context&) or nothing");
						return [f = std::forward<F>(fn)](const json&, context& c) mutable -> json
						{
							if constexpr(std::is_void_v<std::invoke_result_t<fn_t&>>)
							{
								f();
								c.no_result();
								return json();
							}
							else
							{
								return json(f());
							}
						};
					}
				}

				std::unique_ptr<impl> m;
		};
	} // namespace native
} // namespace yurba
