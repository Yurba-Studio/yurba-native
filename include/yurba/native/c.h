#ifndef YURBA_NATIVE_C_H
#define YURBA_NATIVE_C_H

/* Strings are UTF-8. Only yn_call_resolve, yn_call_reject and yn_app_post may be called from other threads.
 * Every yn_call must be answered exactly once; that frees it. */

#include <stdint.h>

#if defined(YURBA_NATIVE_BUILD_DLL)
#define YN_API __declspec(dllexport)
#elif defined(YURBA_NATIVE_DLL)
#define YN_API __declspec(dllimport)
#else
#define YN_API
#endif

#ifdef __cplusplus
extern "C"
{
#endif

	typedef struct yn_app yn_app;
	typedef struct yn_call yn_call;

/* bindings compare it with the version they were written for */
#define YN_API_VERSION 1
	YN_API int yn_api_version(void);

	/* args_json is a JSON array */
	typedef void (*yn_handler)(yn_call* call, const char* args_json, void* user);
	typedef void (*yn_task)(void* user);
	typedef void (*yn_message_handler)(int window_id, const char* type, const char* data_json, void* user);

	/* keys: name, id, single_instance, quit_on_last_window_closed, jit, network, builtins, ui_dir, dev, trusted_origins */
	YN_API yn_app* yn_app_create(const char* options_json);
	YN_API void yn_app_destroy(yn_app* app);
	/* 0 in a second copy of a single-instance app, which should exit */
	YN_API int yn_app_primary(yn_app* app);
	YN_API int yn_app_run(yn_app* app);
	YN_API void yn_app_quit(yn_app* app, int code);
	YN_API void yn_app_post(yn_app* app, yn_task task, void* user);
	YN_API void yn_app_emit(yn_app* app, const char* type, const char* data_json);
	/* valid until the app is destroyed */
	YN_API const char* yn_app_data_dir(yn_app* app);

	/* keys: title, url, width, height, minWidth, minHeight, x, y, resizable, frame, backdrop, theme, show, maximized,
 * alwaysOnTop, taskbar. Returns the window id, 0 on failure. */
	YN_API int yn_window_open(yn_app* app, const char* options_json);
	YN_API void yn_window_close(yn_app* app, int window_id);
	YN_API void yn_window_send(yn_app* app, int window_id, const char* type, const char* data_json);
	YN_API void yn_window_eval(yn_app* app, int window_id, const char* script);
	YN_API void yn_window_load(yn_app* app, int window_id, const char* url);
	YN_API void* yn_window_hwnd(yn_app* app, int window_id);
	YN_API void yn_on_message(yn_app* app, yn_message_handler handler, void* user);

	/* a NULL handler removes the function; "fs.*" removes a module */
	YN_API void yn_expose(yn_app* app, const char* name, yn_handler handler, void* user);
	YN_API int yn_call_window(yn_call* call);
	/* result_json NULL means undefined */
	YN_API void yn_call_resolve(yn_call* call, const char* result_json);
	YN_API void yn_call_reject(yn_call* call, const char* message);

#ifdef __cplusplus
}
#endif

#endif
