#include "native_impl.h"

namespace yurba
{
	namespace native
	{
		namespace
		{
			HMENU build_menu(const json& items, std::vector<json>& ids, std::vector<std::pair<json, std::string>>* accels = nullptr)
			{
				HMENU m = CreatePopupMenu();

				for(const auto& it : items.items())
				{
					if((it.is_string() && it.str() == "-") || it["type"].str() == "separator")
					{
						AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
						continue;
					}

					std::wstring label = util::widen(it.is_string() ? it.str() : it["label"].str());
					// text after a tab is shown right-aligned
					const std::string key = it["accelerator"].str();
					if(!key.empty()) label += L"\t" + util::widen(key);

					UINT flags = MF_STRING;
					if(it["disabled"].boolean() || it["enabled"].boolean(true) == false) flags |= MF_GRAYED;
					if(it["checked"].boolean()) flags |= MF_CHECKED;

					if(it["submenu"].is_array())
					{
						HMENU sub = build_menu(it["submenu"], ids, accels);
						AppendMenuW(m, flags | MF_POPUP, (UINT_PTR) sub, label.c_str());
						continue;
					}

					ids.push_back(it.is_string() ? it : (it.contains("id") ? it["id"] : it["label"]));
					if(accels && !key.empty()) accels->push_back({ids.back(), key});
					AppendMenuW(m, flags, ids.size(), label.c_str());
				}

				return m;
			}
		} // namespace

		HMENU build_menu_bar(const json& items, std::vector<json>& ids, std::vector<std::pair<json, std::string>>& accels)
		{
			HMENU bar = CreateMenu();

			for(const auto& it : items.items())
			{
				std::wstring label = util::widen(it["label"].str());

				if(it["submenu"].is_array())
				{
					HMENU sub = build_menu(it["submenu"], ids, &accels);
					AppendMenuW(bar, MF_POPUP, (UINT_PTR) sub, label.c_str());
					continue;
				}

				ids.push_back(it.contains("id") ? it["id"] : it["label"]);
				if(!it["accelerator"].str().empty()) accels.push_back({ids.back(), it["accelerator"].str()});
				AppendMenuW(bar, MF_STRING, ids.size(), label.c_str());
			}

			return bar;
		}

		json popup_menu(app::impl* a, HWND owner, const json& items)
		{
			if(!items.is_array() || !items.size()) return json();

			std::vector<json> ids;
			HMENU m = build_menu(items, ids);

			modal_scope modal(a);

			POINT pt;
			GetCursorPos(&pt);

			SetForegroundWindow(owner);
			UINT cmd = (UINT) TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, owner, nullptr);

			PostMessageW(owner, WM_NULL, 0, 0);
			DestroyMenu(m);

			return cmd >= 1 && cmd <= ids.size() ? ids[cmd - 1] : json();
		}
	} // namespace native
} // namespace yurba
