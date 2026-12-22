#include "native_impl.h"
#include "modules_internal.h"
#include <commdlg.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>

#pragma comment(                                                                                                                           \
	linker,                                                                                                                                \
	"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace yurba
{
	namespace native
	{
		namespace
		{
			std::wstring filter_spec(const json& f)
			{
				std::wstring spec;
				for(const auto& e : f["extensions"].items())
				{
					std::string ext = e.str();
					if(ext.empty()) continue;

					if(!spec.empty()) spec += L";";
					spec += ext == "*" ? L"*.*" : L"*." + util::widen(ext[0] == '.' ? ext.substr(1) : ext);
				}

				return spec.empty() ? L"*.*" : spec;
			}

			void set_filters(IFileDialog* d, const json& filters)
			{
				if(!filters.is_array() || !filters.size()) return;

				std::vector<std::wstring> names;
				std::vector<std::wstring> specs;

				for(const auto& f : filters.items())
				{
					specs.push_back(filter_spec(f));
					names.push_back(util::widen(f["name"].str("Files")));
				}

				std::vector<COMDLG_FILTERSPEC> list;
				for(size_t i = 0; i < specs.size(); i++)
					list.push_back({names[i].c_str(), specs[i].c_str()});

				d->SetFileTypes((UINT) list.size(), list.data());
			}

			std::wstring item_path(IShellItem* it)
			{
				PWSTR p = nullptr;
				std::wstring out;

				if(SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) out = p;
				if(p) CoTaskMemFree(p);
				return out;
			}

			void set_default_path(IFileDialog* d, const json& opts, bool save)
			{
				std::string def = opts["defaultPath"].str();
				if(def.empty()) return;

				std::wstring p = util::widen(def);
				std::replace(p.begin(), p.end(), L'/', L'\\');

				DWORD attr = GetFileAttributesW(p.c_str());
				std::wstring folder = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) ? p : parent_of(p);

				if(!folder.empty())
				{
					IShellItem* f = nullptr;
					if(SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&f))))
					{
						d->SetFolder(f);
						f->Release();
					}
				}

				if(save || !(attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)))
				{
					size_t slash = p.find_last_of(L'\\');
					std::wstring name = slash == std::wstring::npos ? p : p.substr(slash + 1);

					if(!name.empty()) d->SetFileName(name.c_str());
				}
			}
		} // namespace

		json file_dialog(app::impl* a, HWND owner, const json& opts, bool save)
		{
			modal_scope modal(a);

			IFileDialog* d = nullptr;
			HRESULT hr = save ? CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS((IFileSaveDialog**) &d))
			                  : CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS((IFileOpenDialog**) &d));
			if(FAILED(hr) || !d) throw error("the file dialog is not available");

			DWORD flags = 0;
			d->GetOptions(&flags);
			flags |= FOS_FORCEFILESYSTEM;

			bool folder = !save && opts["folder"].boolean();
			bool multiple = !save && opts["multiple"].boolean();

			if(folder) flags |= FOS_PICKFOLDERS;
			if(multiple) flags |= FOS_ALLOWMULTISELECT;
			if(save) flags |= FOS_OVERWRITEPROMPT;
			d->SetOptions(flags);

			if(opts["title"].is_string()) d->SetTitle(util::widen(opts["title"].str()).c_str());
			if(opts["buttonLabel"].is_string()) d->SetOkButtonLabel(util::widen(opts["buttonLabel"].str()).c_str());
			if(!folder) set_filters(d, opts["filters"]);

			std::wstring def_ext;
			if(save && opts["filters"].size())
			{
				std::string e = opts["filters"][0]["extensions"][0].str();
				if(!e.empty() && e != "*") def_ext = util::widen(e[0] == '.' ? e.substr(1) : e);
				if(!def_ext.empty()) d->SetDefaultExtension(def_ext.c_str());
			}

			set_default_path(d, opts, save);

			json result;
			if(SUCCEEDED(d->Show(owner)))
			{
				if(multiple)
				{
					IShellItemArray* items = nullptr;
					if(SUCCEEDED(((IFileOpenDialog*) d)->GetResults(&items)) && items)
					{
						DWORD n = 0;
						items->GetCount(&n);
						result = json::array();

						for(DWORD i = 0; i < n; i++)
						{
							IShellItem* it = nullptr;
							if(SUCCEEDED(items->GetItemAt(i, &it)) && it)
							{
								result.push_back(util::narrow(item_path(it)));
								it->Release();
							}
						}
						items->Release();
					}
				}
				else
				{
					IShellItem* it = nullptr;
					if(SUCCEEDED(d->GetResult(&it)) && it)
					{
						result = util::narrow(item_path(it));
						it->Release();
					}
				}
			}

			d->Release();
			return result;
		}

		json message_box(app::impl* a, HWND owner, const json& opts)
		{
			modal_scope modal(a);

			std::wstring title = util::widen(opts["title"].str(a->opt.name));
			std::wstring text = util::widen(opts["message"].str());
			std::wstring detail = util::widen(opts["detail"].str());
			std::string type = opts["type"].str("info");

			std::vector<std::wstring> labels;
			for(const auto& b : opts["buttons"].items())
				labels.push_back(util::widen(b.str()));
			if(labels.empty()) labels.push_back(L"OK");

			PCWSTR icon = type == "error"     ? TD_ERROR_ICON
			              : type == "warning" ? TD_WARNING_ICON
			              : type == "none"    ? nullptr
			                                  : TD_INFORMATION_ICON;

			// TaskDialogIndirect exists only in comctl32 6
			using task_dialog_fn = HRESULT(WINAPI*)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);
			static task_dialog_fn task_dialog = (task_dialog_fn) GetProcAddress(LoadLibraryW(L"comctl32.dll"), "TaskDialogIndirect");

			if(task_dialog)
			{
				std::vector<TASKDIALOG_BUTTON> buttons;
				for(size_t i = 0; i < labels.size(); i++)
					buttons.push_back({(int) (100 + i), labels[i].c_str()});

				TASKDIALOGCONFIG c{sizeof(c)};
				c.hwndParent = owner;
				c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
				c.pszWindowTitle = title.c_str();
				c.pszMainIcon = icon;
				c.pszMainInstruction = text.c_str();
				c.pszContent = detail.empty() ? nullptr : detail.c_str();
				c.cButtons = (UINT) buttons.size();
				c.pButtons = buttons.data();
				c.nDefaultButton = 100 + opts["defaultButton"].integer(0);

				int pressed = 0;
				if(SUCCEEDED(task_dialog(&c, &pressed, nullptr, nullptr))) return pressed >= 100 ? pressed - 100 : -1;
			}

			std::wstring body = detail.empty() ? text : text + L"\n\n" + detail;
			UINT kind = labels.size() >= 2 ? MB_OKCANCEL : MB_OK;
			UINT ic = type == "error" ? MB_ICONERROR : type == "warning" ? MB_ICONWARNING : type == "none" ? 0 : MB_ICONINFORMATION;

			int r = MessageBoxW(owner, body.c_str(), title.c_str(), kind | ic);

			return r == IDOK ? 0 : r == IDCANCEL ? (labels.size() >= 2 ? 1 : -1) : -1;
		}

		// in the language of Windows
		static std::string by_language(const char* en, const char* ru, const char* uk)
		{
			switch(PRIMARYLANGID(GetUserDefaultUILanguage()))
			{
			case LANG_RUSSIAN:
				return ru;
			case LANG_UKRAINIAN:
				return uk;
			default:
				return en;
			}
		}

		std::vector<std::string> choose_files_dialog(app::impl* a, HWND owner, const embed::file_request& r)
		{
			json opts = json::object();
			opts["multiple"] = r.multiple;
			opts["folder"] = r.directory;
			opts["title"] = r.directory  ? by_language("Choose a folder", "Выберите папку", "Виберіть папку")
			                : r.multiple ? by_language("Choose files", "Выберите файлы", "Виберіть файли")
			                             : by_language("Choose a file", "Выберите файл", "Виберіть файл");

			if(!r.patterns.empty())
			{
				json exts = json::array();
				size_t start = 0;

				while(start < r.patterns.size())
				{
					size_t end = r.patterns.find(';', start);
					std::string p = r.patterns.substr(start, end == std::string::npos ? std::string::npos : end - start);
					start = end == std::string::npos ? r.patterns.size() : end + 1;

					if(p.size() > 2 && p.starts_with("*.")) exts.push_back(p.substr(2));
				}

				opts["filters"] =
					json::array({json::object({{"name", by_language("Matching files", "Подходящие файлы", "Відповідні файли")}, {"extensions", exts}}),
				                 json::object({{"name", by_language("All files", "Все файлы", "Усі файли")}, {"extensions", json::array({std::string("*")})}})});
			}

			std::vector<std::string> out;
			try
			{
				json res = file_dialog(a, owner, opts, false);

				if(res.is_array())
				{
					for(const auto& p : res.items())
						out.push_back(p.str());
				}
				else if(res.is_string())
					out.push_back(res.str());
			}
			catch(const std::exception& e)
			{
				a->log(3, e.what());
			}

			return out;
		}
	} // namespace native
} // namespace yurba
