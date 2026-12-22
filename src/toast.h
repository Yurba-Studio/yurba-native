#pragma once
#include <functional>
#include <string>
#include <vector>

namespace yurba
{
	namespace native
	{
		namespace toast
		{
			struct button
			{
					std::string id;
					std::string label;
			};

			struct options
			{
					std::string title;
					std::string body;
					std::vector<button> buttons;
					bool silent = false;
					std::string tag; // a later notification with the same tag replaces this one
			};

			// Windows shows toasts only for an AppUserModelID with a Start menu shortcut; this writes one if missing.
			bool prepare(const std::string& aumid, const std::string& app_name);

			// on_action gets the button's id, "" for the notification itself; both callbacks run on a thread of Windows
			bool show(const options& o, std::function<void(const std::string&)> on_action,
			          std::function<void(const std::string&)> on_dismiss);

			bool available();

			void clear_history();
			bool uninstall_shortcut(const std::string& app_name);
		} // namespace toast
	} // namespace native
} // namespace yurba
