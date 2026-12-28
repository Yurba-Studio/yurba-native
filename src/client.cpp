// The DLL is loaded by hand, so a program has no import of it and may keep it anywhere.

#include <yurba/native/client.h>
#include <yurba/native/c.h>
#include <yurba/html/codec.h>

#include <windows.h>

#include <atomic>
#include <deque>
#include <exception>
#include <map>
#include <mutex>

namespace yurba
{
	namespace native
	{
		namespace
		{
			// does nothing and returns 0 while no engine is loaded
			template<class F>
			struct dll_function;

			template<class R, class... A>
			struct dll_function<R(A...)>
			{
					R (*fn)(A...) = nullptr;

					R operator()(A... args) const { return fn ? fn(args...) : R(); }
			};

			// the DLL's functions; a member's name is its symbol without "yn_"
			struct engine
			{
					dll_function<decltype(yn_api_version)> api_version;
					dll_function<decltype(yn_app_create)> app_create;
					dll_function<decltype(yn_app_destroy)> app_destroy;
					dll_function<decltype(yn_app_primary)> app_primary;
					dll_function<decltype(yn_app_run)> app_run;
					dll_function<decltype(yn_app_quit)> app_quit;
					dll_function<decltype(yn_app_post)> app_post;
					dll_function<decltype(yn_app_emit)> app_emit;
					dll_function<decltype(yn_app_data_dir)> app_data_dir;
					dll_function<decltype(yn_app_crash_dir)> app_crash_dir;
					dll_function<decltype(yn_app_previous_crash_report)> app_previous_crash_report;
					dll_function<decltype(yn_app_args)> app_args;
					dll_function<decltype(yn_app_windows)> app_windows;
					dll_function<decltype(yn_app_set_accelerators)> app_set_accelerators;
					dll_function<decltype(yn_on_second_instance)> on_second_instance;
					dll_function<decltype(yn_window_open)> window_open;
					dll_function<decltype(yn_window_close)> window_close;
					dll_function<decltype(yn_window_send)> window_send;
					dll_function<decltype(yn_window_eval)> window_eval;
					dll_function<decltype(yn_window_load)> window_load;
					dll_function<decltype(yn_window_hwnd)> window_hwnd;
					dll_function<decltype(yn_window_reload)> window_reload;
					dll_function<decltype(yn_window_url)> window_url;
					dll_function<decltype(yn_window_title)> window_title;
					dll_function<decltype(yn_window_set_title)> window_set_title;
					dll_function<decltype(yn_window_show)> window_show;
					dll_function<decltype(yn_window_hide)> window_hide;
					dll_function<decltype(yn_window_visible)> window_visible;
					dll_function<decltype(yn_window_focus)> window_focus;
					dll_function<decltype(yn_window_minimize)> window_minimize;
					dll_function<decltype(yn_window_maximize)> window_maximize;
					dll_function<decltype(yn_window_restore)> window_restore;
					dll_function<decltype(yn_window_maximized)> window_maximized;
					dll_function<decltype(yn_window_minimized)> window_minimized;
					dll_function<decltype(yn_window_set_fullscreen)> window_set_fullscreen;
					dll_function<decltype(yn_window_fullscreen)> window_fullscreen;
					dll_function<decltype(yn_window_set_always_on_top)> window_set_always_on_top;
					dll_function<decltype(yn_window_set_size)> window_set_size;
					dll_function<decltype(yn_window_set_controls)> window_set_controls;
					dll_function<decltype(yn_window_center)> window_center;
					dll_function<decltype(yn_window_set_menu)> window_set_menu;
					dll_function<decltype(yn_window_print)> window_print;
					dll_function<decltype(yn_window_print_dialog)> window_print_dialog;
					dll_function<decltype(yn_window_print_to_pdf)> window_print_to_pdf;
					dll_function<decltype(yn_window_print_page_count)> window_print_page_count;
					dll_function<decltype(yn_window_open_devtools)> window_open_devtools;
					dll_function<decltype(yn_window_close_devtools)> window_close_devtools;
					dll_function<decltype(yn_window_devtools_open)> window_devtools_open;
					dll_function<decltype(yn_window_on_close)> window_on_close;
					dll_function<decltype(yn_window_on_closed)> window_on_closed;
					dll_function<decltype(yn_window_on_message)> window_on_message;
					dll_function<decltype(yn_window_on_console)> window_on_console;
					dll_function<decltype(yn_window_on_navigate)> window_on_navigate;
					dll_function<decltype(yn_window_on_choose_files)> window_on_choose_files;
					dll_function<decltype(yn_choose_files_answer)> choose_files_answer;
					dll_function<decltype(yn_expose)> expose;
					dll_function<decltype(yn_call_window)> call_window;
					dll_function<decltype(yn_call_page_url)> call_page_url;
					dll_function<decltype(yn_call_resolve)> call_resolve;
					dll_function<decltype(yn_call_reject)> call_reject;
			};

