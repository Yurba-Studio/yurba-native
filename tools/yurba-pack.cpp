#include "../src/pack.h"
#include "../src/util.h"
#include <windows.h>
#include <cstdio>
#include <string>

using namespace yurba::native;

static int usage()
{
	fwprintf(stderr, L"usage:\n"
	                 L"  yurba-pack <ui-folder> <out.ynpk>\n"
	                 L"  yurba-pack <ui-folder> --exe <app.exe>\n"
	                 L"  yurba-pack --list <file.ynpk | app.exe>\n");
	return 2;
}

static int list(const std::wstring& path)
{
	std::string data;
	if(path.size() > 4 && _wcsicmp(path.c_str() + path.size() - 4, L".exe") == 0)
	{
		HMODULE m = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
		HRSRC r = m ? FindResourceW(m, L"YURBA_NATIVE_UI", MAKEINTRESOURCEW(10)) : nullptr;
		HGLOBAL g = r ? LoadResource(m, r) : nullptr;

		if(!g)
		{
			fwprintf(stderr, L"%ls has no packed UI\n", path.c_str());
			if(m) FreeLibrary(m);
			return 1;
		}

		data.assign((const char*) LockResource(g), SizeofResource(m, r));
		FreeLibrary(m);
	}
	else if(!util::read_file(path, data))
	{
		fwprintf(stderr, L"can't read %ls\n", path.c_str());
		return 1;
	}

	pack::reader rd;
	if(!rd.open(data.data(), data.size()))
	{
		fwprintf(stderr, L"not a YurbaNative pack\n");
		return 1;
	}

	for(const auto& p : rd.paths())
	{
		std::string body;
		rd.read(p, body);
		printf("%10zu  %s\n", body.size(), p.c_str());
	}

	return 0;
}

int wmain(int argc, wchar_t** argv)
{
	SetConsoleOutputCP(CP_UTF8);

	if(argc == 3 && std::wstring(argv[1]) == L"--list") return list(argv[2]);
	if(argc != 3 && !(argc == 4 && std::wstring(argv[2]) == L"--exe")) return usage();
	std::string data;
	std::string error;

	size_t files = 0;

	if(!pack::pack_folder(argv[1], data, error, &files))
	{
		fprintf(stderr, "yurba-pack: %s\n", error.c_str());
		return 1;
	}

	if(argc == 4)
	{
		if(!pack::write_to_exe(argv[3], data, error))
		{
			fprintf(stderr, "yurba-pack: %s\n", error.c_str());
			return 1;
		}

		fwprintf(stderr, L"yurba-pack: %zu files, %zu bytes into %ls\n", files, data.size(), argv[3]);
		return 0;
	}

	std::wstring out = argv[2];
	size_t slash = out.find_last_of(L"\\/");
	if(slash != std::wstring::npos) util::make_dirs(out.substr(0, slash));

	if(!util::write_file_atomic(out, data))
	{
		fwprintf(stderr, L"yurba-pack: can't write %ls\n", out.c_str());
		return 1;
	}

	return 0;
}
