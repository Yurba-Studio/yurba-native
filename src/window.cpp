#include "native_impl.h"
#include "uia.h"
#include <imm.h>
#include <windowsx.h>
#include <algorithm>

namespace yurba
{
	namespace native
	{
		namespace
		{
			const wchar_t* window_class = L"YurbaNativeWindow";

			HCURSOR cursor_of(const std::string& name)
			{
				LPCWSTR id = IDC_ARROW;
				if(name == "pointer")
					id = IDC_HAND;
				else if(name == "text" || name == "vertical-text")
					id = IDC_IBEAM;
				else if(name == "move" || name == "all-scroll")
					id = IDC_SIZEALL;
				else if(name == "not-allowed" || name == "no-drop")
					id = IDC_NO;
				else if(name == "wait")
					id = IDC_WAIT;
				else if(name == "progress")
					id = IDC_APPSTARTING;
				else if(name == "help")
					id = IDC_HELP;
				else if(name == "crosshair" || name == "cell")
					id = IDC_CROSS;
				else if(name == "ew-resize" || name == "col-resize" || name == "e-resize" || name == "w-resize")
					id = IDC_SIZEWE;
				else if(name == "ns-resize" || name == "row-resize" || name == "n-resize" || name == "s-resize")
					id = IDC_SIZENS;
				else if(name == "nesw-resize" || name == "ne-resize" || name == "sw-resize")
					id = IDC_SIZENESW;
				else if(name == "nwse-resize" || name == "nw-resize" || name == "se-resize")
					id = IDC_SIZENWSE;
				else if(name == "grab" || name == "grabbing")
					id = IDC_SIZEALL;
				else if(name == "none")
					return nullptr;

				return LoadCursor(nullptr, id);
			}
		} // namespace