			engine g;
			HMODULE g_module = nullptr;
			app* g_app = nullptr;

			std::string narrow(const std::wstring& text)
			{
				return html::codec::wide_to_utf8(text);
			}

			std::string text_of(const char* text)
			{
				return text ? text : "";
			}

			std::wstring wide_text_of(const char* text)
			{
				return html::codec::utf8_to_wide(text_of(text));
			}

			std::vector<std::string> strings_of(const char* list_json)
			{
				const json list = json::parse(text_of(list_json));

				std::vector<std::string> out;
				for(const json& item : list.items())
					out.push_back(item.str());

				return out;
			}

			json options_json(const app_options& o)
			{
				return json::object({
					{"name", o.name},
					{"id", o.id},
					{"single_instance", o.single_instance},
					{"quit_on_last_window_closed", o.quit_on_last_window_closed},
					{"jit", o.jit},
					{"network", o.network},
					{"builtins", o.builtins},
					{"window_controls", o.window_controls},
					{"ui_dir", narrow(o.ui_dir)},
					{"dev", o.dev},
					{"devtools", o.devtools},
					{"trusted_origins", json(o.trusted_origins)},
					{"toasts", o.toasts},
					{"aumid", o.aumid},
					{"crash_reports", o.crash_reports},
					{"crash_dir", narrow(o.crash_dir)},
				});
			}

			json options_json(const window_controls& c)
			{
				return json::object({{"visible", c.visible}, {"height", c.height}, {"color", c.color}, {"symbolColor", c.symbol_color}});
			}

			json options_json(const window_options& o)
			{
				const char* background = o.background == backdrop::mica          ? "mica"
				                         : o.background == backdrop::acrylic     ? "acrylic"
				                         : o.background == backdrop::transparent ? "transparent"
				                                                                 : "none";
				const char* title_theme = o.title_theme == theme::light ? "light" : o.title_theme == theme::dark ? "dark" : "system";

				return json::object({
					{"title", o.title},
					{"url", o.url},
					{"width", o.width},
					{"height", o.height},
					{"minWidth", o.min_width},
					{"minHeight", o.min_height},
					{"x", o.x},
					{"y", o.y},
					{"resizable", o.resizable},
					{"frame", o.frame},
					{"controls", options_json(o.controls)},
					{"backdrop", background},
					{"theme", title_theme},
					{"show", o.show},
					{"maximized", o.maximized},
					{"alwaysOnTop", o.always_on_top},
					{"taskbar", o.taskbar},
				});
			}

			json options_json(const print_options& o)
			{
				json pages = json::array();
				for(const auto& [first, last] : o.pages)
					pages.push_back(json::array({first, last}));

				return json::object({
					{"paper", json::array({o.paper_w, o.paper_h})},
					{"margins", json::array({o.margin_left, o.margin_top, o.margin_right, o.margin_bottom})},
					{"zoom", o.zoom},
					{"backgrounds", o.backgrounds},
					{"headers", o.headers},
					{"color", o.color},
					{"pages", pages},
					{"title", o.title},
					{"printer", narrow(o.printer)},
				});
			}
		} // namespace

