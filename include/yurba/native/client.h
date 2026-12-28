#pragma once

// The C++ interface of yurba/native/native.h on top of yurba-native.dll: a program links the small
// yurba-native-client library, and the engine lives in the DLL. Call load_engine() before the app is created; the rest
// is used as in native.h. A program includes one of the two headers: both declare yurba::native::app.
//
// Everything runs on the thread that created the app, except reply, app::post and app::emit, which work from any
// thread.
// An exception that leaves a callback or a posted function ends run(), which throws it again.

#include <yurba/native/types.h>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace yurba
{
	namespace native
	{
		class app;
		class window;

		// yurba-native.dll by its full path; false if it is missing, is of another architecture or version, or lacks a
		// function this library calls
		bool load_engine(const std::wstring& dll_path);
		bool engine_loaded();

		// once, from any thread; a reply dropped unanswered rejects the call
		class reply
		{
			public:
				reply() = default;
				void resolve() const; // undefined
				void resolve(json value) const;
				void reject(const std::string& message) const;
				bool settled() const;

				struct state;

				explicit reply(std::shared_ptr<state> s) : m(std::move(s)) {}

			private:
				std::shared_ptr<state> m;
		};

		class context
		{
			public:
				window& win;
				const std::string& page_url; // the calling page or frame

				// the handler's return value is ignored once deferred
				reply defer()
				{
					m_deferred = true;
					return m_reply;
				}

				bool deferred() const { return m_deferred; }

				// the page gets undefined
				void no_result() { m_no_result = true; }

				bool has_result() const { return !m_no_result; }

				context(window& w, const std::string& url, reply r) : win(w), page_url(url), m_reply(std::move(r)) {}

			private:
				reply m_reply;
				bool m_deferred = false;
				bool m_no_result = false;
		};

		using handler = std::function<json(const json& args, context& ctx)>;

		// the fields of yurba::embed::print_options
		struct print_options
		{
				// mm; 0: the printer's paper
				float paper_w = 0;
				float paper_h = 0;
				float margin_left = 10;
				float margin_top = 10;
				float margin_right = 10;
				float margin_bottom = 10;
				float zoom = 1; // 0.1 .. 2
				bool backgrounds = false;
				bool headers = false;
				bool color = true;
				// 1-based inclusive; empty: all
				std::vector<std::pair<int, int>> pages;
				std::string title;    // empty: the page's title
				std::wstring printer; // empty: the default printer
		};

		// the fields of yurba::embed::file_request
		struct file_request
		{
				bool multiple = false;
				bool directory = false; // webkitdirectory
				std::string accept;
				std::string patterns; // accept as a file dialog filter; empty: any file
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
				// for a frame = false window
				void set_controls(const window_controls& c);
				void center();
				// each blocks for as long as the printer driver takes
				bool print(const print_options& o = print_options());
				bool print_dialog(const print_options& o = print_options());
				bool print_to_pdf(const std::wstring& path, const print_options& o = print_options());
				int print_page_count(const print_options& o = print_options());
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
				std::function<bool(window&, const file_request& request, std::function<void(std::vector<std::string>)> done)>
					on_choose_files;

				struct impl;

				explicit window(std::unique_ptr<impl> i);

			private:
				std::unique_ptr<impl> m;
		};

		class app
		{
			public:
				explicit app(const app_options& options = app_options());
				~app();
				app(const app&) = delete;
				app& operator=(const app&) = delete;

				static app* current();

				// false: no engine is loaded, it couldn't start, or another copy runs (single_instance)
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
					add_handler(name, detail::wrap_handler<context>(std::forward<F>(fn)));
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

			private:
				void add_handler(const std::string& name, handler h);

				std::unique_ptr<impl> m;
		};
	} // namespace native
} // namespace yurba
