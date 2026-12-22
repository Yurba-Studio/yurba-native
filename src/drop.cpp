#include "native_impl.h"
#include <ole2.h>

namespace yurba
{
	namespace native
	{
		embed::drag_data drag_data_of(IDataObject* data)
		{
			embed::drag_data out;
			if(!data) return out;

			FORMATETC hdrop = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
			FORMATETC utext = {CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};

			STGMEDIUM m = {};

			if(data->QueryGetData(&hdrop) == S_OK && SUCCEEDED(data->GetData(&hdrop, &m)))
			{
				if(HDROP drop = (HDROP) GlobalLock(m.hGlobal))
				{
					UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
					for(UINT i = 0; i < count && i < 10000; i++)
					{
						UINT len = DragQueryFileW(drop, i, nullptr, 0);
						std::wstring p(len + 1, L'\0');
						DragQueryFileW(drop, i, &p[0], len + 1);
						p.resize(len);
						out.paths.push_back(util::narrow(p));
					}
					GlobalUnlock(m.hGlobal);
				}
				ReleaseStgMedium(&m);
			}

			m = {};
			if(data->QueryGetData(&utext) == S_OK && SUCCEEDED(data->GetData(&utext, &m)))
			{
				if(const wchar_t* t = (const wchar_t*) GlobalLock(m.hGlobal))
				{
					out.text = util::narrow(t);
					GlobalUnlock(m.hGlobal);
				}
				ReleaseStgMedium(&m);
			}

			return out;
		}

		namespace
		{
			DWORD effect_of(embed::drop_effect e, DWORD allowed)
			{
				DWORD d = e == embed::drop_effect::copy   ? DROPEFFECT_COPY
				          : e == embed::drop_effect::move ? DROPEFFECT_MOVE
				          : e == embed::drop_effect::link ? DROPEFFECT_LINK
				                                          : DROPEFFECT_NONE;

				if(d && !(allowed & d))
					d = (allowed & DROPEFFECT_COPY) ? DROPEFFECT_COPY : (allowed & DROPEFFECT_LINK) ? DROPEFFECT_LINK : DROPEFFECT_NONE;

				return d;
			}

			class drop_target : public IDropTarget
			{
					LONG m_refs = 1;
					int m_window; // by id: the window may be gone while OLE still holds us
					app::impl* m_app;
					bool m_files = false;

					window::impl* target()
					{
						window* w = m_app->find(m_window);
						window::impl* wi = w ? w->internal() : nullptr;
						return wi && wi->view && !wi->destroyed ? wi : nullptr;
					}

					// files the page refuses still go to window:files-dropped
					DWORD pass(embed::drag_type type, POINTL pt, const embed::drag_data& d, DWORD allowed)
					{
						window::impl* w = target();
						if(!w || m_app->in_tick) return DROPEFFECT_NONE;

						POINT p = {pt.x, pt.y};
						ScreenToClient(w->hwnd, &p);

						embed::drop_effect e = w->view->drag(type, p.x, p.y, d);

						m_app->wake();
						if(e == embed::drop_effect::none && m_files) e = embed::drop_effect::copy;

						return effect_of(e, allowed);
					}

				public:
					drop_target(window::impl* w) : m_window(w->id), m_app(w->a) {}

					HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override
					{
						if(riid == IID_IUnknown || riid == IID_IDropTarget)
						{
							*ppv = static_cast<IDropTarget*>(this);
							AddRef();
							return S_OK;
						}

						*ppv = nullptr;
						return E_NOINTERFACE;
					}

					ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_refs); }

					ULONG STDMETHODCALLTYPE Release() override
					{
						LONG r = InterlockedDecrement(&m_refs);
						if(!r) delete this;
						return r;
					}

					HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override
					{
						embed::drag_data d = drag_data_of(data);
						m_files = !d.paths.empty();

						*effect = pass(embed::drag_type::enter, pt, d, *effect);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD* effect) override
					{
						*effect = pass(embed::drag_type::over, pt, {}, *effect);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE DragLeave() override
					{
						if(window::impl* w = target())
						{
							if(!m_app->in_tick) w->view->drag(embed::drag_type::leave, 0, 0, {});
							m_app->wake();
						}

						m_files = false;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL pt, DWORD* effect) override
					{
						embed::drag_data d = drag_data_of(data);
						window::impl* w = target();

						if(!w || m_app->in_tick)
						{
							*effect = DROPEFFECT_NONE;
							return S_OK;
						}

						POINT p = {pt.x, pt.y};
						ScreenToClient(w->hwnd, &p);

						embed::drop_effect e = w->view->drag(embed::drag_type::drop, p.x, p.y, d);

						if(e == embed::drop_effect::none && !d.paths.empty())
						{
							json paths = json::array();
							for(const auto& s : d.paths)
								paths.push_back(s);

							json j = json::object({{"paths", paths}, {"x", p.x / w->scale}, {"y", p.y / w->scale}});
							w->view->send("window:files-dropped", j.dump());
							e = embed::drop_effect::copy;
						}

						m_app->wake();
						m_files = false;

						*effect = effect_of(e, *effect);
						return S_OK;
					}
			};
		} // namespace

		IDropTarget* create_drop_target(window::impl* w)
		{
			return new drop_target(w);
		}
	} // namespace native
} // namespace yurba
