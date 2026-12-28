#pragma once

#include <yurba/native/native.h>
#include "controls.h"
#include "pack.h"
#include "util.h"
#include <yurba/embed/embed.h>
#include <yurba/display/window.h>
#include <yurba/display/d3d11.h>
#include <windows.h>
#include <shellapi.h>
#include <ole2.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace yurba
{
	namespace native
	{
		using Microsoft::WRL::ComPtr;
		namespace embed = yurba::embed;
		namespace display = yurba::display;

		extern const char* const app_origin; // "https://app.localhost"

		enum : UINT
		{
			WM_YN_WAKE = WM_APP + 1,
			WM_YN_TRAY = WM_APP + 2,
		};

		namespace uia
		{
			struct window_state;
		}

		struct window::impl : embed::view_client, display::window_events
		{
				window* self = nullptr;
				app::impl* a = nullptr;
				int id = 0;
				window_options opt;
				HWND hwnd = nullptr;
				std::unique_ptr<embed::view> view;
				std::unique_ptr<display::d3d11::surface> surface;
				ComPtr<ID3D11Texture2D> ui; // the view draws only changes here; copied to the swap chain
				uint64_t device_generation = 0;
				int width = 0; // client, device px
				int height = 0;
				float scale = 1;
				bool transparent = false;
				bool presented = false;
				bool shown = false;
				ULONGLONG created_at = 0;
				bool destroyed = false;
				bool force_close = false;
				bool prevent_close = false;
				bool need_present = false;
				bool pending_resize = false;
				bool printing = false;
				int devtools_window = 0; // the window that shows this one's devtools
				uia::window_state* uia = nullptr;
				IDropTarget* drop = nullptr;
				int inspected_window = 0; // this window shows the devtools of that one
				HMENU menu = nullptr;     // command ids are 1..menu_ids.size()
				std::vector<json> menu_ids;
				std::vector<std::pair<json, std::string>> menu_accels;
				std::string last_state;
				HCURSOR cursor = LoadCursor(nullptr, IDC_ARROW);
				bool tracking = false;
				int buttons = 0;
				std::string page_title;
				std::string fixed_title; // empty: the page's title
				caption_buttons controls;
				bool controls_tracking = false; // WM_NCMOUSELEAVE is on its way
				RECT titlebar{};                // what the page has of set_titlebar_area
				// last: destroyed first, while the rest is still there for its WM_DESTROY
				std::unique_ptr<display::window> win;

				void create();
				void destroy_view();
				bool make_swap_chain();
				bool resize_buffers();
				void apply_resize();
				// returns the ms the page may sleep
				int tick(bool& did_present);
				void present_now();
				display::present_result present_with_controls();
				void repaint();
				// after what the buttons depend on changed
				void update_controls();
				void set_control_state(caption_button hover, caption_button pressed);
				bool controls_message(UINT msg, WPARAM wp);
				void press_control(caption_button b);
				void show_first();
				void set_state_event();
				void load_url(const std::string& url);

				void on_resize(display::window& dw, int width, int height, float scale) override;
				void on_minimize(display::window& dw) override;
				void on_state(display::window& dw) override;
				LRESULT on_hit_test(display::window& dw, int x, int y) override;
				void on_size_move_tick(display::window& dw) override;
				LRESULT on_message(display::window& dw, UINT msg, WPARAM wp, LPARAM lp, bool& handled) override;
				void on_destroy(display::window& dw) override;

				void on_loaded(const std::string& url, const std::string& error) override;
				void on_title(const std::string& title) override;
				void on_cursor(const std::string& cursor) override;
				void on_console(int level, const std::string& text) override;
				void on_message_from(const std::string& page_url, const std::string& type, const std::string& json) override;
				bool on_navigate(const std::string& url) override;
				bool load_resource(const std::string& url, std::string& data, std::string& mime) override;
				void on_wake() override;
				void on_print() override;
				void on_devtools_command(const std::string& cmd, const std::string& arg) override;
				bool on_choose_files(const embed::file_request& r, std::function<void(std::vector<std::string>)> done) override;
		};

		// for callbacks of Windows that may come on any thread, also after the app is gone
		struct app_link
		{
				std::mutex lock;
				app* self = nullptr;

				void emit(const char* event, json data)
				{
					std::lock_guard<std::mutex> guard(lock);
					if(!self) return;
					self->post([a = self, event, data = std::move(data)] { a->emit(event, data); });
				}
		};

		struct app::impl
		{
				app* self = nullptr;
				std::shared_ptr<app_link> link = std::make_shared<app_link>();
				app_options opt;
				bool ok = false;
				bool primary = true;
				std::vector<std::string> args;
				std::wstring data_dir;
				std::wstring ui_dir; // empty: pages come from pack
				pack::reader pack;
				bool has_pack = false;
				bool dev = false;
				int remote_port = -1;
				bool com = false;
				std::shared_ptr<embed::bridge> bridge = std::make_shared<embed::bridge>();
				std::vector<std::unique_ptr<window>> windows;
				int next_window_id = 1;
				bool had_window = false;

				std::mutex post_lock;
				std::deque<std::function<void()>> posted;
				std::atomic<bool> wake_pending{false};

				// hidden, top-level so FindWindow (the single instance) and broadcasts (TaskbarCreated) reach it
				struct host_events : display::window_events
				{
						impl* a = nullptr;

						LRESULT on_message(display::window& w, UINT msg, WPARAM wp, LPARAM lp, bool& handled) override
						{
							handled = true;
							return a->host_proc(w.hwnd(), msg, wp, lp);
						}
				} host_events_;

				std::unique_ptr<display::window> host_window;
				HWND host = nullptr;
				DWORD thread_id = 0;
				bool quitting = false;
				int exit_code = 0;
				int in_tick = 0; // a view's update() is on the stack: no nested updates
				int modal = 0;
				HANDLE instance_mutex = nullptr;

				std::shared_ptr<display::d3d11::device> gpu;
				bool shares_engine_device = false; // gpu is embed::d3d_device()
				uint64_t device_generation = 0;

				json store;
				bool store_loaded = false;

				// one table for the app's accelerators and those of every menu bar; command kAccelBase + i is accels[i]
				json app_accels = json::array();

				struct accel_entry
				{
						json id;
						int window_id = 0; // 0: the application's, else a menu item of that window
				};

				std::vector<accel_entry> accels;
				HACCEL accel = nullptr;

				NOTIFYICONDATAW tray{};
				bool tray_added = false;
				bool tray_wanted = false; // false: the icon is a notification's temporary one
				json tray_menu;
				UINT taskbar_created = 0;

				std::thread watcher;
				HANDLE watch_stop = nullptr;

				bool init();
				void parse_command_line();
				bool load_ui();
				bool ensure_device();
				void device_lost();
				void wake();
				void run_posted();
				// returns ms until something needs an update
				int tick();
				void reap();
				bool serve(const std::string& url, std::string& data, std::string& mime) const;
				bool trusted(const std::string& page_url) const;
				window_options window_defaults() const;
				window* window_of(const embed::view* v) const;
				window* find(int id) const;
				void second_instance(const std::string& payload);
				void start_watcher();
				void stop_watcher();
				void tray_event(WPARAM wp, LPARAM lp);
				void tray_update();
				void tray_remove();
				LRESULT host_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
				void log(int level, const std::string& text) const;
				void rebuild_accelerators();
				void accelerator_command(unsigned cmd);
		};

		void register_builtins(app& a);
		window_options window_options_from(const json& j, const window_options& base);
		// returns the chosen item's id or null
		json popup_menu(app::impl* a, HWND owner, const json& items);
		embed::print_options print_options_from(const json& j);
		// http, https, mailto and tel URLs; others are ignored
		void open_in_default_program(const std::string& url);
		std::vector<std::string> choose_files_dialog(app::impl* a, HWND owner, const embed::file_request& r);
		IDropTarget* create_drop_target(window::impl* w);
		embed::drag_data drag_data_of(IDataObject* data);
		// ids gets the items in command order: command = index + 1
		HMENU build_menu_bar(const json& items, std::vector<json>& ids, std::vector<std::pair<json, std::string>>& accels);
		// menu items have the smaller command ids
		const unsigned kAccelBase = 0x8000;

		// keeps the windows drawing while our dialogs and menus run their own loops
		struct modal_scope
		{
				app::impl* a;
				explicit modal_scope(app::impl* app);
				~modal_scope();
		};
	} // namespace native
} // namespace yurba
