#pragma once

// Little endian: "YNPK", u32 version, u32 count, count entries, then the data. An entry: u32 path length, UTF-8 path
// with '/', u32 flags (1: deflated), u64 offset into the data, u64 stored size, u64 size.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace yurba
{
	namespace native
	{
		namespace pack
		{
			// doesn't copy the data: it must outlive the reader
			class reader
			{
				public:
					bool open(const void* data, size_t size);

					bool has(const std::string& path) const { return m_entries.contains(path); }

					bool read(const std::string& path, std::string& out) const;
					std::vector<std::string> paths() const;

					bool empty() const { return m_entries.empty(); }

				private:
					struct entry
					{
							uint32_t flags = 0;
							uint64_t offset = 0;
							uint64_t stored = 0;
							uint64_t size = 0;
					};

					const unsigned char* m_data = nullptr;
					size_t m_data_size = 0;
					std::map<std::string, entry> m_entries;
			};

			// skips dot files and hidden files
			bool pack_folder(const std::wstring& dir, std::string& out, std::string& error, size_t* files = nullptr);
			// the exe must not be running
			bool write_to_exe(const std::wstring& exe, const std::string& data, std::string& error);
		} // namespace pack
	} // namespace native
} // namespace yurba
