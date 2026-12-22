#pragma once
#include "native_impl.h"

namespace yurba
{
	namespace native
	{
		std::wstring parent_of(const std::wstring& p);

		json file_dialog(app::impl* a, HWND owner, const json& opts, bool save);
		// returns the pressed button's index, -1 if the box was closed
		json message_box(app::impl* a, HWND owner, const json& opts);

		void notify_icon_data(app::impl* a);
		bool tray_add(app::impl* a);
	} // namespace native
} // namespace yurba
