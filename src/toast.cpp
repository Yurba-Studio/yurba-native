#include "toast.h"
#include "util.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <memory>
#include <mutex>
#include <vector>

#include <winrt/base.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>
#include <yurba/html/codec.h>

#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "windowsapp.lib")

namespace yurba
{
	namespace native
	{
		namespace toast
		{
			namespace
			{
				using Microsoft::WRL::ComPtr;
				namespace wf = winrt::Windows::Foundation;
				namespace wun = winrt::Windows::UI::Notifications;
				namespace wxml = winrt::Windows::Data::Xml::Dom;

				std::wstring g_aumid;
				bool g_ready = false;

				struct live_toast
				{
						wun::ToastNotification notification{nullptr};
						wun::ToastNotification::Activated_revoker activated;
						wun::ToastNotification::Dismissed_revoker dismissed;
						wun::ToastNotification::Failed_revoker failed;
				};

				std::vector<std::shared_ptr<live_toast>> g_live;
				std::mutex g_lock;

				// XML text and attribute values
				std::string escape(const std::string& s)
				{
					return html::codec::html_escape(s);
				}

				bool install_shortcut(const std::wstring& aumid, const std::string& app_name)
				{
					PWSTR programs = nullptr;
					if(FAILED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs))) return false;

					std::wstring path = std::wstring(programs) + L"\\" + util::safe_name(app_name) + L".lnk";
					CoTaskMemFree(programs);

					if(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;

					ComPtr<IShellLinkW> link;
					if(FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return false;

					std::wstring exe = util::exe_path();
					link->SetPath(exe.c_str());

					std::wstring dir = exe.substr(0, exe.find_last_of(L'\\'));
					link->SetWorkingDirectory(dir.c_str());

					ComPtr<IPropertyStore> props;
					if(FAILED(link.As(&props))) return false;

					PROPVARIANT value;
					if(FAILED(InitPropVariantFromString(aumid.c_str(), &value))) return false;

					HRESULT hr = props->SetValue(PKEY_AppUserModel_ID, value);
					PropVariantClear(&value);
					if(FAILED(hr) || FAILED(props->Commit())) return false;

					ComPtr<IPersistFile> file;
					if(FAILED(link.As(&file))) return false;

					return SUCCEEDED(file->Save(path.c_str(), TRUE));
				}
			} // namespace

			bool prepare(const std::string& aumid, const std::string& app_name)
			{
				if(g_ready) return true;
				if(aumid.empty()) return false;

				g_aumid = util::widen(aumid);
				if(FAILED(SetCurrentProcessExplicitAppUserModelID(g_aumid.c_str()))) return false;
				if(!install_shortcut(g_aumid, app_name)) return false;

				try
				{
					// throws if Windows doesn't know the id
					wun::ToastNotificationManager::CreateToastNotifier(g_aumid);
				}
				catch(...)
				{
					return false;
				}

				g_ready = true;
				return true;
			}

			bool available()
			{
				return g_ready;
			}

			void clear_history()
			{
				if(!g_ready) return;
				try
				{
					wun::ToastNotificationManager::History().Clear(g_aumid);
				}
				catch(...)
				{
				}
			}

			bool uninstall_shortcut(const std::string& app_name)
			{
				PWSTR programs = nullptr;
				if(FAILED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs))) return false;

				std::wstring path = std::wstring(programs) + L"\\" + util::safe_name(app_name) + L".lnk";
				CoTaskMemFree(programs);

				return DeleteFileW(path.c_str()) != 0;
			}

			bool show(const options& o, std::function<void(const std::string&)> on_action,
			          std::function<void(const std::string&)> on_dismiss)
			{
				if(!g_ready) return false;

				std::string xml = "<toast activationType=\"foreground\" launch=\"\"><visual><binding template=\"ToastGeneric\">";
				xml += "<text>" + escape(o.title) + "</text>";
				if(!o.body.empty()) xml += "<text>" + escape(o.body) + "</text>";
				xml += "</binding></visual>";

				if(!o.buttons.empty())
				{
					xml += "<actions>";
					for(const button& b : o.buttons)
					{
						xml += "<action content=\"" + escape(b.label) + "\" arguments=\"" + escape(b.id) +
						       "\" activationType=\"foreground\"/>";
					}
					xml += "</actions>";
				}

				if(o.silent) xml += "<audio silent=\"true\"/>";
				xml += "</toast>";

				try
				{
					wxml::XmlDocument doc;
					doc.LoadXml(winrt::to_hstring(xml));

					wun::ToastNotification notification(doc);
					if(!o.tag.empty()) notification.Tag(winrt::to_hstring(o.tag.substr(0, 63)));

					auto live = std::make_shared<live_toast>();
					live->notification = notification;

					live->activated = notification.Activated(winrt::auto_revoke,
					                                         [on_action](auto&&, const wf::IInspectable& args)
					                                         {
																 std::string id;
																 if(auto activated = args.try_as<wun::ToastActivatedEventArgs>())
																	 id = winrt::to_string(activated.Arguments());
																 if(on_action) on_action(id);
															 });

					live->dismissed = notification.Dismissed(
						winrt::auto_revoke,
						[on_dismiss](auto&&, const wun::ToastDismissedEventArgs& args)
						{
							if(on_dismiss) on_dismiss(args.Reason() == wun::ToastDismissalReason::TimedOut ? "timeout" : "dismissed");
						});

					live->failed = notification.Failed(winrt::auto_revoke,
					                                   [on_dismiss](auto&&, auto&&)
					                                   {
														   if(on_dismiss) on_dismiss("failed");
													   });

					wun::ToastNotificationManager::CreateToastNotifier(g_aumid).Show(notification);

					{
						std::lock_guard<std::mutex> guard(g_lock);
						// keeps the last few alive; handlers capturing live would leak it
						g_live.push_back(live);
						if(g_live.size() > 16) g_live.erase(g_live.begin());
					}

					return true;
				}
				catch(...)
				{
					return false;
				}
			}
		} // namespace toast
	} // namespace native
} // namespace yurba
