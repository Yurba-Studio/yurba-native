#pragma once

#include <string>
#include <vector>

namespace yurba
{
	namespace native
	{
		namespace util
		{
			std::wstring widen(const std::string& s);
			std::string narrow(const std::wstring& w);
			std::string win_error(unsigned long code);

			bool read_file(const std::wstring& path, std::string& out);
			// a crash leaves the old or the new file, never half of one
			bool write_file_atomic(const std::wstring& path, const std::string& data);
			bool make_dirs(const std::wstring& path);

			// "https://app.localhost:8080/a/b?c" -> "https://app.localhost:8080"
			std::string origin_of(const std::string& url);
			std::string lower(std::string s);
			bool starts_with(const std::string& s, const std::string& prefix);
			std::string url_decode(const std::string& s);
			std::string mime_of(const std::string& path);
			// data (roaming), local, documents, downloads, desktop, pictures, music, videos, home, temp
			std::wstring known_folder(const std::string& name);
			std::wstring exe_path();
			std::wstring safe_name(const std::string& name);

			// "Ctrl+Shift+S" -> fvirt and vk; false for Win/Cmd keys, which Win32 accelerators lack
			bool parse_accelerator(const std::string& key, unsigned char& fvirt, unsigned short& vk);
		} // namespace util
	} // namespace native
} // namespace yurba
