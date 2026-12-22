#include "pack.h"
#include "util.h"
#include <windows.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <zlib.h>

namespace yurba
{
	namespace native
	{
		namespace pack
		{
			namespace
			{
				const char magic[4] = {'Y', 'N', 'P', 'K'};
				const uint32_t version = 1;
				const uint32_t flag_deflate = 1;
				// deflate can't expand data more than about 1032 times
				const uint64_t max_deflate_ratio = 1032;

				template<class T>
				bool get(const unsigned char*& p, const unsigned char* end, T& v)
				{
					if((size_t) (end - p) < sizeof(T)) return false;
					memcpy(&v, p, sizeof(T));
					p += sizeof(T);
					return true;
				}

				template<class T>
				void put(std::string& out, T v)
				{
					out.append((const char*) &v, sizeof(T));
				}

				bool stored_as_is(const std::string& path)
				{
					size_t dot = path.find_last_of('.');
					std::string ext = dot == std::string::npos ? std::string() : util::lower(path.substr(dot));
					static const char* kept[] = {".png", ".jpg",  ".jpeg", ".gif", ".webp", ".avif", ".woff", ".woff2", ".mp3", ".mp4",
					                             ".ogg", ".webm", ".zip",  ".gz",  ".br",   ".m4a",  ".aac",  ".flac",  ".jxl"};

					for(const char* k : kept)
					{
						if(ext == k) return true;
					}

					return false;
				}

				void walk(const std::wstring& root, const std::wstring& rel, std::vector<std::wstring>& out)
				{
					WIN32_FIND_DATAW fd;
					std::wstring pattern = root + L"\\" + (rel.empty() ? L"" : rel + L"\\") + L"*";
					HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
					if(h == INVALID_HANDLE_VALUE) return;

					do
					{
						std::wstring name = fd.cFileName;
						if(name == L"." || name == L"..") continue;
						if(name[0] == L'.' || (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;

						std::wstring path = rel.empty() ? name : rel + L"\\" + name;

						if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
							walk(root, path, out);
						else
							out.push_back(path);
					} while(FindNextFileW(h, &fd));

					FindClose(h);
				}
			} // namespace

			bool reader::open(const void* data, size_t size)
			{
				m_entries.clear();

				const unsigned char* p = (const unsigned char*) data;
				const unsigned char* end = p + size;

				if(size < 12 || memcmp(p, magic, 4)) return false;

				p += 4;
				uint32_t ver = 0;
				uint32_t count = 0;
				if(!get(p, end, ver) || ver != version || !get(p, end, count)) return false;

				std::map<std::string, entry> entries;
				for(uint32_t i = 0; i < count; i++)
				{
					uint32_t len = 0;
					if(!get(p, end, len) || (size_t) (end - p) < len) return false;
					std::string path((const char*) p, len);
					p += len;

					entry e;
					if(!get(p, end, e.flags) || !get(p, end, e.offset) || !get(p, end, e.stored) || !get(p, end, e.size)) return false;

					entries[path] = e;
				}

				m_data = p;
				m_data_size = (size_t) (end - p);

				for(const auto& kv : entries)
				{
					if(kv.second.offset > m_data_size || kv.second.stored > m_data_size - kv.second.offset) return false;
				}

				m_entries = std::move(entries);
				return true;
			}

			bool reader::read(const std::string& path, std::string& out) const
			{
				auto it = m_entries.find(path);
				if(it == m_entries.end()) return false;

				const entry& e = it->second;
				const unsigned char* src = m_data + e.offset;

				if(!(e.flags & flag_deflate))
				{
					out.assign((const char*) src, (size_t) e.stored);
					return true;
				}

				// untrusted size: bounded, and it must fit zlib's uLong
				if(e.size > ULONG_MAX || e.size / max_deflate_ratio > e.stored) return false;

				out.resize((size_t) e.size);
				uLongf len = (uLongf) e.size;

				if(uncompress((Bytef*) &out[0], &len, src, (uLong) e.stored) != Z_OK || len != e.size)
				{
					out.clear();
					return false;
				}

				return true;
			}

			std::vector<std::string> reader::paths() const
			{
				std::vector<std::string> out;

				for(const auto& kv : m_entries)
					out.push_back(kv.first);
				return out;
			}

			bool pack_folder(const std::wstring& dir, std::string& out, std::string& error, size_t* files)
			{
				DWORD attr = GetFileAttributesW(dir.c_str());
				if(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
				{
					error = "not a folder: " + util::narrow(dir);
					return false;
				}

				std::vector<std::wstring> list;
				walk(dir, L"", list);
				std::sort(list.begin(), list.end());

				struct item
				{
						std::string path;
						std::string data;
						uint32_t flags = 0;
						uint64_t size = 0;
				};

				std::vector<item> items;
				for(const auto& rel : list)
				{
					item it;
					it.path = util::narrow(rel);
					std::replace(it.path.begin(), it.path.end(), '\\', '/');

					std::string raw;
					if(!util::read_file(dir + L"\\" + rel, raw))
					{
						error = "can't read " + it.path;
						return false;
					}

					it.size = raw.size();

					if(!stored_as_is(it.path) && raw.size() > 64)
					{
						uLongf len = compressBound((uLong) raw.size());
						std::string z(len, '\0');
						if(compress2((Bytef*) &z[0], &len, (const Bytef*) raw.data(), (uLong) raw.size(), 9) == Z_OK && len < raw.size())
						{
							z.resize(len);
							it.data = std::move(z);
							it.flags = flag_deflate;
						}
					}

					if(!it.flags) it.data = std::move(raw);
					items.push_back(std::move(it));
				}

				out.clear();
				out.append(magic, 4);
				put<uint32_t>(out, version);
				put<uint32_t>(out, (uint32_t) items.size());

				uint64_t offset = 0;
				for(const auto& it : items)
				{
					put<uint32_t>(out, (uint32_t) it.path.size());
					out += it.path;
					put<uint32_t>(out, it.flags);
					put<uint64_t>(out, offset);
					put<uint64_t>(out, it.data.size());
					put<uint64_t>(out, it.size);
					offset += it.data.size();
				}

				for(const auto& it : items)
					out += it.data;

				if(files) *files = items.size();
				return true;
			}

			bool write_to_exe(const std::wstring& exe, const std::string& data, std::string& error)
			{
				HANDLE h = BeginUpdateResourceW(exe.c_str(), FALSE);
				if(!h)
				{
					error = "can't open " + util::narrow(exe) + ": " + util::win_error(GetLastError());
					return false;
				}

				if(!UpdateResourceW(h, MAKEINTRESOURCEW(10) /* RT_RCDATA */, L"YURBA_NATIVE_UI", MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
				                    (void*) data.data(), (DWORD) data.size()))
				{
					error = "can't write the resource: " + util::win_error(GetLastError());
					EndUpdateResourceW(h, TRUE);
					return false;
				}

				if(!EndUpdateResourceW(h, FALSE))
				{
					error = "can't save " + util::narrow(exe) + ": " + util::win_error(GetLastError());
					return false;
				}

				return true;
			}
		} // namespace pack
	} // namespace native
} // namespace yurba