		bool load_engine(const std::wstring& dll_path)
		{
			if(g_module) return true;

			HMODULE module = LoadLibraryExW(dll_path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if(!module) return false;

			engine e;
			bool ok = true;
#define YN_BIND(name)                                                                                                                      \
	e.name.fn = reinterpret_cast<decltype(e.name.fn)>(GetProcAddress(module, "yn_" #name));                                                \
	if(!e.name.fn) ok = false;

			YN_BIND(api_version)
			YN_BIND(app_create)
			YN_BIND(app_destroy)
			YN_BIND(app_primary)
			YN_BIND(app_run)
			YN_BIND(app_quit)
			YN_BIND(app_post)
			YN_BIND(app_emit)
			YN_BIND(app_data_dir)
			YN_BIND(app_crash_dir)
			YN_BIND(app_previous_crash_report)
			YN_BIND(app_args)
			YN_BIND(app_windows)
			YN_BIND(app_set_accelerators)
			YN_BIND(on_second_instance)
			YN_BIND(window_open)
			YN_BIND(window_close)
			YN_BIND(window_send)
			YN_BIND(window_eval)
			YN_BIND(window_load)
			YN_BIND(window_hwnd)
			YN_BIND(window_reload)
			YN_BIND(window_url)
			YN_BIND(window_title)
			YN_BIND(window_set_title)
			YN_BIND(window_show)
			YN_BIND(window_hide)
			YN_BIND(window_visible)
			YN_BIND(window_focus)
			YN_BIND(window_minimize)
			YN_BIND(window_maximize)
			YN_BIND(window_restore)
			YN_BIND(window_maximized)
			YN_BIND(window_minimized)
			YN_BIND(window_set_fullscreen)
			YN_BIND(window_fullscreen)
			YN_BIND(window_set_always_on_top)
			YN_BIND(window_set_size)
			YN_BIND(window_set_controls)
			YN_BIND(window_center)
			YN_BIND(window_set_menu)
			YN_BIND(window_print)
			YN_BIND(window_print_dialog)
			YN_BIND(window_print_to_pdf)
			YN_BIND(window_print_page_count)
			YN_BIND(window_open_devtools)
			YN_BIND(window_close_devtools)
			YN_BIND(window_devtools_open)
			YN_BIND(window_on_close)
			YN_BIND(window_on_closed)
			YN_BIND(window_on_message)
			YN_BIND(window_on_console)
			YN_BIND(window_on_navigate)
			YN_BIND(window_on_choose_files)
			YN_BIND(choose_files_answer)
			YN_BIND(expose)
			YN_BIND(call_window)
			YN_BIND(call_page_url)
			YN_BIND(call_resolve)
			YN_BIND(call_reject)

#undef YN_BIND

			if(!ok || e.api_version() != YN_API_VERSION)
			{
				FreeLibrary(module);
				return false;
			}

			g = e;
			g_module = module;
			return true;
		}

		bool engine_loaded()
		{
			return g_module != nullptr;
		}

		// Owns the DLL's call object, which an answer frees; the DLL drops answers that come after the app is gone.
		struct reply::state
		{
				yn_call* call;
				std::atomic<bool> done{false};

				explicit state(yn_call* c) : call(c) {}

				~state()
				{
					if(!done.exchange(true)) g.call_reject(call, "The native function ended without an answer");
				}
		};

		void reply::resolve() const
		{
			if(m && !m->done.exchange(true)) g.call_resolve(m->call, nullptr);
		}

		void reply::resolve(json value) const
		{
			if(settled()) return;

			const std::string text = value.dump();
			if(!m->done.exchange(true)) g.call_resolve(m->call, text.c_str());
		}

		void reply::reject(const std::string& message) const
		{
			if(m && !m->done.exchange(true)) g.call_reject(m->call, message.c_str());
		}

		bool reply::settled() const
		{
			return !m || m->done.load();
		}

		struct window::impl
		{
				app::impl* a = nullptr;
				int id = 0;
				void* hwnd = nullptr;

				yn_app* handle() const;
		};

		// The user pointer of every callback is this object or an exposed function it owns; both outlive the DLL's app.
		struct app::impl
		{
				struct exposed : std::enable_shared_from_this<exposed>
				{
						impl* a = nullptr;
						handler h;
				};

				app* self = nullptr;
				yn_app* handle = nullptr;
				// null once the app is gone: a file input's answer may come later
				std::shared_ptr<yn_app*> live = std::make_shared<yn_app*>(nullptr);
				app_options opt;
				std::vector<std::string> args;
				std::map<int, std::unique_ptr<window>> windows;
				int next_failed_id = -1;
				std::map<std::string, std::shared_ptr<exposed>> handlers;
				std::exception_ptr failure; // what a callback threw first, for run()

				std::mutex post_lock;
				std::deque<std::function<void()>> posted; // one yn_app_post for each

				// no exception goes into the DLL
				template<class F>
				void contain(F&& fn) noexcept
				{
					try
					{
						fn();
					}
					catch(...)
					{
						if(!failure) failure = std::current_exception();
						g.app_quit(handle, 1);
					}
				}

				window* known(int id) const
				{
					auto it = windows.find(id);
					return it == windows.end() ? nullptr : it->second.get();
				}

				// the object of a window, made on first use for the ones pages open
				window& attach(int id)
				{
					if(window* w = known(id)) return *w;

					auto i = std::make_unique<window::impl>();
					i->a = this;
					i->id = id;
					i->hwnd = g.window_hwnd(handle, id);

					window& w = *windows.emplace(id, std::make_unique<window>(std::move(i))).first->second;

					g.window_on_close(handle, id, &impl::on_close, this);
					g.window_on_closed(handle, id, &impl::on_closed, this);
					g.window_on_message(handle, id, &impl::on_message, this);
					g.window_on_console(handle, id, &impl::on_console, this);
					g.window_on_navigate(handle, id, &impl::on_navigate, this);
					g.window_on_choose_files(handle, id, &impl::on_choose_files, this);

					return w;
				}

				void closed(int id)
				{
					auto entry = windows.extract(id);
					if(entry.empty()) return;

					window& w = *entry.mapped();
					if(w.on_closed) w.on_closed(w);
				}

				static void on_task(void* user)
				{
					impl* m = static_cast<impl*>(user);
					m->contain(
						[m]
						{
							std::function<void()> fn;
							{
								std::lock_guard<std::mutex> guard(m->post_lock);
								if(m->posted.empty()) return;

								fn = std::move(m->posted.front());
								m->posted.pop_front();
							}

							if(fn) fn();
						});
				}

				static void on_call(yn_call* call, const char* args_json, void* user) noexcept
				{
					// the handler may unexpose itself
					const std::shared_ptr<exposed> fn = static_cast<exposed*>(user)->shared_from_this();
					const std::string page_url = text_of(g.call_page_url(call));
					const int window_id = g.call_window(call);
					const reply answer(std::make_shared<reply::state>(call));

					try
					{
						context ctx(fn->a->attach(window_id), page_url, answer);
						json result = fn->h(json::parse(text_of(args_json)), ctx);

						if(ctx.deferred()) return;

						if(ctx.has_result())
							answer.resolve(std::move(result));
						else
							answer.resolve();
					}
					catch(const std::exception& e)
					{
						answer.reject(e.what());
					}
					catch(...)
					{
						answer.reject("native error");
					}
				}

				static void on_second_instance(const char* args_json, const char* cwd, void* user)
				{
					impl* m = static_cast<impl*>(user);
					m->contain(
						[&]
						{
							if(m->self->on_second_instance) m->self->on_second_instance(strings_of(args_json), text_of(cwd));
						});
				}

				static int on_close(int id, void* user)
				{
					impl* m = static_cast<impl*>(user);
					bool close = true;
					m->contain(
						[&]
						{
							window* w = m->known(id);
							if(!w || !w->on_close) return;

							close = false; // stays open if the callback throws
							close = w->on_close(*w);
						});
					return close ? 1 : 0;
				}

				static void on_closed(int id, void* user)
				{
					impl* m = static_cast<impl*>(user);
					m->contain([&] { m->closed(id); });
				}

				static void on_message(int id, const char* type, const char* data_json, void* user)
				{
					impl* m = static_cast<impl*>(user);
					m->contain(
						[&]
						{
							window* w = m->known(id);
							if(w && w->on_message) w->on_message(*w, text_of(type), json::parse(text_of(data_json)));
						});
				}

				static void on_console(int id, int level, const char* text, void* user)
				{
					impl* m = static_cast<impl*>(user);
					m->contain(
						[&]
						{
							window* w = m->known(id);
							if(w && w->on_console) w->on_console(*w, level, text_of(text));
						});
				}

				static int on_navigate(int id, const char* url, void* user)
				{
					impl* m = static_cast<impl*>(user);
					int answer = YN_NAVIGATE_DEFAULT;
					m->contain(
						[&]
						{
							window* w = m->known(id);
							if(!w || !w->on_navigate) return;

							answer = 0;
							answer = w->on_navigate(*w, text_of(url)) ? 1 : 0;
						});
					return answer;
				}

				static int on_choose_files(int id, uint64_t request, const char* request_json, void* user)
				{
					impl* m = static_cast<impl*>(user);
					bool taken = false;
					m->contain(
						[&]
						{
							window* w = m->known(id);
							if(!w || !w->on_choose_files) return;

							const json o = json::parse(text_of(request_json));

							file_request r;
							r.multiple = o["multiple"].boolean();
							r.directory = o["directory"].boolean();
							r.accept = o["accept"].str();
							r.patterns = o["patterns"].str();

							auto done = [live = m->live, request](std::vector<std::string> paths)
							{
								if(*live) g.choose_files_answer(*live, request, json(paths).dump().c_str());
							};
							taken = w->on_choose_files(*w, r, done);
						});
					return taken ? 1 : 0;
				}
		};

		yn_app* window::impl::handle() const
		{
			return a->handle;
		}

		window::window(std::unique_ptr<impl> i) : m(std::move(i))
		{
		}

		window::~window() = default;

		int window::id() const
		{
			return m->id;
		}

		void* window::hwnd() const
		{
			return m->hwnd;
		}

		void window::load(const std::string& url)
		{
			g.window_load(m->handle(), m->id, url.c_str());
		}

		void window::reload()
		{
			g.window_reload(m->handle(), m->id);
		}

		std::string window::url() const
		{
			return text_of(g.window_url(m->handle(), m->id));
		}

		void window::send(const std::string& type, const json& data)
		{
			g.window_send(m->handle(), m->id, type.c_str(), data.is_null() ? nullptr : data.dump().c_str());
		}

		void window::eval(const std::string& script)
		{
			g.window_eval(m->handle(), m->id, script.c_str());
		}

		void window::set_title(const std::string& title)
		{
			g.window_set_title(m->handle(), m->id, title.c_str());
		}

		std::string window::title() const
		{
			return text_of(g.window_title(m->handle(), m->id));
		}

		void window::show()
		{
			g.window_show(m->handle(), m->id);
		}

		void window::hide()
		{
			g.window_hide(m->handle(), m->id);
		}

		bool window::visible() const
		{
			return g.window_visible(m->handle(), m->id) != 0;
		}

		void window::focus()
		{
			g.window_focus(m->handle(), m->id);
		}

		void window::minimize()
		{
			g.window_minimize(m->handle(), m->id);
		}

		void window::maximize()
		{
			g.window_maximize(m->handle(), m->id);
		}

		void window::restore()
		{
			g.window_restore(m->handle(), m->id);
		}

		bool window::maximized() const
		{
			return g.window_maximized(m->handle(), m->id) != 0;
		}

		bool window::minimized() const
		{
			return g.window_minimized(m->handle(), m->id) != 0;
		}

		void window::set_fullscreen(bool on)
		{
			g.window_set_fullscreen(m->handle(), m->id, on ? 1 : 0);
		}

		bool window::fullscreen() const
		{
			return g.window_fullscreen(m->handle(), m->id) != 0;
		}

		void window::set_always_on_top(bool on)
		{
			g.window_set_always_on_top(m->handle(), m->id, on ? 1 : 0);
		}

		void window::set_size(int width, int height)
		{
			g.window_set_size(m->handle(), m->id, width, height);
		}

		void window::set_controls(const window_controls& c)
		{
			g.window_set_controls(m->handle(), m->id, options_json(c).dump().c_str());
		}

		void window::center()
		{
			g.window_center(m->handle(), m->id);
		}

		bool window::print(const print_options& o)
		{
			return g.window_print(m->handle(), m->id, options_json(o).dump().c_str()) != 0;
		}

		bool window::print_dialog(const print_options& o)
		{
			return g.window_print_dialog(m->handle(), m->id, options_json(o).dump().c_str()) != 0;
		}

		bool window::print_to_pdf(const std::wstring& path, const print_options& o)
		{
			return g.window_print_to_pdf(m->handle(), m->id, narrow(path).c_str(), options_json(o).dump().c_str()) != 0;
		}

		int window::print_page_count(const print_options& o)
		{
			return g.window_print_page_count(m->handle(), m->id, options_json(o).dump().c_str());
		}

		window* window::open_devtools(bool show)
		{
			const int tools = g.window_open_devtools(m->handle(), m->id, show ? 1 : 0);
			return tools ? &m->a->attach(tools) : nullptr;
		}

		void window::close_devtools()
		{
			g.window_close_devtools(m->handle(), m->id);
		}

		bool window::devtools_open() const
		{
			return g.window_devtools_open(m->handle(), m->id) != 0;
		}

		void window::set_menu(const json& items)
		{
			g.window_set_menu(m->handle(), m->id, items.dump().c_str());
		}

		void window::clear_menu()
		{
			g.window_set_menu(m->handle(), m->id, nullptr);
		}

		void window::close()
		{
			g.window_close(m->handle(), m->id);
		}

		app::app(const app_options& options) : m(new impl)
		{
			m->self = this;
			m->opt = options;
			if(m->opt.id.empty()) m->opt.id = m->opt.name;

			if(!g_app) g_app = this;

			m->handle = g.app_create(options_json(m->opt).dump().c_str());
			if(!m->handle) return;

			*m->live = m->handle;
			m->args = strings_of(g.app_args(m->handle));
			g.on_second_instance(m->handle, &impl::on_second_instance, m.get());
		}

		app::~app()
		{
			// calls on_closed of the windows still open
			g.app_destroy(m->handle);
			*m->live = nullptr;

			if(g_app == this) g_app = nullptr;
		}

		app* app::current()
		{
			return g_app;
		}

		bool app::ok() const
		{
			return g.app_primary(m->handle) != 0;
		}

		bool app::primary() const
		{
			// no app at all: the engine couldn't start
			return !m->handle || ok();
		}

		const app_options& app::options() const
		{
			return m->opt;
		}

		const std::vector<std::string>& app::args() const
		{
			return m->args;
		}

		std::wstring app::data_dir() const
		{
			return wide_text_of(g.app_data_dir(m->handle));
		}

		std::wstring app::crash_dir() const
		{
			return wide_text_of(g.app_crash_dir(m->handle));
		}

		std::wstring app::previous_crash_report() const
		{
			return wide_text_of(g.app_previous_crash_report(m->handle));
		}

		window& app::open(const window_options& options)
		{
			if(const int id = g.window_open(m->handle, options_json(options).dump().c_str())) return m->attach(id);

			// no window: its object does nothing, and the loop closes it as in yurba/native/native.h
			const int id = m->next_failed_id--;
			window& w = m->attach(id);

			post([a = m.get(), id] { a->closed(id); });
			return w;
		}

		window* app::find(int id) const
		{
			return g.window_hwnd(m->handle, id) ? &m->attach(id) : nullptr;
		}

		std::vector<window*> app::windows() const
		{
			std::vector<int> ids((size_t) g.app_windows(m->handle, nullptr, 0));
			g.app_windows(m->handle, ids.data(), (int) ids.size());

			std::vector<window*> out;
			for(int id : ids)
				out.push_back(&m->attach(id));

			return out;
		}

		void app::add_handler(const std::string& name, handler h)
		{
			auto fn = std::make_shared<impl::exposed>();
			fn->a = m.get();
			fn->h = std::move(h);

			// the DLL lets go of the old function before it is freed
			g.expose(m->handle, name.c_str(), &impl::on_call, fn.get());
			m->handlers[name] = std::move(fn);
		}

		void app::unexpose(const std::string& name)
		{
			g.expose(m->handle, name.c_str(), nullptr, nullptr);

			if(name.size() > 2 && name.ends_with(".*"))
			{
				const std::string prefix = name.substr(0, name.size() - 1);
				std::erase_if(m->handlers, [&](const auto& entry) { return entry.first.starts_with(prefix); });
				return;
			}

			m->handlers.erase(name);
		}

		void app::emit(const std::string& type, const json& data)
		{
			g.app_emit(m->handle, type.c_str(), data.is_null() ? nullptr : data.dump().c_str());
		}

		void app::post(std::function<void()> fn)
		{
			{
				std::lock_guard<std::mutex> guard(m->post_lock);
				m->posted.push_back(std::move(fn));
			}
			g.app_post(m->handle, &impl::on_task, m.get());
		}

		void app::set_accelerators(const json& list)
		{
			g.app_set_accelerators(m->handle, list.dump().c_str());
		}

		void app::clear_accelerators()
		{
			g.app_set_accelerators(m->handle, nullptr);
		}

		int app::run()
		{
			const int code = g.app_run(m->handle);

			if(m->failure) std::rethrow_exception(std::exchange(m->failure, nullptr));
			return code;
		}

		void app::quit(int code)
		{
			g.app_quit(m->handle, code);
		}
	} // namespace native
} // namespace yurba
