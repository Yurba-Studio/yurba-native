#ifndef YURBA_NATIVE_C_H
#define YURBA_NATIVE_C_H

/* Strings are UTF-8. Only yn_call_resolve, yn_call_reject and yn_app_post may be called from other threads.
 * Every yn_call must be answered exactly once; that frees it. Callbacks run on the app's thread and must not throw.
 * A function given a window that is gone does nothing and returns 0, NULL or "". */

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

/* bindings compare it with the version they were written for; a new function does not change it, so a program that loads
 * the DLL itself checks that GetProcAddress finds what it calls */
#define YN_API_VERSION 1
	YN_API int yn_api_version(void);

	/* args_json is a JSON array */
	typedef void (*yn_handler)(yn_call* call, const char* args_json, void* user);
	typedef void (*yn_task)(void* user);
	typedef void (*yn_message_handler)(int window_id, const char* type, const char* data_json, void* user);

	/* keys: name, id, single_instance, quit_on_last_window_closed, jit, network, builtins, ui_dir, dev, trusted_origins,
	 * devtools, toasts, aumid, crash_reports, crash_dir, window_controls (false if left out: what windows opened without
	 * "controls" have) */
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
	YN_API const char* yn_app_crash_dir(yn_app* app);
	/* the report of a run that crashed since the last start; "" if there is none */
	YN_API const char* yn_app_previous_crash_report(yn_app* app);
	/* a JSON array: the command line without the exe and the options the app itself takes */
	YN_API const char* yn_app_args(yn_app* app);
	/* Writes up to capacity ids of the open windows and returns how many there are; ids may be NULL if capacity is 0. */
	YN_API int yn_app_windows(yn_app* app, int* ids, int capacity);
	/* [{"key": "Ctrl+S", "id": ...}]; NULL removes them */
	YN_API void yn_app_set_accelerators(yn_app* app, const char* list_json);
	typedef void (*yn_second_instance_handler)(const char* args_json, const char* cwd, void* user);
	/* single_instance: another copy was started; a NULL handler removes it */
	YN_API void yn_on_second_instance(yn_app* app, yn_second_instance_handler handler, void* user);

	/* keys: title, url, width, height, minWidth, minHeight, x, y, resizable, frame, controls, backdrop, theme, show, maximized,
 * alwaysOnTop, taskbar. Returns the window id, 0 on failure. */
	YN_API int yn_window_open(yn_app* app, const char* options_json);
	YN_API void yn_window_close(yn_app* app, int window_id);
	YN_API void yn_window_send(yn_app* app, int window_id, const char* type, const char* data_json);
	YN_API void yn_window_eval(yn_app* app, int window_id, const char* script);
	YN_API void yn_window_load(yn_app* app, int window_id, const char* url);
	YN_API void* yn_window_hwnd(yn_app* app, int window_id);
	YN_API void yn_on_message(yn_app* app, yn_message_handler handler, void* user);

	YN_API void yn_window_reload(yn_app* app, int window_id);
	/* valid until the next call of yn_window_url or yn_window_title */
	YN_API const char* yn_window_url(yn_app* app, int window_id);
	YN_API const char* yn_window_title(yn_app* app, int window_id);
	/* "": the page's <title> */
	YN_API void yn_window_set_title(yn_app* app, int window_id, const char* title);
	YN_API void yn_window_show(yn_app* app, int window_id);
	YN_API void yn_window_hide(yn_app* app, int window_id);
	YN_API int yn_window_visible(yn_app* app, int window_id);
	YN_API void yn_window_focus(yn_app* app, int window_id);
	YN_API void yn_window_minimize(yn_app* app, int window_id);
	YN_API void yn_window_maximize(yn_app* app, int window_id);
	YN_API void yn_window_restore(yn_app* app, int window_id);
	YN_API int yn_window_maximized(yn_app* app, int window_id);
	YN_API int yn_window_minimized(yn_app* app, int window_id);
	YN_API void yn_window_set_fullscreen(yn_app* app, int window_id, int on);
	YN_API int yn_window_fullscreen(yn_app* app, int window_id);
	YN_API void yn_window_set_always_on_top(yn_app* app, int window_id, int on);
	/* DIPs of the client area */
	YN_API void yn_window_set_size(yn_app* app, int window_id, int width, int height);
	/* false, true or {"visible", "height", "color", "symbolColor"}: what the object leaves out stays as it is */
	YN_API void yn_window_set_controls(yn_app* app, int window_id, const char* controls_json);
	YN_API void yn_window_center(yn_app* app, int window_id);
	/* the items of menu.setWindowMenu() in pages; NULL removes the menu bar */
	YN_API void yn_window_set_menu(yn_app* app, int window_id, const char* items_json);

	/* Options as in the print module of pages, NULL: the defaults. Each blocks for as long as the printer driver takes. */
	YN_API int yn_window_print(yn_app* app, int window_id, const char* options_json);
	YN_API int yn_window_print_dialog(yn_app* app, int window_id, const char* options_json);
	YN_API int yn_window_print_to_pdf(yn_app* app, int window_id, const char* path, const char* options_json);
	YN_API int yn_window_print_page_count(yn_app* app, int window_id, const char* options_json);

	/* the id of the developer tools' window, 0 if the "devtools" option is off */
	YN_API int yn_window_open_devtools(yn_app* app, int window_id, int show);
	YN_API void yn_window_close_devtools(yn_app* app, int window_id);
	YN_API int yn_window_devtools_open(yn_app* app, int window_id);

	/* Callbacks of one window, also of one a page opened. A NULL handler removes the callback. */

	/* The user closes the window: 0 keeps it open. Not called for yn_window_close. */
	typedef int (*yn_window_close_handler)(int window_id, void* user);
	YN_API void yn_window_on_close(yn_app* app, int window_id, yn_window_close_handler handler, void* user);
	/* The last callback of a window; yn_app_destroy calls it for the windows still open. */
	typedef void (*yn_window_closed_handler)(int window_id, void* user);
	YN_API void yn_window_on_closed(yn_app* app, int window_id, yn_window_closed_handler handler, void* user);
	/* used for this window instead of yn_on_message */
	YN_API void yn_window_on_message(yn_app* app, int window_id, yn_message_handler handler, void* user);
	/* level 0 log, 1 info, 2 warn, 3 error, 4 debug */
	typedef void (*yn_window_console_handler)(int window_id, int level, const char* text, void* user);
	YN_API void yn_window_on_console(yn_app* app, int window_id, yn_window_console_handler handler, void* user);

