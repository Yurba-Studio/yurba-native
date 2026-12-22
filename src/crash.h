#pragma once
#include <string>

namespace yurba
{
	namespace native
	{
		namespace crash
		{
			// call as early as possible; a second call is ignored
			void install(const std::wstring& dir, const std::string& name, int keep = 20);
			std::wstring last_report();
			std::wstring report_dir();
			// the newest report found at install()
			std::wstring previous_report();
		} // namespace crash
	} // namespace native
} // namespace yurba
