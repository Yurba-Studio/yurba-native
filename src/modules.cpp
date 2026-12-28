#include "native_impl.h"
#include "modules_internal.h"
#include "crash.h"
#include "toast.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>

namespace yurba
{
	namespace native
	{
		std::wstring parent_of(const std::wstring& p)
		{
			size_t slash = p.find_last_of(L"\\/");
			return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
		}

		namespace
		{
			[[noreturn]] void fail(const std::string& what, const std::wstring& path, DWORD code = GetLastError())
			{
				throw error(what + " " + util::narrow(path) + ": " + util::win_error(code));
			}

			bool absolute(const std::wstring& p)
			{
				bool drive = p.size() >= 3 && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/');
				bool unc = p.compare(0, 2, L"\\\\") == 0;

				return drive || unc;
			}

			// relative paths are in the app's data folder
			std::wstring path_of(app::impl* a, const json& v)
			{
				if(!v.is_string() || v.str().empty()) throw error("a path must be a non-empty string");

				std::wstring p = util::widen(v.str());
				std::replace(p.begin(), p.end(), L'/', L'\\');
				if(!absolute(p)) p = a->data_dir + L"\\" + p;

				wchar_t full[32768];
				DWORD n = GetFullPathNameW(p.c_str(), 32768, full, nullptr);
				if(n && n < 32768) p.assign(full, n);

				return p;
			}

			// signed: a time before 1970 must not wrap around
			double ms_of(const FILETIME& ft)
			{
				ULARGE_INTEGER u;
				u.LowPart = ft.dwLowDateTime;
				u.HighPart = ft.dwHighDateTime;

				return (double) (((long long) u.QuadPart - 116444736000000000LL) / 10000LL);
			}