		void open_in_default_program(const std::string& url)
		{
			std::string scheme = util::lower(url.substr(0, url.find(':')));
			if(scheme == "http" || scheme == "https" || scheme == "mailto" || scheme == "tel")
			{
				ShellExecuteW(nullptr, L"open", util::widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			}
		}

		HICON app_small_icon()
		{
			return display::app_icon(GetSystemMetrics(SM_CXSMICON));
		}

		window::window() : m(new impl)
		{
		}

		window::~window()
		{
			m->destroy_view();
			if(m->hwnd && !m->destroyed)
			{
				m->force_close = true;
				DestroyWindow(m->hwnd);
			}
		}

		void window::impl::create()
		{
			if(opt.background == backdrop::transparent && opt.frame) opt.background = backdrop::none;

			display::window_options o;
			o.title = util::widen(opt.title.empty() ? a->opt.name : opt.title);
			o.width = opt.width;
			o.height = opt.height;
			o.min_width = opt.min_width;
			o.min_height = opt.min_height;
			o.x = opt.x;
			o.y = opt.y;
			o.frame = opt.frame;
			o.resizable = opt.resizable;
			o.taskbar = opt.taskbar;
			o.always_on_top = opt.always_on_top;
			o.background = opt.background == backdrop::mica          ? display::backdrop::mica
			               : opt.background == backdrop::acrylic     ? display::backdrop::acrylic
			               : opt.background == backdrop::transparent ? display::backdrop::transparent
			                                                         : display::backdrop::none;
			o.theme = opt.title_theme == theme::dark    ? display::title_theme::dark
			          : opt.title_theme == theme::light ? display::title_theme::light
			                                            : display::title_theme::system;
			o.class_name = window_class;

			fixed_title = opt.title;
			created_at = GetTickCount64();

			win = display::window::create(o, this);

			if(!win)
			{
				destroyed = true;
				return;
			}

			hwnd = win->hwnd();
			transparent = win->transparent();
			scale = win->scale();
			width = win->width();
			height = win->height();

			drop = create_drop_target(this);
			if(FAILED(RegisterDragDrop(hwnd, drop)))
			{
				drop->Release();
				drop = nullptr;
				DragAcceptFiles(hwnd, TRUE);
			}

			embed::view_options vo;
			vo.width = width;
			vo.height = height;
			vo.scale = scale;
			vo.transparent = transparent;
			view = embed::view::create(vo, this);
			if(!view)
			{
				a->log(3, "The view couldn't be created");
				return;
			}

			view->set_bridge(a->bridge);
			update_controls();
			load_url(opt.url);
		}

		void window::impl::destroy_view()
		{
			view.reset();
			ui.Reset();
			surface.reset();
		}

		void window::impl::load_url(const std::string& url)
		{
			std::string full = url;
			bool scheme = url.contains("://") || util::starts_with(url, "about:") || util::starts_with(url, "data:");
			if(!scheme)
			{
				std::string rel = url;
				while(!rel.empty() && rel[0] == '/')
					rel.erase(0, 1);
				full = std::string(app_origin) + "/" + rel;
			}

			if(view) view->load(full);
		}

		bool window::impl::make_swap_chain()
		{
			if(!a->ensure_device()) return false;

			ui.Reset();
			surface.reset();

			display::d3d11::surface_options so;
			so.transparent = transparent;
			surface = display::d3d11::surface::create(a->gpu, hwnd, width, height, so);

			if(!surface) return false;

			device_generation = a->device_generation;
			return resize_buffers();
		}

		bool window::impl::resize_buffers()
		{
			if(!surface) return make_swap_chain();

			ui.Reset();
			if(!surface->resize(width, height))
			{
				a->device_lost();
				return false;
			}

			D3D11_TEXTURE2D_DESC t{};
			t.Width = (UINT) std::max(1, width);
			t.Height = (UINT) std::max(1, height);
			t.MipLevels = 1;
			t.ArraySize = 1;
			t.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			t.SampleDesc.Count = 1;
			t.Usage = D3D11_USAGE_DEFAULT;
			t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;

			if(FAILED(a->gpu->d3d()->CreateTexture2D(&t, nullptr, &ui))) return false;

			need_present = true;
			return true;
		}

		void window::impl::present_now()
		{
			if(!view || destroyed) return;
			if(!a->ensure_device()) return;
			if(!surface || device_generation != a->device_generation)
			{
				if(!make_swap_chain()) return;
			}

			if(!ui) return;
			if(!view->render(ui.Get())) return;

			// the engine's Direct2D uses the same immediate context from its threads: present_copy takes its lock
			const display::present_result r = controls.shown ? present_with_controls() : surface->present_copy(ui.Get(), 1);
			if(r == display::present_result::lost)
			{
				a->device_lost();
				return;
			}

			need_present = false;
			presented = true;
			show_first();
		}

		display::present_result window::impl::present_with_controls()
		{
			ID3D11Texture2D* frame = surface->back_buffer();
			if(!frame) return a->gpu->removed() ? display::present_result::lost : display::present_result::failed;

			{
				display::d3d11::device::lock lock(*a->gpu);
				a->gpu->context()->CopyResource(frame, ui.Get());
				controls.paint(frame, ui.Get(), *a->gpu, a->shares_engine_device);
			}

			return surface->present(1);
		}

		void window::impl::repaint()
		{
			need_present = true;
			a->wake();
		}

		void window::impl::update_controls()
		{
			if(!win) return; // still in create()

			const RECT before = controls.strip();
			const bool shown_before = controls.shown;

			controls.look = opt.controls;
			controls.shown = !opt.frame && opt.controls.visible && !win->fullscreen();
			controls.can_minimize = opt.taskbar; // a window without a taskbar button would be gone
			controls.can_maximize = opt.resizable;
			controls.maximized = IsZoomed(hwnd) != FALSE;
			controls.dark = opt.title_theme == theme::dark || (opt.title_theme == theme::system && display::system_dark());
			controls.scale = scale;
			controls.right = width;
			controls.bottom = height;

			if(!controls.shown) set_control_state(caption_button::none, caption_button::none);

			const RECT strip = controls.strip();
			if(shown_before != controls.shown || !EqualRect(&before, &strip)) repaint();

			const RECT area = controls.shown ? RECT{0, 0, strip.left, strip.bottom} : RECT{};
			if(!view || EqualRect(&area, &titlebar)) return;

			titlebar = area;
			const embed::rect free{0, 0, area.right, area.bottom};
			view->set_titlebar_area(controls.shown ? &free : nullptr);
			a->wake();
		}

		void window::impl::set_control_state(caption_button hover, caption_button pressed)
		{
			if(hover == controls.hover && pressed == controls.pressed) return;

			controls.hover = hover;
			controls.pressed = pressed;
			repaint();
		}

		void window::impl::press_control(caption_button b)
		{
			switch(b)
			{
			case caption_button::minimize:
				ShowWindow(hwnd, SW_MINIMIZE);
				break;
			case caption_button::maximize:
				ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
				break;
			case caption_button::close:
				PostMessageW(hwnd, WM_CLOSE, 0, 0);
				break;
			default:
				break;
			}
		}

		// The buttons' mouse messages. DefWindowProc must not see them: it draws buttons of its own.
		bool window::impl::controls_message(UINT msg, WPARAM wp)
		{
			const caption_button none = caption_button::none;
			const caption_button b = controls.shown ? button_of_hit(wp) : none;

			switch(msg)
			{
			case WM_NCMOUSEMOVE:
				if(b != none && !controls_tracking)
				{
					TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
					controls_tracking = TrackMouseEvent(&t) != FALSE;
				}
				// the button may have been let go outside of the window
				set_control_state(b, GetKeyState(VK_LBUTTON) < 0 ? controls.pressed : none);
				return b != none;

			case WM_NCMOUSELEAVE:
				controls_tracking = false;
				set_control_state(none, none);
				return false;

			case WM_MOUSEMOVE:
				set_control_state(none, none);
				return false;

			case WM_NCLBUTTONDOWN:
			case WM_NCLBUTTONDBLCLK:
				if(b != none) set_control_state(b, b);
				return b != none;

			case WM_NCLBUTTONUP:
			{
				const bool click = b != none && controls.pressed == b;
				set_control_state(controls.hover, none);
				if(click) press_control(b);
				return b != none;
			}

			case WM_ACTIVATE:
				controls.active = LOWORD(wp) != WA_INACTIVE;
				if(controls.shown) repaint();
				return false;

			case WM_SETTINGCHANGE:
			case WM_SYSCOLORCHANGE:
			case WM_THEMECHANGED:
				update_controls();
				if(controls.shown) repaint();
				return false;
			}

			return false;
		}

		void window::impl::show_first()
		{
			if(shown || !opt.show || destroyed) return;
			shown = true;

			ShowWindow(hwnd, opt.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
			SetForegroundWindow(hwnd);
		}

		void window::impl::apply_resize()
		{
			pending_resize = false;
			if(!view) return;

			update_controls();
			view->resize(width, height, scale);
			resize_buffers();

			a->in_tick++;
			view->update();
			a->in_tick--;

			present_now();
		}

		int window::impl::tick(bool& did_present)
		{
			did_present = false;
			if(!view || destroyed) return 250;
			if(pending_resize) apply_resize();

			if(!surface || device_generation != a->device_generation)
			{
				if(!make_swap_chain()) return 250;
			}

			a->in_tick++;
			bool changed = view->update();
			a->in_tick--;

			if(destroyed || !view) return 250;

			if(uia) uia::after_update(uia);
			if(changed || need_present)
			{
				bool before = presented;
				present_now();
				did_present = presented || before;
			}

			if(!shown && opt.show && GetTickCount64() - created_at > 3000) show_first();

			return view->idle_ms();
		}

		void window::impl::set_state_event()
		{
			if(!win) return; // still in create()

			std::string state = win->state();
			if(state == last_state) return;
			last_state = state;

			json j = json::object({{"state", state},
			                       {"maximized", state == "maximized"},
			                       {"minimized", state == "minimized"},
			                       {"fullscreen", state == "fullscreen"}});

			if(view) view->send("window:state", j.dump());
		}

		void window::impl::on_resize(display::window&, int w, int h, float s)
		{
			if(w == width && h == height && s == scale && !pending_resize) return;

			width = w;
			height = h;
			scale = s;

			// no resize inside update(); the next tick applies it
			if(a->in_tick || !view)
				pending_resize = view != nullptr;
			else
				apply_resize();
		}

		void window::impl::on_minimize(display::window&)
		{
			if(std::all_of(a->windows.begin(), a->windows.end(),
			               [](const auto& w)
			               {
							   HWND h = w->internal()->hwnd;
							   return !h || !IsWindowVisible(h) || IsIconic(h);
						   }))
				embed::trim_gpu(); // nothing of the app on screen: the driver gets its memory back
		}

		void window::impl::on_state(display::window&)
		{
			update_controls();
			set_state_event();
		}

		LRESULT window::impl::on_hit_test(display::window&, int x, int y)
		{
			if(const caption_button b = controls.at(x, y); b != caption_button::none)
			{
				// a narrow edge of the window still resizes it
				const int edge = opt.resizable && !IsZoomed(hwnd) ? (int) std::lround(4 * scale) : 0;
				return y >= edge && x < width - edge ? hit_code(b) : HTCLIENT;
			}

			if(view && !a->in_tick && view->drag_region(x, y)) return HTCAPTION;
			return HTCLIENT;
		}

		// Windows runs its own loop during a move or resize
		void window::impl::on_size_move_tick(display::window&)
		{
			a->tick();
		}

		void window::impl::on_destroy(display::window&)
		{
			uia::destroy(hwnd, uia);

			if(drop)
			{
				RevokeDragDrop(hwnd);
				drop->Release();
				drop = nullptr;
			}

			destroyed = true;
			a->wake();
		}

		LRESULT window::impl::on_message(display::window& dw, UINT msg, WPARAM wp, LPARAM lp, bool& handled)
		{
			// messages of CreateWindowEx come before create() has the handle
			if(!hwnd) hwnd = dw.hwnd();
			handled = true;

			if(controls_message(msg, wp)) return 0;

			// a handler's message box can pump input while update() is on the stack
			bool busy = a->in_tick != 0 || !view;

			auto button_of = [](UINT m)
			{
				if(m == WM_RBUTTONDOWN || m == WM_RBUTTONUP) return embed::mouse_button::right;
				if(m == WM_MBUTTONDOWN || m == WM_MBUTTONUP) return embed::mouse_button::middle;
				return embed::mouse_button::left;
			};

			if(!busy && msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
			{
				const auto held = [](int vk)
				{
					return GetKeyState(vk) < 0;
				};

				const WORD mk = GET_KEYSTATE_WPARAM(wp);
				embed::input_state state;
				state.ctrl = (mk & MK_CONTROL) != 0;
				state.shift = (mk & MK_SHIFT) != 0;
				state.alt = held(VK_MENU);
				state.meta = held(VK_LWIN) || held(VK_RWIN);
				state.buttons = (mk & MK_LBUTTON ? 1 : 0) | (mk & MK_RBUTTON ? 2 : 0) | (mk & MK_MBUTTON ? 4 : 0);
				view->set_input_state(state);
			}

			switch(msg)
			{
			case WM_COMMAND:
				if(HIWORD(wp) <= 1 && LOWORD(wp) > 0)
				{
					UINT cmd = LOWORD(wp);
					if(cmd >= kAccelBase)
						a->accelerator_command(cmd);
					else if(cmd <= menu_ids.size() && self)
						self->send("menu:click", json::object({{"id", menu_ids[cmd - 1]}}));
					return 0;
				}
				break;

			case WM_MOUSEMOVE:
				if(!tracking)
				{
					TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0};
					TrackMouseEvent(&t);
					tracking = true;
				}
				if(!busy) view->mouse_move(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
				return 0;

			case WM_MOUSELEAVE:
				tracking = false;
				if(!busy && !buttons) view->mouse_leave();
				return 0;

			case WM_LBUTTONDOWN:
			case WM_RBUTTONDOWN:
			case WM_MBUTTONDOWN:
				if(!buttons) SetCapture(hwnd);
				buttons |= msg == WM_LBUTTONDOWN ? 1 : msg == WM_RBUTTONDOWN ? 2 : 4;
				if(GetFocus() != hwnd) SetFocus(hwnd);
				if(!busy) view->mouse_down(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), button_of(msg));
				return 0;

			case WM_LBUTTONUP:
			case WM_RBUTTONUP:
			case WM_MBUTTONUP:
				buttons &= ~(msg == WM_LBUTTONUP ? 1 : msg == WM_RBUTTONUP ? 2 : 4);
				if(!busy) view->mouse_up(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), button_of(msg));
				if(!buttons && GetCapture() == hwnd) ReleaseCapture();
				return 0;

			case WM_CAPTURECHANGED:
				buttons = 0;
				return 0;

			case WM_MOUSEWHEEL:
			case WM_MOUSEHWHEEL:
			{
				POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
				ScreenToClient(hwnd, &p);

				UINT lines = 3;
				SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
				if(lines == WHEEL_PAGESCROLL || lines == 0) lines = 3;

				float notches = GET_WHEEL_DELTA_WPARAM(wp) / (float) WHEEL_DELTA;
				float px = notches * lines * (100.0f / 3.0f);

				if(!busy)
				{
					if(msg == WM_MOUSEWHEEL)
						view->mouse_wheel(p.x, p.y, -px, 0);
					else
						view->mouse_wheel(p.x, p.y, 0, px);
				}
				return 0;
			}

			case WM_SETCURSOR:
				if(LOWORD(lp) == HTCLIENT)
				{
					SetCursor(cursor);
					return TRUE;
				}
				break;

			case WM_KEYDOWN:
			case WM_SYSKEYDOWN:
			{
				int vk = (int) wp;

				embed::key k;
				k.vk = vk;
				k.ctrl = GetKeyState(VK_CONTROL) < 0;
				k.shift = GetKeyState(VK_SHIFT) < 0;
				k.alt = msg == WM_SYSKEYDOWN || GetKeyState(VK_MENU) < 0;

				if(k.alt && vk == VK_F4)
				{
					PostMessageW(hwnd, WM_CLOSE, 0, 0);
					return 0;
				}

				if(a->dev && (vk == VK_F5 || (k.ctrl && vk == 'R')))
				{
					self->reload();
					return 0;
				}

				if(a->dev && a->opt.devtools && (vk == VK_F12 || (k.ctrl && k.shift && vk == 'I')))
				{
					int wid = inspected_window ? inspected_window : id;
					app::impl* ap = a;
					ap->self->post(
						[ap, wid]
						{
							window* w = ap->find(wid);
							if(!w) return;
							if(w->devtools_open())
								w->close_devtools();
							else
								w->open_devtools();
						});
					return 0;
				}

				bool used = !busy && view->key_down(k);
				if(!used && msg == WM_SYSKEYDOWN) break; // Alt+Space, F10
				return 0;
			}

			case WM_KEYUP:
			case WM_SYSKEYUP:
			{
				embed::key k;
				k.vk = (int) wp;
				k.ctrl = GetKeyState(VK_CONTROL) < 0;
				k.shift = GetKeyState(VK_SHIFT) < 0;
				k.alt = msg == WM_SYSKEYUP || GetKeyState(VK_MENU) < 0;

				if(!busy) view->key_up(k);
				if(msg == WM_SYSKEYUP) break;
				return 0;
			}

			case WM_CHAR:
				if(!busy) view->char_input((uint32_t) wp);
				return 0;

			case WM_SYSCHAR:
				// no beep for Alt+letter
				if(wp == ' ') break;
				return 0;

			case WM_SETFOCUS:
			case WM_KILLFOCUS:
			{
				bool on = msg == WM_SETFOCUS;

				if(!busy)
					view->set_focus(on);
				else if(view)
				{
					// focus moved inside an update(); tell the view afterwards
					int wid = id;
					app::impl* ap = a;
					a->self->post(
						[ap, wid, on]
						{
							if(window* w = ap->find(wid)) w->internal()->view->set_focus(on && GetFocus() == w->internal()->hwnd);
						});
				}
				return 0;
			}

			case WM_IME_STARTCOMPOSITION:
			case WM_IME_COMPOSITION:
			{
				int x = 0;
				int y = 0;
				int w = 0;
				int h = 0;

				if(!busy && view->caret_rect(x, y, w, h))
				{
					if(HIMC imc = ImmGetContext(hwnd))
					{
						COMPOSITIONFORM cf{CFS_POINT, {x, y + h}, {}};
						ImmSetCompositionWindow(imc, &cf);
						CANDIDATEFORM cand{0, CFS_EXCLUDE, {x, y}, {x, y, x + w, y + h}};
						ImmSetCandidateWindow(imc, &cand);
						ImmReleaseContext(hwnd, imc);
					}
				}
				break;
			}

			case WM_DROPFILES:
			{
				auto drop = (HDROP) wp;

				json paths = json::array();
				UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
				for(UINT i = 0; i < count; i++)
				{
					UINT len = DragQueryFileW(drop, i, nullptr, 0);
					std::wstring p(len + 1, L'\0');
					DragQueryFileW(drop, i, &p[0], len + 1);
					p.resize(len);
					paths.push_back(util::narrow(p));
				}

				POINT pt{};
				DragQueryPoint(drop, &pt);
				DragFinish(drop);

				json j = json::object({{"paths", paths}, {"x", pt.x / scale}, {"y", pt.y / scale}});
				if(view) view->send("window:files-dropped", j.dump());
				return 0;
			}

			case WM_CLOSE:
				if(!force_close)
				{
					if(prevent_close)
					{
						if(view) view->send("window:close-requested", "");
						return 0;
					}
					if(self->on_close && !self->on_close(*self)) return 0;
				}

				if(a->in_tick)
				{
					force_close = true;
					int wid = id;
					app::impl* ap = a;
					a->self->post(
						[ap, wid]
						{
							if(window* w = ap->find(wid)) DestroyWindow(w->internal()->hwnd);
						});
					return 0;
				}

				DestroyWindow(hwnd);
				return 0;

			case WM_GETOBJECT:
				if(LRESULT r = uia::on_getobject(hwnd, wp, lp, uia, a, id)) return r;
				break;
			}

			handled = false;
			return 0;
		}

		void window::impl::on_loaded(const std::string& url, const std::string& error)
		{
			if(!error.empty()) a->log(3, "Can't load " + url + ": " + error);
		}

		void window::impl::on_title(const std::string& title)
		{
			page_title = title;
			if(fixed_title.empty()) SetWindowTextW(hwnd, util::widen(title.empty() ? a->opt.name : title).c_str());
		}

		void window::impl::on_cursor(const std::string& name)
		{
			cursor = cursor_of(name);

			POINT p;
			GetCursorPos(&p);

			if(WindowFromPoint(p) == hwnd && SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y)) == HTCLIENT) SetCursor(cursor);
		}

