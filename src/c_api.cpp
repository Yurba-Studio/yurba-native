#include <yurba/native/c.h>
#include <yurba/html/js/engine.h>
#include "native_impl.h"
#include <exception>
#include <set>

using namespace yurba::native;

struct yn_app
{
		// not a unique_ptr: callbacks use it while ~app runs
		app* a = nullptr;
		std::string data_dir;
		std::string crash_dir;
		std::string previous_crash_report;
		std::string args;
		std::string text; // what yn_window_url and yn_window_title returned last
		yn_message_handler on_message = nullptr;
		void* on_message_user = nullptr;
		std::set<int> own_messages; // windows with a yn_window_on_message handler
		uint64_t next_request = 1;
		std::map<uint64_t, std::function<void(std::vector<std::string>)>> requests; // file inputs waiting for an answer
};

// freed by yn_call_resolve or yn_call_reject
struct yn_call
{
		reply r;
		int window_id = 0;
		std::string page_url;
};

namespace
{
	// A C++ exception may not leave the DLL: it ends the process here, with a crash report. The exceptions of other
	// languages' callbacks are not C++ ones and still pass through.
	template<class F>
	auto guarded(F&& fn)
	{
		try
		{
			return fn();
		}
		catch(...)
		{
			std::terminate();
		}
	}

	window* find_window(yn_app* app, int id)
	{
		return app ? app->a->find(id) : nullptr;
	}

	template<class F>
	void with_window(yn_app* app, int id, F&& fn)
	{
		guarded(
			[&]
			{
				if(window* w = find_window(app, id)) fn(*w);
			});
	}

	// 0 without the window
	template<class F>
	int ask_window(yn_app* app, int id, F&& fn)
	{
		return guarded(
			[&]
			{
				window* w = find_window(app, id);
				return w ? (int) fn(*w) : 0;
			});
	}

	json parse(const char* text)
	{
		return text ? json::parse(text) : json();
	}

	std::vector<std::string> strings(const json& j)
	{
		std::vector<std::string> out;
		for(const auto& x : j.items())
			out.push_back(x.str());

		return out;
	}

	// the C++ field name, or the same in camelCase
	const json& option(const json& o, const char* name, const char* camel)
	{
		return o.contains(name) ? o[name] : o[camel];
	}

	void hook_messages(yn_app* app, window& w)
	{
		w.on_message = [app](window& from, const std::string& type, const json& data)
		{
			if(app->on_message) app->on_message(from.id(), type.c_str(), data.dump().c_str(), app->on_message_user);
		};
	}
} // namespace

