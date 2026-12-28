#pragma once

// Everything runs on the thread that created the app, except reply and app::post, which work from any thread.

#include <yurba/embed/embed.h>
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
		using reply = yurba::embed::reply;
		using print_options = yurba::embed::print_options;
		using file_request = yurba::embed::file_request;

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
					add_handler(name, detail::wrap_handler<context>(std::forward<F>(fn)));
				}

				// "fs.*" removes a whole module
				void unexpose(const std::string& name);

				// from any thread
				void emit(const std::string& type, const json& data = json());
				// runs fn on the app's thread after the current handler or event; from any thread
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

				std::unique_ptr<impl> m;
		};
	} // namespace native
} // namespace yurba
