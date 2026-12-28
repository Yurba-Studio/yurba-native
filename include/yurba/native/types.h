#pragma once

// What yurba/native/native.h and yurba/native/client.h have in common: a program includes one of those.

#include <yurba/embed/json.h>
#include <cstdint>
#include <functional>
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

		namespace detail
		{
			template<class Context, class F>
			std::function<json(const json&, Context&)> wrap_handler(F&& fn)
			{
				using fn_t = std::decay_t<F>;
				if constexpr(std::is_invocable_v<fn_t&, const json&, Context&>)
				{
					return [f = std::forward<F>(fn)](const json& a, Context& c) mutable -> json
					{
						if constexpr(std::is_void_v<std::invoke_result_t<fn_t&, const json&, Context&>>)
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
					return [f = std::forward<F>(fn)](const json& a, Context& c) mutable -> json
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
					return [f = std::forward<F>(fn)](const json&, Context& c) mutable -> json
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
		} // namespace detail
	} // namespace native
} // namespace yurba
