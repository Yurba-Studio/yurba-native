#include "util.h"
#include <yurba/html/codec.h>
#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <algorithm>
#include <cctype>

namespace yurba
{
	namespace native
	{
		namespace util
		{
			bool parse_accelerator(const std::string& key, unsigned char& fvirt, unsigned short& vk)
			{
				fvirt = FVIRTKEY;
				vk = 0;

				std::string rest = key;

				for(;;)
				{
					size_t plus = rest.find('+');
					// a lone "+" is the key itself, not a separator
					if(plus == std::string::npos || plus + 1 >= rest.size()) break;

					std::string part = lower(rest.substr(0, plus));
					rest = rest.substr(plus + 1);

					while(!part.empty() && part.back() == ' ')
						part.pop_back();
					while(!rest.empty() && rest.front() == ' ')
						rest.erase(rest.begin());

					if(part == "ctrl" || part == "control" || part == "ctl")
						fvirt |= FCONTROL;
					else if(part == "shift")
						fvirt |= FSHIFT;
					else if(part == "alt" || part == "option")
						fvirt |= FALT;
					else
						return false;
				}

				std::string name = lower(rest);
				if(name.size() == 1)
				{
					char c = name[0];
					if(c >= 'a' && c <= 'z')
					{
						vk = (unsigned short) ('A' + (c - 'a'));
					}
					else if(c >= '0' && c <= '9')
					{
						vk = (unsigned short) c;
					}
					else
					{
						static const std::pair<char, unsigned short> punct[] = {
							{'+', VK_OEM_PLUS},   {'=', VK_OEM_PLUS}, {'-', VK_OEM_MINUS}, {',', VK_OEM_COMMA},
							{'.', VK_OEM_PERIOD}, {'/', VK_OEM_2},    {';', VK_OEM_1},     {'\'', VK_OEM_7},
							{'[', VK_OEM_4},      {']', VK_OEM_6},    {'\\', VK_OEM_5},    {'`', VK_OEM_3}};

						for(const auto& p : punct)
							if(p.first == c) vk = p.second;
					}
				}
				else if(name.size() >= 2 && name[0] == 'f' && isdigit((unsigned char) name[1]))
				{
					int n = atoi(name.c_str() + 1);
					if(n >= 1 && n <= 24) vk = (unsigned short) (VK_F1 + n - 1);
				}
				else
				{
					static const std::pair<const char*, unsigned short> names[] = {
						{"enter", VK_RETURN},    {"return", VK_RETURN},    {"esc", VK_ESCAPE},     {"escape", VK_ESCAPE},
						{"space", VK_SPACE},     {"tab", VK_TAB},          {"backspace", VK_BACK}, {"delete", VK_DELETE},
						{"del", VK_DELETE},      {"insert", VK_INSERT},    {"home", VK_HOME},      {"end", VK_END},
						{"pageup", VK_PRIOR},    {"pagedown", VK_NEXT},    {"up", VK_UP},          {"down", VK_DOWN},
						{"left", VK_LEFT},       {"right", VK_RIGHT},      {"plus", VK_OEM_PLUS},  {"minus", VK_OEM_MINUS},
						{"comma", VK_OEM_COMMA}, {"period", VK_OEM_PERIOD}};

					for(const auto& p : names)
						if(name == p.first) vk = p.second;
				}

				return vk != 0;
			}

			std::wstring widen(const std::string& s)
			{
				return html::codec::utf8_to_wide(s);
			}

			std::string narrow(const std::wstring& w)
			{
				return html::codec::wide_to_utf8(w);
			}

			std::string win_error(unsigned long code)
			{
				wchar_t* buf = nullptr;
				FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code,
				               0, (LPWSTR) &buf, 0, nullptr);

				std::wstring text = buf ? buf : L"";
				if(buf) LocalFree(buf);

				while(!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L'.' || text.back() == L' '))
					text.pop_back();

				if(text.empty()) text = L"error " + std::to_wstring(code);
				return narrow(text);
			}

			bool read_file(const std::wstring& path, std::string& out)
			{
				HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
				                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
				if(h == INVALID_HANDLE_VALUE) return false;

				LARGE_INTEGER size;
				bool ok = GetFileSizeEx(h, &size) != FALSE;

				if(ok)
				{
					out.resize((size_t) size.QuadPart);
					size_t done = 0;
					while(done < out.size())
					{
						DWORD chunk = (DWORD) std::min<size_t>(out.size() - done, 1u << 30);
						DWORD got = 0;

						if(!ReadFile(h, &out[done], chunk, &got, nullptr) || !got)
						{
							ok = false;
							break;
						}
						done += got;
					}

					out.resize(done);
				}

				DWORD err = GetLastError();
				CloseHandle(h);
				SetLastError(err);
				return ok;
			}