/* what happens without a handler: http, https, mailto and tel open in the default program, the window stays */
#define YN_NAVIGATE_DEFAULT (-1)
	/* A URL outside the app: 1 lets the window go there, 0 refuses, or YN_NAVIGATE_DEFAULT. */
	typedef int (*yn_window_navigate_handler)(int window_id, const char* url, void* user);
	YN_API void yn_window_on_navigate(yn_app* app, int window_id, yn_window_navigate_handler handler, void* user);

	/* A file input, request_json: {"multiple", "directory", "accept", "patterns"}. 1: yn_choose_files_answer is called
	 * for this request, now or later; 0 shows the open dialog. */
	typedef int (*yn_window_choose_files_handler)(int window_id, uint64_t request, const char* request_json, void* user);
	YN_API void yn_window_on_choose_files(yn_app* app, int window_id, yn_window_choose_files_handler handler, void* user);
	/* a JSON array of paths, NULL or empty: cancelled; a request that is answered already is ignored */
	YN_API void yn_choose_files_answer(yn_app* app, uint64_t request, const char* paths_json);

	/* a NULL handler removes the function; "fs.*" removes a module */
	YN_API void yn_expose(yn_app* app, const char* name, yn_handler handler, void* user);
	YN_API int yn_call_window(yn_call* call);
	/* the calling page or frame; valid until the call is answered */
	YN_API const char* yn_call_page_url(yn_call* call);
	/* result_json NULL means undefined */
	YN_API void yn_call_resolve(yn_call* call, const char* result_json);
	YN_API void yn_call_reject(yn_call* call, const char* message);

#ifdef __cplusplus
}
#endif

#endif
