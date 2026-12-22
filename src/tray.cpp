#include "native_impl.h"
#include "modules_internal.h"

namespace yurba
{
	namespace native
	{
		HICON app_small_icon();

		void notify_icon_data(app::impl* a)
		{
			a->tray.cbSize = sizeof(a->tray);
			a->tray.hWnd = a->host;
			a->tray.uID = 1;
			a->tray.uCallbackMessage = WM_YN_TRAY;

			if(!a->tray.hIcon) a->tray.hIcon = app_small_icon();
		}

		bool tray_add(app::impl* a)
		{
			if(a->tray_added) return true;

			notify_icon_data(a);
			a->tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
			if(!a->tray.szTip[0]) wcsncpy_s(a->tray.szTip, util::widen(a->opt.name).c_str(), _TRUNCATE);

			if(!Shell_NotifyIconW(NIM_ADD, &a->tray)) return false;

			a->tray.uVersion = NOTIFYICON_VERSION_4;
			Shell_NotifyIconW(NIM_SETVERSION, &a->tray);

			a->tray_added = true;
			return true;
		}

		void app::impl::tray_update()
		{
			if(!tray_add(this)) return;

			tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
			Shell_NotifyIconW(NIM_MODIFY, &tray);
		}

		void app::impl::tray_remove()
		{
			if(!tray_added) return;

			Shell_NotifyIconW(NIM_DELETE, &tray);
			tray_added = false;
		}

		void app::impl::tray_event(WPARAM wp, LPARAM lp)
		{
			UINT ev = LOWORD(lp);

			switch(ev)
			{
			case NIN_SELECT:
			case NIN_KEYSELECT:
				self->emit("tray:click");
				break;
			case WM_LBUTTONDBLCLK:
				self->emit("tray:double-click");
				break;
			case WM_CONTEXTMENU:
				if(tray_menu.is_array() && tray_menu.size())
				{
					self->post(
						[this]
						{
							json id = popup_menu(this, host, tray_menu);
							if(!id.is_null()) self->emit("tray:menu", json::object({{"id", id}}));
						});
				}
				else
				{
					self->emit("tray:right-click");
				}
				break;
			case NIN_BALLOONUSERCLICK:
				self->emit("notification:click");
				if(!tray_wanted) tray_remove();
				break;
			case NIN_BALLOONTIMEOUT:
			case NIN_BALLOONHIDE:
				if(!tray_wanted) tray_remove();
				break;
			}

			(void) wp;
		}
	} // namespace native
} // namespace yurba