			bool write_file_atomic(const std::wstring& path, const std::string& data)
			{
				std::wstring tmp = path + L".tmp" + std::to_wstring(GetCurrentProcessId());
				HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if(h == INVALID_HANDLE_VALUE) return false;

				size_t done = 0;
				bool ok = true;

				while(done < data.size())
				{
					DWORD chunk = (DWORD) std::min<size_t>(data.size() - done, 1u << 30);
					DWORD wrote = 0;

					if(!WriteFile(h, data.data() + done, chunk, &wrote, nullptr) || !wrote)
					{
						ok = false;
						break;
					}
					done += wrote;
				}

				if(ok) ok = FlushFileBuffers(h) != FALSE;

				DWORD err = GetLastError();
				CloseHandle(h);

				if(ok && !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
				{
					err = GetLastError();
					ok = false;
				}

				if(!ok) DeleteFileW(tmp.c_str());
				SetLastError(err);
				return ok;
			}

			bool make_dirs(const std::wstring& path)
			{
				if(path.empty()) return false;

				DWORD attr = GetFileAttributesW(path.c_str());
				if(attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;

				size_t slash = path.find_last_of(L"\\/");
				if(slash != std::wstring::npos && slash > 0 && path[slash - 1] != L':' && !make_dirs(path.substr(0, slash))) return false;

				return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
			}

			std::string lower(std::string s)
			{
				return html::codec::ascii_lower(s);
			}

			bool starts_with(const std::string& s, const std::string& prefix)
			{
				return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
			}

			std::string url_decode(const std::string& s)
			{
				return html::codec::percent_decode(s);
			}

			// text types say they are UTF-8: the application's files are
			std::string mime_of(const std::string& path)
			{
				const char* mime = html::codec::mime_of_extension(path.substr(path.find_last_of("/\\") + 1));
				if(!mime) return "application/octet-stream";

				std::string type = mime;
				if(type.starts_with("text/") || type == "application/json" || type == "application/javascript") type += "; charset=utf-8";

				return type;
			}

			std::wstring known_folder(const std::string& name)
			{
				if(name == "temp")
				{
					wchar_t buf[MAX_PATH + 1];
					DWORD n = GetTempPathW(MAX_PATH + 1, buf);

					std::wstring t(buf, n);

					while(!t.empty() && (t.back() == L'\\' || t.back() == L'/'))
						t.pop_back();

					return t;
				}

				const KNOWNFOLDERID* id = nullptr;

				if(name == "data")
					id = &FOLDERID_RoamingAppData;
				else if(name == "local")
					id = &FOLDERID_LocalAppData;
				else if(name == "documents")
					id = &FOLDERID_Documents;
				else if(name == "downloads")
					id = &FOLDERID_Downloads;
				else if(name == "desktop")
					id = &FOLDERID_Desktop;
				else if(name == "pictures")
					id = &FOLDERID_Pictures;
				else if(name == "music")
					id = &FOLDERID_Music;
				else if(name == "videos")
					id = &FOLDERID_Videos;
				else if(name == "home")
					id = &FOLDERID_Profile;

				if(!id) return std::wstring();

				PWSTR p = nullptr;
				std::wstring out;

				if(SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_CREATE, nullptr, &p)) && p) out = p;
				if(p) CoTaskMemFree(p);

				return out;
			}

			std::wstring exe_path()
			{
				std::wstring buf(MAX_PATH, L'\0');

				for(;;)
				{
					DWORD n = GetModuleFileNameW(nullptr, &buf[0], (DWORD) buf.size());

					if(n < buf.size())
					{
						buf.resize(n);
						return buf;
					}

					buf.resize(buf.size() * 2);
				}
			}

			std::wstring safe_name(const std::string& name)
			{
				std::wstring w = widen(name);

				for(wchar_t& c : w)
				{
					if(c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
				}

				while(!w.empty() && (w.back() == L'.' || w.back() == L' '))
					w.pop_back();

				return w.empty() ? L"YurbaNative" : w;
			}
		} // namespace util
	} // namespace native
} // namespace yurba