			json stat_json(const WIN32_FILE_ATTRIBUTE_DATA& d)
			{
				bool dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

				return json::object({{"size", dir ? 0.0 : (double) (((uint64_t) d.nFileSizeHigh << 32) | d.nFileSizeLow)},
				                     {"mtime", ms_of(d.ftLastWriteTime)},
				                     {"ctime", ms_of(d.ftCreationTime)},
				                     {"dir", dir},
				                     {"file", !dir},
				                     {"hidden", (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0},
				                     {"readonly", (d.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0}});
			}

			bool remove_tree(const std::wstring& p)
			{
				DWORD attr = GetFileAttributesW(p.c_str());
				if(attr == INVALID_FILE_ATTRIBUTES) return false;
				if(!(attr & FILE_ATTRIBUTE_DIRECTORY) || (attr & FILE_ATTRIBUTE_REPARSE_POINT))
				{
					if(attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p.c_str(), attr & ~FILE_ATTRIBUTE_READONLY);
					return (attr & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(p.c_str()) != FALSE : DeleteFileW(p.c_str()) != FALSE;
				}

				WIN32_FIND_DATAW fd;
				HANDLE h = FindFirstFileW((p + L"\\*").c_str(), &fd);

				if(h != INVALID_HANDLE_VALUE)
				{
					do
					{
						std::wstring n = fd.cFileName;
						if(n == L"." || n == L"..") continue;

						if(!remove_tree(p + L"\\" + n))
						{
							DWORD e = GetLastError();
							FindClose(h);
							SetLastError(e);
							return false;
						}
					} while(FindNextFileW(h, &fd));
					FindClose(h);
				}

				return RemoveDirectoryW(p.c_str()) != FALSE;
			}

			// runs fn outside update(): dialogs and menus run their own loops
			void later(context& ctx, app::impl* a, std::function<json()> fn)
			{
				reply r = ctx.defer();

				a->self->post(
					[r, fn]
					{
						try
						{
							r.resolve(fn());
						}
						catch(const std::exception& e)
						{
							r.reject(e.what());
						}
					});
			}

			window& alive(app::impl* a, int id)
			{
				window* w = a->find(id);
				if(!w) throw error("the window is closed");

				return *w;
			}

			void load_store(app::impl* a)
			{
				if(a->store_loaded) return;

				a->store_loaded = true;

				std::string text;
				if(util::read_file(a->data_dir + L"\\store.json", text)) a->store = json::parse(text);
				if(!a->store.is_object()) a->store = json::object();
			}

			void save_store(app::impl* a)
			{
				if(!util::write_file_atomic(a->data_dir + L"\\store.json", a->store.dump()))
					fail("can't write", a->data_dir + L"\\store.json");
			}

			void register_app(app& ap, app::impl* a)
			{
				ap.expose("app.info",
				          [a](const json&)
				          {
							  json paths = json::object();
							  for(const char* name : {"documents", "downloads", "desktop", "pictures", "music", "videos", "home", "temp"})
							  {
								  paths[name] = util::narrow(util::known_folder(name));
							  }

							  paths["data"] = util::narrow(a->data_dir);
							  paths["exe"] = util::narrow(util::exe_path());
							  if(!a->ui_dir.empty()) paths["ui"] = util::narrow(a->ui_dir);

							  std::string version;
							  std::wstring exe = util::exe_path();
							  DWORD dummy = 0;
							  DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &dummy);

							  if(size)
							  {
								  std::vector<char> buf(size);
								  VS_FIXEDFILEINFO* fi = nullptr;
								  UINT len = 0;

								  if(GetFileVersionInfoW(exe.c_str(), 0, size, buf.data()) &&
						             VerQueryValueW(buf.data(), L"\\", (void**) &fi, &len) && fi)
								  {
									  version = std::to_string(HIWORD(fi->dwFileVersionMS)) + "." +
							                    std::to_string(LOWORD(fi->dwFileVersionMS)) + "." +
							                    std::to_string(HIWORD(fi->dwFileVersionLS));
								  }
							  }

							  if(!crash::report_dir().empty()) paths["crashes"] = util::narrow(crash::report_dir());

							  json info = json::object({{"name", a->opt.name},
					                                    {"id", a->opt.id},
					                                    {"version", version},
					                                    {"args", json(a->args)},
					                                    {"dev", a->dev},
					                                    {"platform", "windows"},
					                                    {"paths", paths}});

							  if(!crash::previous_report().empty()) info["crashReport"] = util::narrow(crash::previous_report());

							  return info;
						  });
				ap.expose("app.quit", [a](const json& args) { a->self->quit(args[0].integer(0)); });
				ap.expose("app.setAccelerators", [a](const json& args) { a->self->set_accelerators(args[0]); });
				ap.expose("app.clearAccelerators", [a] { a->self->clear_accelerators(); });
				ap.expose("app.openWindow",
				          [a](const json& args)
				          {
							  window& w = a->self->open(window_options_from(args[0], a->window_defaults()));
							  return w.id();
						  });
				ap.expose("app.emit",
				          [a](const json& args)
				          {
							  if(!args[0].is_string()) throw error("app.emit(type, data): type must be a string");

							  a->self->emit(args[0].str(), args[1]);
						  });
			}

			void register_window(app& ap, app::impl* a)
			{
				auto win_action = [a](const char* name, std::function<json(window&, const json&)> fn)
				{
					a->self->expose(std::string("window.") + name,
					                [a, fn](const json& args, context& ctx)
					                {
										int id = ctx.win.id();
										later(ctx, a, [a, id, fn, args] { return fn(alive(a, id), args); });

										return json();
									});
				};
				win_action("minimize",
				           [](window& w, const json&)
				           {
							   w.minimize();
							   return json();
						   });
				win_action("openDevTools", [](window& w, const json&) { return json(w.open_devtools() != nullptr); });
				win_action("closeDevTools",
				           [](window& w, const json&)
				           {
							   w.close_devtools();
							   return json();
						   });
				win_action("maximize",
				           [](window& w, const json&)
				           {
							   w.maximize();
							   return json();
						   });
				win_action("restore",
				           [](window& w, const json&)
				           {
							   w.restore();
							   return json();
						   });
				win_action("toggleMaximize",
				           [](window& w, const json&)
				           {
							   if(w.maximized())
								   w.restore();
							   else
								   w.maximize();

							   return json(w.maximized());
						   });
				win_action("close",
				           [](window& w, const json&)
				           {
							   w.close();
							   return json();
						   });
				win_action("show",
				           [](window& w, const json&)
				           {
							   w.show();
							   return json();
						   });
				win_action("hide",
				           [](window& w, const json&)
				           {
							   w.hide();
							   return json();
						   });
				win_action("focus",
				           [](window& w, const json&)
				           {
							   w.focus();
							   return json();
						   });
				win_action("center",
				           [](window& w, const json&)
				           {
							   w.center();
							   return json();
						   });
				win_action("setFullscreen",
				           [](window& w, const json& args)
				           {
							   w.set_fullscreen(args[0].boolean(true));
							   return json();
						   });
				win_action("setAlwaysOnTop",
				           [](window& w, const json& args)
				           {
							   w.set_always_on_top(args[0].boolean(true));
							   return json();
						   });
				win_action("setSize",
				           [](window& w, const json& args)
				           {
							   if(!args[0].is_number() || !args[1].is_number())
								   throw error("window.setSize(width, height): numbers in CSS pixels");

							   w.set_size(args[0].integer(), args[1].integer());
							   return json();
						   });
				win_action("setControls",
				           [](window& w, const json& args)
				           {
							   if(!args[0].is_bool() && !args[0].is_object())
								   throw error("window.setControls(controls): a boolean or an object");

							   window_controls c = w.internal()->opt.controls;
							   controls_from(args[0], c);
							   w.set_controls(c);
							   return json();
						   });
				ap.expose("window.setTitle", [](const json& args, context& ctx) { ctx.win.set_title(args[0].str()); });
				ap.expose("window.isMaximized", [](const json&, context& ctx) { return ctx.win.maximized(); });
				ap.expose("window.isMinimized", [](const json&, context& ctx) { return ctx.win.minimized(); });
				ap.expose("window.isFullscreen", [](const json&, context& ctx) { return ctx.win.fullscreen(); });
				ap.expose("window.id", [](const json&, context& ctx) { return ctx.win.id(); });
				ap.expose("window.preventClose",
				          [](const json& args, context& ctx) { ctx.win.internal()->prevent_close = args[0].boolean(true); });
			}

			void register_fs(app& ap, app::impl* a)
			{
				ap.expose("fs.readText",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  std::string data;
							  if(!util::read_file(p, data)) fail("can't read", p);

							  if(data.size() >= 3 && (unsigned char) data[0] == 0xEF && (unsigned char) data[1] == 0xBB &&
					             (unsigned char) data[2] == 0xBF)
								  data.erase(0, 3);

							  return data;
						  });
				ap.expose("fs.readBytes",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  std::string data;
							  if(!util::read_file(p, data)) fail("can't read", p);

							  return json::bytes(data);
						  });
				auto write = [a](const json& args, bool text)
				{
					std::wstring p = path_of(a, args[0]);

					if(text && !args[1].is_string()) throw error("fs.writeText(path, text): text must be a string");
					// anything else reads as no bytes and would empty the file
					if(!text && !args[1].is_bytes() && !args[1].is_string())
						throw error("fs.writeBytes(path, data): data must be an ArrayBuffer or a typed array");

					std::string data = text ? args[1].str() : args[1].bytes();

					std::wstring dir = parent_of(p);
					if(!dir.empty()) util::make_dirs(dir);

					if(!util::write_file_atomic(p, data)) fail("can't write", p);
				};
				ap.expose("fs.writeText", [write](const json& args) { write(args, true); });
				ap.expose("fs.writeBytes", [write](const json& args) { write(args, false); });
				ap.expose("fs.appendText",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  if(!args[1].is_string()) throw error("fs.appendText(path, text): text must be a string");

							  std::string data = args[1].str();

							  std::wstring dir = parent_of(p);
							  if(!dir.empty()) util::make_dirs(dir);

							  HANDLE h = CreateFileW(p.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
					                                 FILE_ATTRIBUTE_NORMAL, nullptr);
							  if(h == INVALID_HANDLE_VALUE) fail("can't open", p);

							  DWORD wrote = 0;
							  BOOL ok = WriteFile(h, data.data(), (DWORD) data.size(), &wrote, nullptr);
							  DWORD e = GetLastError();
							  CloseHandle(h);

							  if(!ok) fail("can't write", p, e);
						  });
				ap.expose("fs.exists",
				          [a](const json& args) { return GetFileAttributesW(path_of(a, args[0]).c_str()) != INVALID_FILE_ATTRIBUTES; });
				ap.expose("fs.stat",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);