		void window::impl::on_print()
		{
			int wid = id;
			app::impl* ap = a;

			ap->self->post(
				[ap, wid]
				{
					if(window* w = ap->find(wid)) w->print_dialog();
				});
		}

		bool window::impl::on_choose_files(const embed::file_request& r, std::function<void(std::vector<std::string>)> done)
		{
			int wid = id;
			app::impl* ap = a;

			ap->self->post(
				[ap, wid, r, done]
				{
					window* w = ap->find(wid);
					if(!w)
					{
						done({});
						return;
					}

					if(w->on_choose_files && w->on_choose_files(*w, r, done)) return;
					done(choose_files_dialog(ap, (HWND) w->hwnd(), r));
				});
			return true;
		}

		void window::impl::on_devtools_command(const std::string& cmd, const std::string& arg)
		{
			int wid = id;
			app::impl* ap = a;

			if(cmd == "close")
			{
				ap->self->post(
					[ap, wid]
					{
						if(window* w = ap->find(wid)) w->close();
					});
			}
			else if(cmd == "menu")
			{
				json m = json::parse(arg);
				int menu = m["id"].integer();

				json items = json::array();
				for(const auto& it : m["items"].items())
				{
					if(it["separator"].boolean())
					{
						items.push_back(json("-"));
						continue;
					}

					json item = json::object({{"id", it["id"].integer()}, {"label", it["text"].str()}});
					if(!it["shortcut"].str().empty()) item["accelerator"] = it["shortcut"].str();
					if(it["disabled"].boolean() || it["header"].boolean()) item["disabled"] = true;
					if(it["checked"].boolean()) item["checked"] = true;

					items.push_back(item);
				}

				// menus and dialogs run their own loop: not inside update()
				ap->self->post(
					[ap, wid, menu, items]
					{
						window* w = ap->find(wid);
						if(!w || !w->internal()->view) return;

						json choice = popup_menu(ap, (HWND) w->hwnd(), items);
						w->internal()->view->devtools_menu_choice(menu, choice.is_null() ? 0 : choice.integer());
					});
			}
		}