extern "C"
{
	YN_API int yn_api_version(void)
	{
		return YN_API_VERSION;
	}

	YN_API yn_app* yn_app_create(const char* options_json)
	{
		return guarded(
			[&]() -> yn_app*
			{
				const json o = json::parse(options_json ? options_json : "{}");

				app_options opt;

				opt.name = o["name"].str(opt.name);
				opt.id = o["id"].str();
				opt.single_instance = o["single_instance"].boolean(o["singleInstance"].boolean(false));
				opt.quit_on_last_window_closed = o["quit_on_last_window_closed"].boolean(o["quitOnLastWindowClosed"].boolean(true));
				opt.jit = o["jit"].boolean(true);
				opt.network = o["network"].boolean(true);
				opt.builtins = o["builtins"].boolean(true);
				opt.ui_dir = util::widen(o["ui_dir"].str(o["uiDir"].str()));
				opt.dev = o["dev"].boolean(false);
				opt.trusted_origins = strings(o["trusted_origins"].is_array() ? o["trusted_origins"] : o["trustedOrigins"]);
				opt.devtools = o["devtools"].boolean(true);
				opt.toasts = o["toasts"].boolean(true);
				opt.aumid = o["aumid"].str();
				opt.crash_reports = option(o, "crash_reports", "crashReports").boolean(true);
				opt.crash_dir = util::widen(option(o, "crash_dir", "crashDir").str());
				// a program written before there were controls draws its own
				opt.window_controls = option(o, "window_controls", "windowControls").boolean(false);

				auto a = std::make_unique<app>(opt);
				if(!a->ok() && a->primary()) return nullptr;

				auto* y = new yn_app;
				y->a = a.release();
				y->data_dir = util::narrow(y->a->data_dir());
				y->crash_dir = util::narrow(y->a->crash_dir());
				y->previous_crash_report = util::narrow(y->a->previous_crash_report());
				y->args = json(y->a->args()).dump();
				return y;
			});
	}

	YN_API void yn_app_destroy(yn_app* app)
	{
		if(!app) return;

		guarded(
			[&]
			{
				app->requests.clear();
				delete app->a;
				delete app;
			});
	}

	YN_API int yn_app_primary(yn_app* app)
	{
		return app && app->a->primary() ? 1 : 0;
	}

	YN_API int yn_app_run(yn_app* app)
	{
		return guarded([&] { return app ? app->a->run() : 0; });
	}

	YN_API void yn_app_quit(yn_app* app, int code)
	{
		if(app) app->a->quit(code);
	}

	YN_API void yn_app_post(yn_app* app, yn_task task, void* user)
	{
		if(!app || !task) return;

		guarded([&] { app->a->post([task, user] { task(user); }); });
	}

	YN_API void yn_app_emit(yn_app* app, const char* type, const char* data_json)
	{
		if(!app || !type) return;

		guarded([&] { app->a->emit(type, parse(data_json)); });
	}

	YN_API const char* yn_app_data_dir(yn_app* app)
	{
		return app ? app->data_dir.c_str() : "";
	}

	YN_API const char* yn_app_crash_dir(yn_app* app)
	{
		return app ? app->crash_dir.c_str() : "";
	}

	YN_API const char* yn_app_previous_crash_report(yn_app* app)
	{
		return app ? app->previous_crash_report.c_str() : "";
	}

	YN_API const char* yn_app_args(yn_app* app)
	{
		return app ? app->args.c_str() : "[]";
	}

	YN_API int yn_app_windows(yn_app* app, int* ids, int capacity)
	{
		if(!app) return 0;

		return guarded(
			[&]
			{
				const std::vector<window*> open = app->a->windows();
				for(int i = 0; i < (int) open.size() && i < capacity; i++)
					ids[i] = open[i]->id();

				return (int) open.size();
			});
	}

	YN_API void yn_app_set_accelerators(yn_app* app, const char* list_json)
	{
		if(!app) return;

		guarded([&] { app->a->set_accelerators(parse(list_json)); });
	}

	YN_API void yn_on_second_instance(yn_app* app, yn_second_instance_handler handler, void* user)
	{
		if(!app) return;

		guarded(
			[&]
			{
				if(!handler)
				{
					app->a->on_second_instance = nullptr;
					return;
				}

				app->a->on_second_instance = [handler, user](const std::vector<std::string>& args, const std::string& cwd)
				{
					handler(json(args).dump().c_str(), cwd.c_str(), user);
				};
			});
	}

	YN_API int yn_window_open(yn_app* app, const char* options_json)
	{
		if(!app || !app->a->ok()) return 0;

		return guarded(
			[&]
			{
				window& w = app->a->open(
					window_options_from(json::parse(options_json ? options_json : "{}"), app->a->internal()->window_defaults()));
				hook_messages(app, w);

				return w.hwnd() ? w.id() : 0;
			});
	}

	YN_API void yn_window_close(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.close(); });
	}

	YN_API void yn_window_send(yn_app* app, int window_id, const char* type, const char* data_json)
	{
		if(!type) return;

		with_window(app, window_id, [&](window& w) { w.send(type, parse(data_json)); });
	}

	YN_API void yn_window_eval(yn_app* app, int window_id, const char* script)
	{
		if(!script) return;

		with_window(app, window_id, [&](window& w) { w.eval(script); });
	}

	YN_API void yn_window_load(yn_app* app, int window_id, const char* url)
	{
		if(!url) return;

		with_window(app, window_id, [&](window& w) { w.load(url); });
	}

	YN_API void* yn_window_hwnd(yn_app* app, int window_id)
	{
		window* w = find_window(app, window_id);
		return w ? w->hwnd() : nullptr;
	}

	YN_API void yn_on_message(yn_app* app, yn_message_handler handler, void* user)
	{
		if(!app) return;

		app->on_message = handler;
		app->on_message_user = user;

		guarded(
			[&]
			{
				for(window* w : app->a->windows())
				{
					if(!app->own_messages.contains(w->id())) hook_messages(app, *w);
				}
			});
	}

	YN_API void yn_window_reload(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.reload(); });
	}

	YN_API const char* yn_window_url(yn_app* app, int window_id)
	{
		if(!app) return "";

		app->text.clear();
		with_window(app, window_id, [&](window& w) { app->text = w.url(); });
		return app->text.c_str();
	}

	YN_API const char* yn_window_title(yn_app* app, int window_id)
	{
		if(!app) return "";

		app->text.clear();
		with_window(app, window_id, [&](window& w) { app->text = w.title(); });
		return app->text.c_str();
	}

	YN_API void yn_window_set_title(yn_app* app, int window_id, const char* title)
	{
		with_window(app, window_id, [&](window& w) { w.set_title(title ? title : ""); });
	}

	YN_API void yn_window_show(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.show(); });
	}

	YN_API void yn_window_hide(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.hide(); });
	}

	YN_API int yn_window_visible(yn_app* app, int window_id)
	{
		return ask_window(app, window_id, [](window& w) { return w.visible(); });
	}

	YN_API void yn_window_focus(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.focus(); });
	}

	YN_API void yn_window_minimize(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.minimize(); });
	}

	YN_API void yn_window_maximize(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.maximize(); });
	}

	YN_API void yn_window_restore(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.restore(); });
	}

	YN_API int yn_window_maximized(yn_app* app, int window_id)
	{
		return ask_window(app, window_id, [](window& w) { return w.maximized(); });
	}

	YN_API int yn_window_minimized(yn_app* app, int window_id)
	{
		return ask_window(app, window_id, [](window& w) { return w.minimized(); });
	}

	YN_API void yn_window_set_fullscreen(yn_app* app, int window_id, int on)
	{
		with_window(app, window_id, [&](window& w) { w.set_fullscreen(on != 0); });
	}

	YN_API int yn_window_fullscreen(yn_app* app, int window_id)
	{
		return ask_window(app, window_id, [](window& w) { return w.fullscreen(); });
	}

	YN_API void yn_window_set_always_on_top(yn_app* app, int window_id, int on)
	{
		with_window(app, window_id, [&](window& w) { w.set_always_on_top(on != 0); });
	}

	YN_API void yn_window_set_size(yn_app* app, int window_id, int width, int height)
	{
		with_window(app, window_id, [&](window& w) { w.set_size(width, height); });
	}

	YN_API void yn_window_set_controls(yn_app* app, int window_id, const char* controls_json)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						window_controls c = w.internal()->opt.controls;
						controls_from(parse(controls_json), c);
						w.set_controls(c);
					});
	}

	YN_API void yn_window_center(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.center(); });
	}

	YN_API void yn_window_set_menu(yn_app* app, int window_id, const char* items_json)
	{
		with_window(app, window_id, [&](window& w) { w.set_menu(parse(items_json)); });
	}

	YN_API int yn_window_print(yn_app* app, int window_id, const char* options_json)
	{
		return ask_window(app, window_id, [&](window& w) { return w.print(print_options_from(parse(options_json))); });
	}

	YN_API int yn_window_print_dialog(yn_app* app, int window_id, const char* options_json)
	{
		return ask_window(app, window_id, [&](window& w) { return w.print_dialog(print_options_from(parse(options_json))); });
	}

	YN_API int yn_window_print_to_pdf(yn_app* app, int window_id, const char* path, const char* options_json)
	{
		if(!path) return 0;

		return ask_window(app, window_id,
		                  [&](window& w) { return w.print_to_pdf(util::widen(path), print_options_from(parse(options_json))); });
	}

	YN_API int yn_window_print_page_count(yn_app* app, int window_id, const char* options_json)
	{
		return ask_window(app, window_id, [&](window& w) { return w.print_page_count(print_options_from(parse(options_json))); });
	}

	YN_API int yn_window_open_devtools(yn_app* app, int window_id, int show)
	{
		return ask_window(app, window_id,
		                  [&](window& w)
		                  {
							  window* tools = w.open_devtools(show != 0);
							  return tools ? tools->id() : 0;
						  });
	}

	YN_API void yn_window_close_devtools(yn_app* app, int window_id)
	{
		with_window(app, window_id, [](window& w) { w.close_devtools(); });
	}

	YN_API int yn_window_devtools_open(yn_app* app, int window_id)
	{
		return ask_window(app, window_id, [](window& w) { return w.devtools_open(); });
	}

	YN_API void yn_window_on_close(yn_app* app, int window_id, yn_window_close_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						w.on_close = nullptr;
						if(handler)
							w.on_close = [handler, user](window& from)
							{
								return handler(from.id(), user) != 0;
							};
					});
	}

	YN_API void yn_window_on_closed(yn_app* app, int window_id, yn_window_closed_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						w.on_closed = nullptr;
						if(handler)
							w.on_closed = [handler, user](window& from)
							{
								handler(from.id(), user);
							};
					});
	}

	YN_API void yn_window_on_message(yn_app* app, int window_id, yn_message_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						if(!handler)
						{
							app->own_messages.erase(window_id);
							hook_messages(app, w);
							return;
						}

						app->own_messages.insert(window_id);
						w.on_message = [handler, user](window& from, const std::string& type, const json& data)
						{
							handler(from.id(), type.c_str(), data.dump().c_str(), user);
						};
					});
	}

	YN_API void yn_window_on_console(yn_app* app, int window_id, yn_window_console_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						w.on_console = nullptr;
						if(!handler) return;

						w.on_console = [handler, user](window& from, int level, const std::string& text)
						{
							handler(from.id(), level, text.c_str(), user);
						};
					});
	}

	YN_API void yn_window_on_navigate(yn_app* app, int window_id, yn_window_navigate_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						w.on_navigate = nullptr;
						if(!handler) return;

						w.on_navigate = [handler, user](window& from, const std::string& url)
						{
							const int answer = handler(from.id(), url.c_str(), user);
							if(answer != YN_NAVIGATE_DEFAULT) return answer != 0;

							open_in_default_program(url);
							return false;
						};
					});
	}

	YN_API void yn_window_on_choose_files(yn_app* app, int window_id, yn_window_choose_files_handler handler, void* user)
	{
		with_window(app, window_id,
		            [&](window& w)
		            {
						w.on_choose_files = nullptr;
						if(!handler) return;

						w.on_choose_files = [app, handler, user](window& from, const embed::file_request& r,
			                                                     std::function<void(std::vector<std::string>)> done)
						{
							const uint64_t id = app->next_request++;
							app->requests.emplace(id, std::move(done));

							const json request = json::object(
								{{"multiple", r.multiple}, {"directory", r.directory}, {"accept", r.accept}, {"patterns", r.patterns}});
							if(handler(from.id(), id, request.dump().c_str(), user)) return true;

							// no dialog after an answer
							return app->requests.erase(id) == 0;
						};
					});
	}

	YN_API void yn_choose_files_answer(yn_app* app, uint64_t request, const char* paths_json)
	{
		if(!app) return;

		guarded(
			[&]
			{
				auto entry = app->requests.extract(request);
				if(!entry.empty()) entry.mapped()(strings(parse(paths_json)));
			});
	}

	YN_API void yn_expose(yn_app* app, const char* name, yn_handler handler, void* user)
	{
		if(!app || !name) return;

		guarded(
			[&]
			{
				if(!handler)
				{
					app->a->unexpose(name);
					return;
				}

				app->a->expose(name,
			                   [handler, user](const json& args, context& ctx)
			                   {
								   auto* c = new yn_call;
								   c->r = ctx.defer();
								   c->window_id = ctx.win.id();
								   c->page_url = ctx.page_url;

								   handler(c, args.dump().c_str(), user);
							   });
			});
	}

	YN_API int yn_call_window(yn_call* call)
	{
		return call ? call->window_id : 0;
	}

	YN_API const char* yn_call_page_url(yn_call* call)
	{
		return call ? call->page_url.c_str() : "";
	}

	YN_API void yn_call_resolve(yn_call* call, const char* result_json)
	{
		if(!call) return;

		guarded(
			[&]
			{
				if(result_json)
					call->r.resolve(json::parse(result_json));
				else
					call->r.resolve();

				delete call;
			});
	}

	YN_API void yn_call_reject(yn_call* call, const char* message)
	{
		if(!call) return;

		guarded(
			[&]
			{
				call->r.reject(message ? message : "error");
				delete call;
			});
	}
}

#if defined(YURBA_NATIVE_BUILD_DLL)
// for yurba-snapshot, which makes the file next to this DLL (YurbaHTML-JS/cmake/YurbaSnapshot.cmake)
extern "C" __declspec(dllexport) int yurba_write_snapshot(const wchar_t* file)
{
	return file && yurba::html::js::write_snapshot(file) ? 1 : 0;
}
#endif