							  WIN32_FILE_ATTRIBUTE_DATA d;
							  if(!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) fail("can't stat", p);

							  return stat_json(d);
						  });
				ap.expose("fs.list",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);

							  WIN32_FIND_DATAW fd;
							  HANDLE h = FindFirstFileW((p + L"\\*").c_str(), &fd);
							  if(h == INVALID_HANDLE_VALUE) fail("can't list", p);

							  json out = json::array();

							  do
							  {
								  std::wstring n = fd.cFileName;
								  if(n == L"." || n == L"..") continue;

								  WIN32_FILE_ATTRIBUTE_DATA d{fd.dwFileAttributes, fd.ftCreationTime, fd.ftLastAccessTime,
						                                      fd.ftLastWriteTime,  fd.nFileSizeHigh,  fd.nFileSizeLow};

								  json e = stat_json(d);
								  e["name"] = util::narrow(n);
								  out.push_back(e);
							  } while(FindNextFileW(h, &fd));

							  FindClose(h);
							  return out;
						  });
				ap.expose("fs.mkdir",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  if(!util::make_dirs(p)) fail("can't create", p);
						  });
				ap.expose("fs.remove",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  const json& o = args[1];

							  DWORD attr = GetFileAttributesW(p.c_str());
							  if(attr == INVALID_FILE_ATTRIBUTES)
							  {
								  if(o["force"].boolean()) return;
								  fail("can't remove", p);
							  }

							  if(o["trash"].boolean())
							  {
								  // pFrom is a list ending with two NULs
								  std::wstring list = p + L'\0';

								  SHFILEOPSTRUCTW op{};
								  op.wFunc = FO_DELETE;
								  op.pFrom = list.c_str();
								  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;

								  if(SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted)
									  throw error("can't move " + util::narrow(p) + " to the Recycle Bin");

								  return;
							  }

							  bool ok;
							  if(attr & FILE_ATTRIBUTE_DIRECTORY)
								  ok = o["recursive"].boolean() ? remove_tree(p) : RemoveDirectoryW(p.c_str()) != FALSE;
							  else
								  ok = DeleteFileW(p.c_str()) != FALSE;

							  if(!ok) fail("can't remove", p);
						  });
				ap.expose("fs.rename",
				          [a](const json& args)
				          {
							  std::wstring from = path_of(a, args[0]);
							  std::wstring to = path_of(a, args[1]);

							  DWORD flags = MOVEFILE_COPY_ALLOWED | (args[2]["overwrite"].boolean() ? MOVEFILE_REPLACE_EXISTING : 0);

							  if(!MoveFileExW(from.c_str(), to.c_str(), flags)) fail("can't move", from);
						  });
				ap.expose("fs.copy",
				          [a](const json& args)
				          {
							  std::wstring from = path_of(a, args[0]);
							  std::wstring to = path_of(a, args[1]);

							  std::wstring dir = parent_of(to);
							  if(!dir.empty()) util::make_dirs(dir);

							  if(!CopyFileW(from.c_str(), to.c_str(), !args[2]["overwrite"].boolean())) fail("can't copy", from);
						  });
			}

			void register_dialogs(app& ap, app::impl* a)
			{
				ap.expose("dialog.open",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  json opts = args[0];

							  later(ctx, a, [a, id, opts] { return file_dialog(a, (HWND) alive(a, id).hwnd(), opts, false); });
						  });
				ap.expose("dialog.save",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  json opts = args[0];

							  later(ctx, a, [a, id, opts] { return file_dialog(a, (HWND) alive(a, id).hwnd(), opts, true); });
						  });
				ap.expose("dialog.message",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  json opts = args[0].is_string() ? json::object({{"message", args[0]}}) : args[0];

							  later(ctx, a, [a, id, opts] { return message_box(a, (HWND) alive(a, id).hwnd(), opts); });
						  });
				ap.expose(
					"dialog.confirm",
					[a](const json& args, context& ctx)
					{
						int id = ctx.win.id();
						json opts = json::object({{"message", args[0]}, {"type", "warning"}, {"buttons", json::array({"OK", "Cancel"})}});
						if(args[1].is_string()) opts["title"] = args[1];

						later(ctx, a, [a, id, opts] { return json(message_box(a, (HWND) alive(a, id).hwnd(), opts).integer(-1) == 0); });
					});
			}

			void register_clipboard(app& ap, app::impl* a)
			{
				ap.expose("clipboard.readText",
				          [a](const json&)
				          {
							  std::string out;

							  if(!OpenClipboard(a->host)) throw error("the clipboard is busy");

							  if(HANDLE h = GetClipboardData(CF_UNICODETEXT))
							  {
								  if(auto p = (const wchar_t*) GlobalLock(h))
								  {
									  out = util::narrow(p);
									  GlobalUnlock(h);
								  }
							  }

							  CloseClipboard();
							  return out;
						  });
				ap.expose("clipboard.writeText",
				          [a](const json& args)
				          {
							  std::wstring w = util::widen(args[0].str());

							  if(!OpenClipboard(a->host)) throw error("the clipboard is busy");
							  EmptyClipboard();

							  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
							  void* to = h ? GlobalLock(h) : nullptr;
							  bool set = false;
							  if(to)
							  {
								  memcpy(to, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
								  GlobalUnlock(h);
								  set = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
							  }

							  if(h && !set) GlobalFree(h);
							  CloseClipboard();
							  if(!set) throw error("can't write to the clipboard");
						  });
			}

			void register_shell(app& ap, app::impl* a)
			{
				ap.expose("shell.openExternal",
				          [](const json& args)
				          {
							  std::string url = args[0].str();
							  std::string scheme = util::lower(url.substr(0, url.find(':')));

							  if(scheme != "http" && scheme != "https" && scheme != "mailto" && scheme != "tel")
							  {
								  throw error("shell.openExternal opens http, https, mailto and tel links only");
							  }

							  if((INT_PTR) ShellExecuteW(nullptr, L"open", util::widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32)
							  {
								  throw error("can't open " + url);
							  }
						  });
				ap.expose("shell.openPath",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);
							  if((INT_PTR) ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32)
								  fail("can't open", p);
						  });
				ap.expose("shell.showInFolder",
				          [a](const json& args)
				          {
							  std::wstring p = path_of(a, args[0]);

							  PIDLIST_ABSOLUTE pidl = nullptr;
							  if(FAILED(SHParseDisplayName(p.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) fail("can't show", p);

							  HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
							  CoTaskMemFree(pidl);

							  if(FAILED(hr)) throw error("can't show " + util::narrow(p));
						  });
			}

			void register_store(app& ap, app::impl* a)
			{
				ap.expose("store.get",
				          [a](const json& args)
				          {
							  load_store(a);

							  std::string key = args[0].str();
							  return a->store.contains(key) ? a->store[key] : args[1];
						  });
				ap.expose("store.set",
				          [a](const json& args)
				          {
							  if(!args[0].is_string()) throw error("store.set(key, value): key must be a string");

							  load_store(a);

							  if(args[1].is_null())
								  a->store.erase(args[0].str());
							  else
								  a->store[args[0].str()] = args[1];

							  save_store(a);
						  });
				ap.expose("store.remove",
				          [a](const json& args)
				          {
							  load_store(a);
							  a->store.erase(args[0].str());
							  save_store(a);
						  });
				ap.expose("store.all",
				          [a](const json&)
				          {
							  load_store(a);
							  return a->store;
						  });
				ap.expose("store.clear",
				          [a](const json&)
				          {
							  load_store(a);
							  a->store = json::object();
							  save_store(a);
						  });
			}

			void register_tray(app& ap, app::impl* a)
			{
				ap.expose("tray.set",
				          [a](const json& args)
				          {
							  const json& o = args[0];

							  a->tray_wanted = true;
							  notify_icon_data(a);

							  std::string tip = o["tooltip"].str(a->opt.name);
							  wcsncpy_s(a->tray.szTip, util::widen(tip).c_str(), _TRUNCATE);

							  if(o.contains("menu")) a->tray_menu = o["menu"];
							  a->tray_update();
							  if(!a->tray_added) throw error("can't add the tray icon");
						  });
				ap.expose("tray.remove",
				          [a](const json&)
				          {
							  a->tray_wanted = false;
							  a->tray_menu = json();
							  a->tray_remove();
						  });
			}

			void register_menus(app& ap, app::impl* a)
			{
				ap.expose("menu.setWindowMenu",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  json items = args[0];

							  later(ctx, a,
					                [a, id, items]
					                {
										alive(a, id).set_menu(items);
										return json();
									});
						  });
				ap.expose("menu.removeWindowMenu",
				          [a](const json&, context& ctx)
				          {
							  int id = ctx.win.id();

							  later(ctx, a,
					                [a, id]
					                {
										alive(a, id).clear_menu();
										return json();
									});
						  });
				ap.expose("menu.popup",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  json items = args[0];

							  later(ctx, a, [a, id, items] { return popup_menu(a, (HWND) alive(a, id).hwnd(), items); });
						  });
			}

			void register_print(app& ap, app::impl* a)
			{
				ap.expose("print.show",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  embed::print_options o = print_options_from(args[0]);

							  later(ctx, a, [a, id, o] { return json(alive(a, id).print_dialog(o)); });
						  });
				ap.expose("print.silent",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  embed::print_options o = print_options_from(args[0]);

							  later(ctx, a, [a, id, o] { return json(alive(a, id).print(o)); });
						  });
				ap.expose("print.toPdf",
				          [a](const json& args, context& ctx)
				          {
							  if(!args[0].is_string()) throw error("print.toPdf(path, options): path must be a string");

							  std::wstring path = path_of(a, args[0]);
							  int id = ctx.win.id();
							  embed::print_options o = print_options_from(args[1]);

							  later(ctx, a, [a, id, o, path] { return json(alive(a, id).print_to_pdf(path, o)); });
						  });
				ap.expose("print.pageCount",
				          [a](const json& args, context& ctx)
				          {
							  int id = ctx.win.id();
							  embed::print_options o = print_options_from(args[0]);

							  later(ctx, a, [a, id, o] { return json(alive(a, id).print_page_count(o)); });
						  });
				ap.expose("print.printers",
				          []
				          {
							  std::wstring def;
							  json list = json::array();

							  for(const std::wstring& name : embed::printers(&def))
								  list.push_back(util::narrow(name));

							  std::wstring pdf = embed::pdf_printer();
							  return json::object({{"printers", list}, {"default", util::narrow(def)}, {"pdf", util::narrow(pdf)}});
						  });
			}

			void register_notifications(app& ap, app::impl* a)
			{
				ap.expose("notification.show",
				          [a](const json& args)
				          {
							  const json& o = args[0].is_string() ? json::object({{"body", args[0]}}) : args[0];

							  if(toast::available())
							  {
								  toast::options t;
								  t.title = o["title"].str(a->opt.name);
								  t.body = o["body"].str();
								  t.silent = o["silent"].boolean();
								  t.tag = o["tag"].str();

								  for(const auto& b : o["actions"].items())
								  {
									  if(b.is_string())
										  t.buttons.push_back({b.str(), b.str()});
									  else
										  t.buttons.push_back({(b.contains("id") ? b["id"] : b["label"]).str(), b["label"].str()});
								  }

								  // called on a thread of Windows
								  bool shown = toast::show(
									  t, [link = a->link](const std::string& id)
									  { link->emit("notification:click", json::object({{"action", id}})); },
									  [link = a->link](const std::string& reason)
									  { link->emit("notification:close", json::object({{"reason", reason}})); });

								  if(shown) return;
							  }

							  if(!tray_add(a)) throw error("can't show the notification");

							  a->tray.uFlags = NIF_INFO;
							  wcsncpy_s(a->tray.szInfoTitle, util::widen(o["title"].str(a->opt.name)).c_str(), _TRUNCATE);
							  wcsncpy_s(a->tray.szInfo, util::widen(o["body"].str()).c_str(), _TRUNCATE);
							  a->tray.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
							  a->tray.hBalloonIcon = nullptr;

							  Shell_NotifyIconW(NIM_MODIFY, &a->tray);
						  });
			}
		} // namespace

		// {paper: [w, h], margins: [l, t, r, b], zoom, backgrounds, headers, color, pages: [[1, 3]], title, printer}
		embed::print_options print_options_from(const json& j)
		{
			embed::print_options o;

			if(j["paper"].size() == 2)
			{
				o.paper_w = (float) j["paper"][0].number();
				o.paper_h = (float) j["paper"][1].number();
			}

			if(j["margins"].size() == 4)
			{
				o.margin_left = (float) j["margins"][0].number();
				o.margin_top = (float) j["margins"][1].number();
				o.margin_right = (float) j["margins"][2].number();
				o.margin_bottom = (float) j["margins"][3].number();
			}
			else if(j["margins"].is_number())
			{
				o.margin_left = o.margin_top = o.margin_right = o.margin_bottom = (float) j["margins"].number();
			}

			if(j["zoom"].is_number()) o.zoom = (float) j["zoom"].number();
			o.backgrounds = j["backgrounds"].boolean(o.backgrounds);
			o.headers = j["headers"].boolean(o.headers);
			o.color = j["color"].boolean(o.color);
			o.title = j["title"].str();
			o.printer = util::widen(j["printer"].str());

			for(const auto& r : j["pages"].items())
			{
				if(r.is_number())
					o.pages.emplace_back(r.integer(), r.integer());
				else if(r.size() == 2)
					o.pages.emplace_back(r[0].integer(), r[1].integer());
			}

			return o;
		}

		void register_builtins(app& ap)
		{
			app::impl* a = ap.internal();

			register_app(ap, a);
			register_window(ap, a);
			register_fs(ap, a);
			register_dialogs(ap, a);
			register_clipboard(ap, a);
			register_shell(ap, a);
			register_store(ap, a);
			register_tray(ap, a);
			register_menus(ap, a);
			register_print(ap, a);
			register_notifications(ap, a);
		}
	} // namespace native
} // namespace yurba
