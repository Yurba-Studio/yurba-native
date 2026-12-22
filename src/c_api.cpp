#include <yurba/native/c.h>
#include <yurba/html/js/engine.h>
#include "native_impl.h"

using namespace yurba::native;

struct yn_app
{
		std::unique_ptr<app> a;
		std::string data_dir;
		yn_message_handler on_message = nullptr;
		void* on_message_user = nullptr;
};

// freed by yn_call_resolve or yn_call_reject
struct yn_call
{
		reply r;
		int window_id = 0;
};

namespace
{
	std::vector<std::string> strings(const json& j)
	{
		std::vector<std::string> out;
		for(const auto& x : j.items())
			out.push_back(x.str());

		return out;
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
		json o = json::parse(options_json ? options_json : "{}");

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

		auto* y = new yn_app;
		y->a.reset(new app(opt));

		if(!y->a->ok() && y->a->primary())
		{
			delete y;
			return nullptr;
		}

		y->data_dir = util::narrow(y->a->data_dir());
		return y;
	}

	YN_API void yn_app_destroy(yn_app* app)
	{
		delete app;
	}

	YN_API int yn_app_primary(yn_app* app)
	{
		return app && app->a->primary() ? 1 : 0;
	}

	YN_API int yn_app_run(yn_app* app)
	{
		return app ? app->a->run() : 0;
	}

	YN_API void yn_app_quit(yn_app* app, int code)
	{
		if(app) app->a->quit(code);
	}

	YN_API void yn_app_post(yn_app* app, yn_task task, void* user)
	{
		if(app && task) app->a->post([task, user] { task(user); });
	}

	YN_API void yn_app_emit(yn_app* app, const char* type, const char* data_json)
	{
		if(app && type) app->a->emit(type, data_json ? json::parse(data_json) : json());
	}

	YN_API const char* yn_app_data_dir(yn_app* app)
	{
		return app ? app->data_dir.c_str() : "";
	}

	YN_API int yn_window_open(yn_app* app, const char* options_json)
	{
		if(!app || !app->a->ok()) return 0;

		window& w = app->a->open(window_options_from(json::parse(options_json ? options_json : "{}"), window_options()));
		hook_messages(app, w);

		return w.hwnd() ? w.id() : 0;
	}

	YN_API void yn_window_close(yn_app* app, int window_id)
	{
		if(window* w = app ? app->a->find(window_id) : nullptr) w->close();
	}

	YN_API void yn_window_send(yn_app* app, int window_id, const char* type, const char* data_json)
	{
		if(window* w = app && type ? app->a->find(window_id) : nullptr) w->send(type, data_json ? json::parse(data_json) : json());
	}

	YN_API void yn_window_eval(yn_app* app, int window_id, const char* script)
	{
		if(window* w = app && script ? app->a->find(window_id) : nullptr) w->eval(script);
	}

	YN_API void yn_window_load(yn_app* app, int window_id, const char* url)
	{
		if(window* w = app && url ? app->a->find(window_id) : nullptr) w->load(url);
	}

	YN_API void* yn_window_hwnd(yn_app* app, int window_id)
	{
		window* w = app ? app->a->find(window_id) : nullptr;
		return w ? w->hwnd() : nullptr;
	}

	YN_API void yn_on_message(yn_app* app, yn_message_handler handler, void* user)
	{
		if(!app) return;

		app->on_message = handler;
		app->on_message_user = user;

		for(window* w : app->a->windows())
			hook_messages(app, *w);
	}

	YN_API void yn_expose(yn_app* app, const char* name, yn_handler handler, void* user)
	{
		if(!app || !name) return;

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

						   handler(c, args.dump().c_str(), user);
					   });
	}

	YN_API int yn_call_window(yn_call* call)
	{
		return call ? call->window_id : 0;
	}

	YN_API void yn_call_resolve(yn_call* call, const char* result_json)
	{
		if(!call) return;

		if(result_json)
			call->r.resolve(json::parse(result_json));
		else
			call->r.resolve();

		delete call;
	}

	YN_API void yn_call_reject(yn_call* call, const char* message)
	{
		if(!call) return;

		call->r.reject(message ? message : "error");
		delete call;
	}
}

#if defined(YURBA_NATIVE_BUILD_DLL)
// for yurba-snapshot, which makes the file next to this DLL (YurbaHTML-JS/cmake/YurbaSnapshot.cmake)
extern "C" __declspec(dllexport) int yurba_write_snapshot(const wchar_t* file)
{
	return file && yurba::html::js::write_snapshot(file) ? 1 : 0;
}
#endif