		void window::impl::on_console(int level, const std::string& text)
		{
			a->log(level, text);
			if(self->on_console) self->on_console(*self, level, text);
		}

		void window::impl::on_message_from(const std::string& page_url, const std::string& type, const std::string& text)
		{
			if(!a->trusted(page_url) || !self->on_message) return;
			self->on_message(*self, type, json::parse(text));
		}

		bool window::impl::on_navigate(const std::string& url)
		{
			if(a->trusted(url) || util::starts_with(url, "about:")) return true;

			if(self->on_navigate) return self->on_navigate(*self, url);

			open_in_default_program(url);
			return false;
		}

		bool window::impl::load_resource(const std::string& url, std::string& data, std::string& mime)
		{
			return a->serve(url, data, mime);
		}

		void window::impl::on_wake()
		{
			a->wake();
		}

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
			if(m->a->in_tick)
			{
				int wid = m->id;
				app::impl* a = m->a;

				a->self->post(
					[a, wid, url]
					{
						if(window* w = a->find(wid)) w->internal()->load_url(url);
					});
				return;
			}
			m->load_url(url);
		}

		void window::reload()
		{
			std::string u = url();
			if(!u.empty()) load(u);
		}

		std::string window::url() const
		{
			return m->view ? m->view->url() : std::string();
		}

		void window::send(const std::string& type, const json& data)
		{
			if(m->view) m->view->send(type, data.is_null() ? std::string() : data.dump());
		}

		void window::eval(const std::string& script)
		{
			if(m->view) m->view->eval(script);
		}

		void window::set_title(const std::string& title)
		{
			m->fixed_title = title;
			SetWindowTextW(m->hwnd, util::widen(title.empty() ? (m->page_title.empty() ? m->a->opt.name : m->page_title) : title).c_str());
		}

		std::string window::title() const
		{
			int n = GetWindowTextLengthW(m->hwnd);

			std::wstring t(n + 1, L'\0');
			GetWindowTextW(m->hwnd, &t[0], n + 1);

			t.resize(n);
			return util::narrow(t);
		}

		void window::show()
		{
			m->shown = true;
			ShowWindow(m->hwnd, IsZoomed(m->hwnd) ? SW_SHOWMAXIMIZED : SW_SHOW);
		}

		void window::hide()
		{
			m->shown = true; // no automatic show after this
			ShowWindow(m->hwnd, SW_HIDE);
		}

		bool window::visible() const
		{
			return IsWindowVisible(m->hwnd) != FALSE;
		}

		void window::focus()
		{
			if(IsIconic(m->hwnd)) ShowWindow(m->hwnd, SW_RESTORE);
			SetForegroundWindow(m->hwnd);
		}

		void window::minimize()
		{
			ShowWindow(m->hwnd, SW_MINIMIZE);
		}

		void window::maximize()
		{
			ShowWindow(m->hwnd, SW_MAXIMIZE);
		}

		void window::restore()
		{
			ShowWindow(m->hwnd, SW_RESTORE);
		}

		bool window::maximized() const
		{
			return IsZoomed(m->hwnd) != FALSE;
		}

		bool window::minimized() const
		{
			return IsIconic(m->hwnd) != FALSE;
		}

		bool window::fullscreen() const
		{
			return m->win && m->win->fullscreen();
		}

		void window::set_fullscreen(bool on)
		{
			if(m->win) m->win->set_fullscreen(on);
		}

		void window::set_always_on_top(bool on)
		{
			if(m->win) m->win->set_always_on_top(on);
		}

		void window::set_size(int width, int height)
		{
			if(m->win) m->win->set_size(width, height);
		}

		void window::set_controls(const window_controls& c)
		{
			m->opt.controls = c;
			m->update_controls();
			if(m->controls.shown) m->repaint();
		}

		bool window::print(const embed::print_options& o)
		{
			return m->view && m->view->print(o);
		}

		bool window::print_dialog(const embed::print_options& o)
		{
			if(!m->view) return false;

			modal_scope modal(m->a);
			m->printing = true;
			bool ok = m->view->print_dialog(m->hwnd, o);
			m->printing = false;
			return ok;
		}

		bool window::print_to_pdf(const std::wstring& path, const embed::print_options& o)
		{
			return m->view && m->view->print_to_pdf(path, o);
		}

		int window::print_page_count(const embed::print_options& o)
		{
			return m->view ? m->view->print_page_count(o) : 0;
		}

		window* window::open_devtools(bool show)
		{
			if(!m->a->opt.devtools || !m->view) return nullptr;
			if(window* d = m->a->find(m->devtools_window))
			{
				if(show)
				{
					d->show();
					d->focus();
				}
				return d;
			}

			window_options o;
			o.title = "DevTools - " + (title().empty() ? m->a->opt.name : title());
			o.url = "about:blank";
			o.width = 1100;
			o.height = 720;
			o.min_width = 400;
			o.min_height = 300;
			o.show = show;

			window& d = m->a->self->open(o);
			if(!d.internal()->view)
			{
				d.close();
				return nullptr;
			}

			d.internal()->inspected_window = m->id;
			m->devtools_window = d.id();

			m->view->open_devtools(*d.internal()->view, display::system_dark());
			return &d;
		}

		void window::close_devtools()
		{
			if(m->view) m->view->close_devtools();
			if(window* d = m->a->find(m->devtools_window)) d->close();
			m->devtools_window = 0;
		}

		bool window::devtools_open() const
		{
			return m->a->find(m->devtools_window) != nullptr;
		}

		void window::set_menu(const json& items)
		{
			m->menu_ids.clear();
			m->menu_accels.clear();

			if(m->menu)
			{
				SetMenu(m->hwnd, nullptr);
				DestroyMenu(m->menu);
				m->menu = nullptr;
			}

			if(items.is_array() && items.size())
			{
				m->menu = build_menu_bar(items, m->menu_ids, m->menu_accels);
				SetMenu(m->hwnd, m->menu);
			}

			DrawMenuBar(m->hwnd);
			m->a->rebuild_accelerators();
		}

		void window::clear_menu()
		{
			set_menu(json());
		}

		void window::center()
		{
			if(m->win) m->win->center();
		}

		void window::close()
		{
			m->force_close = true;

			int wid = m->id;
			app::impl* a = m->a;

			if(a->in_tick)
			{
				a->self->post(
					[a, wid]
					{
						if(window* w = a->find(wid)) DestroyWindow(w->internal()->hwnd);
					});
				return;
			}

			DestroyWindow(m->hwnd);
		}

		window_options app::impl::window_defaults() const
		{
			window_options o;
			o.controls.visible = opt.window_controls;
			return o;
		}

		window_options window_options_from(const json& j, const window_options& base)
		{
			window_options o = base;

			if(j["title"].is_string()) o.title = j["title"].str();
			if(j["url"].is_string()) o.url = j["url"].str();

			o.width = j["width"].integer(o.width);
			o.height = j["height"].integer(o.height);
			o.min_width = j["minWidth"].integer(o.min_width);
			o.min_height = j["minHeight"].integer(o.min_height);

			if(j["x"].is_number() && j["y"].is_number())
			{
				o.x = j["x"].integer();
				o.y = j["y"].integer();
			}

			o.resizable = j["resizable"].boolean(o.resizable);
			o.frame = j["frame"].boolean(o.frame);
			controls_from(j["controls"], o.controls);

			std::string bd = j["backdrop"].str();
			if(bd == "mica")
				o.background = backdrop::mica;
			else if(bd == "acrylic")
				o.background = backdrop::acrylic;
			else if(bd == "transparent")
				o.background = backdrop::transparent;
			else if(bd == "none")
				o.background = backdrop::none;

			std::string th = j["theme"].str();
			if(th == "light")
				o.title_theme = theme::light;
			else if(th == "dark")
				o.title_theme = theme::dark;
			else if(th == "system")
				o.title_theme = theme::system;

			o.show = j["show"].boolean(o.show);
			o.maximized = j["maximized"].boolean(o.maximized);
			o.always_on_top = j["alwaysOnTop"].boolean(o.always_on_top);
			o.taskbar = j["taskbar"].boolean(o.taskbar);

			return o;
		}
	} // namespace native
} // namespace yurba
