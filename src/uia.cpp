#include "uia_internal.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

#pragma comment(lib, "uiautomationcore.lib")

namespace yurba
{
	namespace native
	{
		namespace uia
		{
			namespace
			{
				BSTR bstr(const std::string& s)
				{
					return SysAllocString(util::widen(s).c_str());
				}

				long control_type(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					switch(r)
					{
					case R::document:
						return UIA_DocumentControlTypeId;
					case R::button:
						return UIA_ButtonControlTypeId;
					case R::link:
						return UIA_HyperlinkControlTypeId;
					case R::checkbox:
					case R::switch_:
						return UIA_CheckBoxControlTypeId;
					case R::radio:
						return UIA_RadioButtonControlTypeId;
					case R::textbox:
					case R::searchbox:
						return UIA_EditControlTypeId;
					case R::spinbutton:
						return UIA_SpinnerControlTypeId;
					case R::combobox:
						return UIA_ComboBoxControlTypeId;
					case R::listbox:
					case R::list:
						return UIA_ListControlTypeId;
					case R::option:
					case R::listitem:
						return UIA_ListItemControlTypeId;
					case R::slider:
						return UIA_SliderControlTypeId;
					case R::progressbar:
						return UIA_ProgressBarControlTypeId;
					case R::heading:
					case R::paragraph:
					case R::text:
					case R::status:
					case R::alert:
						return UIA_TextControlTypeId;
					case R::image:
					case R::figure:
						return UIA_ImageControlTypeId;
					case R::table:
						return UIA_TableControlTypeId;
					case R::row:
					case R::cell:
						return UIA_DataItemControlTypeId;
					case R::columnheader:
					case R::rowheader:
						return UIA_HeaderItemControlTypeId;
					case R::dialog:
						return UIA_PaneControlTypeId;
					case R::tooltip:
						return UIA_ToolTipControlTypeId;
					case R::tablist:
						return UIA_TabControlTypeId;
					case R::tab:
						return UIA_TabItemControlTypeId;
					case R::menubar:
						return UIA_MenuBarControlTypeId;
					case R::menu:
						return UIA_MenuControlTypeId;
					case R::menuitem:
						return UIA_MenuItemControlTypeId;
					case R::tree:
						return UIA_TreeControlTypeId;
					case R::treeitem:
						return UIA_TreeItemControlTypeId;
					case R::separator:
						return UIA_SeparatorControlTypeId;
					case R::scrollbar:
						return UIA_ScrollBarControlTypeId;
					default:
						return UIA_GroupControlTypeId;
					}
				}

				long landmark(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					switch(r)
					{
					case R::navigation:
						return UIA_NavigationLandmarkTypeId;
					case R::main:
						return UIA_MainLandmarkTypeId;
					case R::search:
						return UIA_SearchLandmarkTypeId;
					case R::form:
						return UIA_FormLandmarkTypeId;
					case R::banner:
					case R::contentinfo:
					case R::complementary:
					case R::region:
						return UIA_CustomLandmarkTypeId;
					default:
						return 0;
					}
				}

				bool has(const embed::a11y_node& n, uint32_t state)
				{
					return (n.states & state) != 0;
				}

				bool invokable(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					return r == R::button || r == R::link || r == R::menuitem || r == R::treeitem;
				}

				bool toggles(embed::a11y_role r)
				{
					return r == embed::a11y_role::checkbox || r == embed::a11y_role::switch_;
				}

				bool has_value(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					return r == R::textbox || r == R::searchbox || r == R::combobox || r == R::spinbutton;
				}

				bool selectable(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					return r == R::radio || r == R::option || r == R::tab;
				}

				bool ranged(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					return r == R::slider || r == R::progressbar || r == R::spinbutton;
				}

				bool expandable(const embed::a11y_node& n)
				{
					return n.role == embed::a11y_role::combobox || has(n, embed::a11y_expanded) || has(n, embed::a11y_collapsed);
				}

				bool has_text(embed::a11y_role r)
				{
					using R = embed::a11y_role;
					return r == R::document || r == R::textbox || r == R::searchbox;
				}

				// UiaRaiseNotificationEvent needs Windows 10 1709
				HRESULT notify(IRawElementProviderSimple* p, const std::wstring& text, bool assertive)
				{
					using fn = HRESULT(WINAPI*)(IRawElementProviderSimple*, NotificationKind, NotificationProcessing, BSTR, BSTR);
					static fn f = (fn) GetProcAddress(GetModuleHandleW(L"uiautomationcore.dll"), "UiaRaiseNotificationEvent");
					if(!f) return E_NOTIMPL;

					BSTR t = SysAllocString(text.c_str());
					BSTR id = SysAllocString(L"YurbaLiveRegion");

					HRESULT hr = f(p, NotificationKind_Other,
					               assertive ? NotificationProcessing_ImportantMostRecent : NotificationProcessing_All, t, id);

					SysFreeString(t);
					SysFreeString(id);

					return hr;
				}
			} // namespace

			SAFEARRAY* provider_array(const std::vector<IUnknown*>& items)
			{
				SAFEARRAY* a = SafeArrayCreateVector(VT_UNKNOWN, 0, (ULONG) items.size());
				if(!a) return nullptr;

				for(LONG i = 0; i < (LONG) items.size(); i++)
					SafeArrayPutElement(a, &i, items[i]);

				return a;
			}

			class node_provider : public IRawElementProviderSimple,
								  public IRawElementProviderFragment,
								  public IInvokeProvider,
								  public IToggleProvider,
								  public IValueProvider,
								  public ISelectionItemProvider,
								  public IRangeValueProvider,
								  public IExpandCollapseProvider,
								  public IScrollItemProvider,
								  public ITextProvider
			{
				public:
					node_provider(window_state* s, int id) : m_s(s), m_id(id) {}

					ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }

					ULONG STDMETHODCALLTYPE Release() override
					{
						ULONG r = --m_refs;
						if(!r) delete this;
						return r;
					}

					HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
					{
						if(!out) return E_INVALIDARG;
						*out = nullptr;

						if(riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
							*out = static_cast<IRawElementProviderSimple*>(this);
						else if(riid == __uuidof(IRawElementProviderFragment))
							*out = static_cast<IRawElementProviderFragment*>(this);
						else if(riid == __uuidof(IInvokeProvider))
							*out = static_cast<IInvokeProvider*>(this);
						else if(riid == __uuidof(IToggleProvider))
							*out = static_cast<IToggleProvider*>(this);
						else if(riid == __uuidof(IValueProvider))
							*out = static_cast<IValueProvider*>(this);
						else if(riid == __uuidof(ISelectionItemProvider))
							*out = static_cast<ISelectionItemProvider*>(this);
						else if(riid == __uuidof(IRangeValueProvider))
							*out = static_cast<IRangeValueProvider*>(this);
						else if(riid == __uuidof(IExpandCollapseProvider))
							*out = static_cast<IExpandCollapseProvider*>(this);
						else if(riid == __uuidof(IScrollItemProvider))
							*out = static_cast<IScrollItemProvider*>(this);
						else if(riid == __uuidof(ITextProvider))
							*out = static_cast<ITextProvider*>(this);
						else
							return E_NOINTERFACE;

						AddRef();
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override
					{
						*out = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override
					{
						if(pattern == UIA_TextPatternId)
						{
							*out = nullptr;

							const embed::a11y_node* n = node();
							if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

							if(has_text(n->role) && !has(*n, embed::a11y_password))
							{
								*out = static_cast<ITextProvider*>(this);
								AddRef();
							}

							return S_OK;
						}
						*out = nullptr;
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						bool yes = false;
						switch(pattern)
						{
						case UIA_InvokePatternId:
							yes = invokable(n->role);
							break;
						case UIA_TogglePatternId:
							yes = toggles(n->role);
							break;
						case UIA_ValuePatternId:
							yes = has_value(n->role);
							break;
						case UIA_SelectionItemPatternId:
							yes = selectable(n->role);
							break;
						case UIA_RangeValuePatternId:
							yes = ranged(n->role);
							break;
						case UIA_ExpandCollapsePatternId:
							yes = expandable(*n);
							break;
						case UIA_ScrollItemPatternId:
							yes = n->role != embed::a11y_role::document;
							break;
						}

						if(!yes) return S_OK;

						switch(pattern)
						{
						case UIA_InvokePatternId:
							*out = static_cast<IInvokeProvider*>(this);
							break;
						case UIA_TogglePatternId:
							*out = static_cast<IToggleProvider*>(this);
							break;
						case UIA_ValuePatternId:
							*out = static_cast<IValueProvider*>(this);
							break;
						case UIA_SelectionItemPatternId:
							*out = static_cast<ISelectionItemProvider*>(this);
							break;
						case UIA_RangeValuePatternId:
							*out = static_cast<IRangeValueProvider*>(this);
							break;
						case UIA_ExpandCollapsePatternId:
							*out = static_cast<IExpandCollapseProvider*>(this);
							break;
						case UIA_ScrollItemPatternId:
							*out = static_cast<IScrollItemProvider*>(this);
							break;
						}

						if(*out) AddRef();
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* v) override
					{
						VariantInit(v);

						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						auto text = [&](const std::string& s)
						{
							if(s.empty()) return;
							v->vt = VT_BSTR;
							v->bstrVal = bstr(s);
						};

						auto flag = [&](bool b)
						{
							v->vt = VT_BOOL;
							v->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
						};

						auto number = [&](long l)
						{
							v->vt = VT_I4;
							v->lVal = l;
						};

						switch(id)
						{
						case UIA_NamePropertyId:
							text(n->name);
							break;
						case UIA_ControlTypePropertyId:
							number(control_type(n->role));
							break;
						case UIA_AutomationIdPropertyId:
							text(n->html_id);
							break;
						case UIA_ClassNamePropertyId:
							text(n->tag);
							break;
						case UIA_FrameworkIdPropertyId:
							text("YurbaHTML");
							break;
						case UIA_AriaRolePropertyId:
							text(n->role_name);
							break;
						case UIA_HelpTextPropertyId:
							text(n->description);
							break;
						case UIA_IsKeyboardFocusablePropertyId:
							flag(has(*n, embed::a11y_focusable));
							break;
						case UIA_HasKeyboardFocusPropertyId:
							flag(has(*n, embed::a11y_focused) && GetFocus() == m_s->hwnd);
							break;
						case UIA_IsEnabledPropertyId:
							flag(!has(*n, embed::a11y_disabled));
							break;
						case UIA_IsPasswordPropertyId:
							flag(has(*n, embed::a11y_password));
							break;
						case UIA_IsOffscreenPropertyId:
							flag(has(*n, embed::a11y_offscreen));
							break;
						case UIA_IsRequiredForFormPropertyId:
							flag(has(*n, embed::a11y_required));
							break;
						case UIA_IsDataValidForFormPropertyId:
							flag(!has(*n, embed::a11y_invalid));
							break;
						case UIA_IsControlElementPropertyId:
						case UIA_IsContentElementPropertyId:
							flag(true);
							break;
						case UIA_HeadingLevelPropertyId:
							if(n->role == embed::a11y_role::heading && n->level >= 1) number(HeadingLevel1 + std::min(n->level, 9) - 1);
							break;
						case UIA_LandmarkTypePropertyId:
							if(long l = landmark(n->role)) number(l);
							break;
						case UIA_LocalizedLandmarkTypePropertyId:
							if(landmark(n->role) == UIA_CustomLandmarkTypeId) text(n->role_name);
							break;
						case UIA_ValueValuePropertyId:
							if(has_value(n->role)) text(n->value);
							break;
						case UIA_LiveSettingPropertyId:
							if(n->live) number(n->live == 2 ? Assertive : Polite);
							break;
						}
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						embed::a11y_text t;
						if(!v || !v->accessibility_text(m_id, t)) return UIA_E_ELEMENTNOTAVAILABLE;

						std::vector<IUnknown*> ranges;
						if(t.sel_start >= 0) ranges.push_back(make_text_range(m_s, m_id, t.sel_start, t.sel_end));

						*out = provider_array(ranges);

						for(auto* r : ranges)
							r->Release();

						return *out ? S_OK : E_OUTOFMEMORY;
					}

					HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						embed::a11y_text t;
						if(!v || !v->accessibility_text(m_id, t)) return UIA_E_ELEMENTNOTAVAILABLE;

						IUnknown* all = make_text_range(m_s, m_id, 0, (int) t.text.size());
						*out = provider_array({all});
						all->Release();

						return *out ? S_OK : E_OUTOFMEMORY;
					}

					HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple* child, ITextRangeProvider** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						auto* c = dynamic_cast<node_provider*>(child);

						if(!v || !c) return E_INVALIDARG;

						int start = 0;
						int end = 0;
						if(!v->accessibility_text_range(m_id, c->id(), start, end)) return E_INVALIDARG;

						*out = make_text_range(m_s, m_id, start, end);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint pt, ITextRangeProvider** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

						POINT p = {(LONG) std::floor(pt.x), (LONG) std::floor(pt.y)};
						ScreenToClient(m_s->hwnd, &p);

						int at = v->accessibility_text_offset_at(m_id, p.x, p.y);

						*out = make_text_range(m_s, m_id, std::max(0, at), std::max(0, at));
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						embed::a11y_text t;
						if(!v || !v->accessibility_text(m_id, t)) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = make_text_range(m_s, m_id, 0, (int) t.text.size());
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* out) override
					{
						*out = SupportedTextSelection_Single;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir, IRawElementProviderFragment** out) override;

					HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override
					{
						int ids[2] = {UiaAppendRuntimeId, m_id};
						*out = SafeArrayCreateVector(VT_I4, 0, 2);
						if(!*out) return E_OUTOFMEMORY;

						for(LONG i = 0; i < 2; i++)
							SafeArrayPutElement(*out, &i, &ids[i]);

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override
					{
						*out = UiaRect{};

						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						if(n->width <= 0 || n->height <= 0) return S_OK;

						RECT r = m_s->to_screen(n->x, n->y, n->width, n->height);
						*out = UiaRect{(double) r.left, (double) r.top, (double) (r.right - r.left), (double) (r.bottom - r.top)};
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE SetFocus() override { return act(embed::a11y_action::focus); }

					HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override;

					HRESULT STDMETHODCALLTYPE Invoke() override { return act(embed::a11y_action::invoke); }

					HRESULT STDMETHODCALLTYPE Toggle() override { return act(embed::a11y_action::toggle); }

					HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = has(*n, embed::a11y_mixed)     ? ToggleState_Indeterminate
						       : has(*n, embed::a11y_checked) ? ToggleState_On
						                                      : ToggleState_Off;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						if(has(*n, embed::a11y_readonly) || has(*n, embed::a11y_disabled)) return UIA_E_ELEMENTNOTENABLED;

						return act(embed::a11y_action::set_value, util::narrow(value ? value : L""));
					}

					HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = bstr(n->value);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = has(*n, embed::a11y_readonly) || has(*n, embed::a11y_disabled) || n->role == embed::a11y_role::combobox ||
						       n->role == embed::a11y_role::progressbar;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE Select() override { return act(embed::a11y_action::select); }

					HRESULT STDMETHODCALLTYPE AddToSelection() override { return act(embed::a11y_action::select); }

					HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }

					HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = has(*n, embed::a11y_selected) || (n->role == embed::a11y_role::radio && has(*n, embed::a11y_checked));
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE SetValue(double value) override
					{
						char buf[32];
						snprintf(buf, sizeof(buf), "%g", value);
						return act(embed::a11y_action::set_value, buf);
					}

					HRESULT STDMETHODCALLTYPE get_Value(double* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = n->range_value;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_Maximum(double* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = n->range_max;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_Minimum(double* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = n->range_min;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = (n->range_max - n->range_min) / 10;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) override
					{
						*out = 1;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE Expand() override { return act(embed::a11y_action::expand); }

					HRESULT STDMETHODCALLTYPE Collapse() override { return act(embed::a11y_action::collapse); }

					HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) override
					{
						const embed::a11y_node* n = node();
						if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

						*out = has(*n, embed::a11y_expanded) ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE ScrollIntoView() override { return act(embed::a11y_action::scroll_into_view); }

					int id() const { return m_id; }

				private:
					window_state* m_s;
					int m_id;
					std::atomic<ULONG> m_refs{1};

					const embed::a11y_node* node() { return m_s->gone ? nullptr : m_s->node(m_id); }

					HRESULT act(embed::a11y_action a, const std::string& value = std::string())
					{
						embed::view* v = m_s->view();
						if(!v || !node()) return UIA_E_ELEMENTNOTAVAILABLE;

						window* w = m_s->a->find(m_s->window_id);

						// no input inside an update(); the client may retry
						if(m_s->a->in_tick) return UIA_E_TIMEOUT;
						if(!v->accessibility_action(m_id, a, value)) return UIA_E_INVALIDOPERATION;

						if(w) w->internal()->need_present = true;
						m_s->a->wake();
						return S_OK;
					}
			};

			// a button of the window's own (caption_buttons), after the document among the root's children
			class control_provider : public IRawElementProviderSimple, public IRawElementProviderFragment, public IInvokeProvider
			{
				public:
					control_provider(window_state* s, caption_button b) : m_s(s), m_b(b) {}

					ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }

					ULONG STDMETHODCALLTYPE Release() override
					{
						ULONG r = --m_refs;
						if(!r) delete this;
						return r;
					}

					HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
					{
						if(!out) return E_INVALIDARG;
						*out = nullptr;

						if(riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
							*out = static_cast<IRawElementProviderSimple*>(this);
						else if(riid == __uuidof(IRawElementProviderFragment))
							*out = static_cast<IRawElementProviderFragment*>(this);
						else if(riid == __uuidof(IInvokeProvider))
							*out = static_cast<IInvokeProvider*>(this);
						else
							return E_NOINTERFACE;

						AddRef();
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override
					{
						*out = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** out) override
					{
						*out = nullptr;
						if(id != UIA_InvokePatternId) return S_OK;

						AddRef();
						*out = static_cast<IInvokeProvider*>(this);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* v) override
					{
						VariantInit(v);

						const caption_buttons* all = m_s->controls();
						if(!all) return UIA_E_ELEMENTNOTAVAILABLE;

						switch(id)
						{
						case UIA_ControlTypePropertyId:
							v->vt = VT_I4;
							v->lVal = UIA_ButtonControlTypeId;
							break;
						case UIA_NamePropertyId:
							v->vt = VT_BSTR;
							v->bstrVal = SysAllocString(all->name(m_b).c_str());
							break;
						case UIA_AutomationIdPropertyId:
							// those of a Windows title bar
							v->vt = VT_BSTR;
							v->bstrVal = SysAllocString(m_b == caption_button::minimize   ? L"Minimize"
							                            : m_b == caption_button::maximize ? L"Maximize"
							                                                              : L"Close");
							break;
						case UIA_IsControlElementPropertyId:
						case UIA_IsContentElementPropertyId:
						case UIA_IsEnabledPropertyId:
							v->vt = VT_BOOL;
							v->boolVal = VARIANT_TRUE;
							break;
						case UIA_IsKeyboardFocusablePropertyId:
							v->vt = VT_BOOL;
							v->boolVal = VARIANT_FALSE;
							break;
						}

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir, IRawElementProviderFragment** out) override;

					HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override
					{
						// node ids are positive
						const int id[] = {UiaAppendRuntimeId, -(int) m_b};

						*out = SafeArrayCreateVector(VT_I4, 0, 2);
						if(!*out) return E_OUTOFMEMORY;

						for(LONG i = 0; i < 2; i++)
							SafeArrayPutElement(*out, &i, (void*) &id[i]);

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override
					{
						*out = UiaRect{};

						const caption_buttons* all = m_s->controls();
						if(!all) return UIA_E_ELEMENTNOTAVAILABLE;

						const RECT b = all->bounds(m_b);
						const RECT r = m_s->to_screen(b.left, b.top, b.right - b.left, b.bottom - b.top);
						*out = {(double) r.left, (double) r.top, (double) (r.right - r.left), (double) (r.bottom - r.top)};

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE SetFocus() override { return S_OK; }

					HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override;

					HRESULT STDMETHODCALLTYPE Invoke() override
					{
						const caption_buttons* all = m_s->controls();
						if(!all || !std::ranges::contains(all->present(), m_b)) return UIA_E_ELEMENTNOTAVAILABLE;

						// not inside the client's call: a close handler may ask something
						m_s->a->self->post(
							[a = m_s->a, id = m_s->window_id, b = m_b]
							{
								if(window* w = a->find(id)) w->internal()->press_control(b);
							});

						return S_OK;
					}

				private:
					window_state* m_s;
					caption_button m_b;
					std::atomic<ULONG> m_refs{1};
			};

			class root_provider : public IRawElementProviderSimple,
								  public IRawElementProviderFragment,
								  public IRawElementProviderFragmentRoot
			{
				public:
					explicit root_provider(window_state* s) : m_s(s) {}

					ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }

					ULONG STDMETHODCALLTYPE Release() override
					{
						ULONG r = --m_refs;
						if(!r) delete this;
						return r;
					}

					HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
					{
						if(!out) return E_INVALIDARG;
						*out = nullptr;

						if(riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
							*out = static_cast<IRawElementProviderSimple*>(this);
						else if(riid == __uuidof(IRawElementProviderFragment))
							*out = static_cast<IRawElementProviderFragment*>(this);
						else if(riid == __uuidof(IRawElementProviderFragmentRoot))
							*out = static_cast<IRawElementProviderFragmentRoot*>(this);
						else
							return E_NOINTERFACE;

						AddRef();
						return S_OK;
					}

					// the HWND's own provider gives title, frame and bounds
					HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override
					{
						*out = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* v) override
					{
						VariantInit(v);

						if(id == UIA_FrameworkIdPropertyId)
						{
							v->vt = VT_BSTR;
							v->bstrVal = SysAllocString(L"YurbaNative");
						}

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override
					{
						if(m_s->gone) return UIA_E_ELEMENTNOTAVAILABLE;

						return UiaHostProviderFromHwnd(m_s->hwnd, out);
					}

					HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection dir, IRawElementProviderFragment** out) override
					{
						*out = nullptr;

						if(m_s->gone) return UIA_E_ELEMENTNOTAVAILABLE;

						if(dir == NavigateDirection_LastChild)
						{
							if(const caption_buttons* all = m_s->controls(); all && all->shown)
							{
								*out = new control_provider(m_s, all->present().back());
								return S_OK;
							}
						}

						if(dir == NavigateDirection_FirstChild || dir == NavigateDirection_LastChild)
						{
							if(!m_s->refresh() || m_s->tree.empty()) return S_OK;
							*out = new node_provider(m_s, m_s->tree[0].id);
						}

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override
					{
						*out = UiaRect{};
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override
					{
						*out = nullptr;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE SetFocus() override { return S_OK; }

					HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override
					{
						AddRef();
						*out = this;
						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

						POINT p = {(LONG) std::floor(x), (LONG) std::floor(y)};
						ScreenToClient(m_s->hwnd, &p);

						if(const caption_button b = m_s->controls()->at(p.x, p.y); b != caption_button::none)
						{
							*out = new control_provider(m_s, b);
							return S_OK;
						}

						int id = v->accessibility_hit(p.x, p.y);
						if(id && m_s->node(id)) *out = new node_provider(m_s, id);

						return S_OK;
					}

					HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override
					{
						*out = nullptr;

						embed::view* v = m_s->view();
						if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

						int id = v->accessibility_focus();
						if(id && m_s->node(id)) *out = new node_provider(m_s, id);

						return S_OK;
					}

				private:
					window_state* m_s;
					std::atomic<ULONG> m_refs{1};
			};

			IRawElementProviderSimple* make_node(window_state* s, int id)
			{
				return new node_provider(s, id);
			}

			HRESULT control_provider::get_FragmentRoot(IRawElementProviderFragmentRoot** out)
			{
				*out = nullptr;

				if(m_s->gone || !m_s->root) return UIA_E_ELEMENTNOTAVAILABLE;

				m_s->root->AddRef();
				*out = m_s->root;
				return S_OK;
			}

			HRESULT control_provider::Navigate(NavigateDirection dir, IRawElementProviderFragment** out)
			{
				*out = nullptr;

				const caption_buttons* all = m_s->controls();
				if(!all || !m_s->root) return UIA_E_ELEMENTNOTAVAILABLE;

				if(dir == NavigateDirection_Parent)
				{
					m_s->root->AddRef();
					*out = m_s->root;
					return S_OK;
				}

				const std::vector<caption_button> list = all->present();
				const auto it = std::find(list.begin(), list.end(), m_b);
				if(it == list.end()) return S_OK;

				if(dir == NavigateDirection_NextSibling && it + 1 != list.end())
					*out = new control_provider(m_s, *(it + 1));
				else if(dir == NavigateDirection_PreviousSibling && it != list.begin())
					*out = new control_provider(m_s, *(it - 1));
				else if(dir == NavigateDirection_PreviousSibling && m_s->refresh() && !m_s->tree.empty())
					*out = new node_provider(m_s, m_s->tree[0].id);

				return S_OK;
			}

			HRESULT node_provider::get_FragmentRoot(IRawElementProviderFragmentRoot** out)
			{
				*out = nullptr;

				if(m_s->gone || !m_s->root) return UIA_E_ELEMENTNOTAVAILABLE;

				m_s->root->AddRef();
				*out = m_s->root;
				return S_OK;
			}

			HRESULT node_provider::Navigate(NavigateDirection dir, IRawElementProviderFragment** out)
			{
				*out = nullptr;

				int at = 0;
				const embed::a11y_node* n = m_s->gone ? nullptr : m_s->node(m_id, &at);
				if(!n) return UIA_E_ELEMENTNOTAVAILABLE;

				const auto& tree = m_s->tree;
				int target = -1;

				switch(dir)
				{
				case NavigateDirection_Parent:
					if(n->parent < 0)
					{
						m_s->root->AddRef();
						*out = m_s->root;
						return S_OK;
					}
					target = n->parent;
					break;
				case NavigateDirection_FirstChild:
					if(!n->children.empty()) target = n->children.front();
					break;
				case NavigateDirection_LastChild:
					if(!n->children.empty()) target = n->children.back();
					break;
				case NavigateDirection_NextSibling:
				case NavigateDirection_PreviousSibling:
					if(n->parent >= 0)
					{
						const auto& siblings = tree[n->parent].children;
						auto it = std::find(siblings.begin(), siblings.end(), at);
						if(it != siblings.end())
						{
							if(dir == NavigateDirection_NextSibling && it + 1 != siblings.end()) target = *(it + 1);
							if(dir == NavigateDirection_PreviousSibling && it != siblings.begin()) target = *(it - 1);
						}
					}
					else if(const caption_buttons* all = m_s->controls(); all && all->shown && dir == NavigateDirection_NextSibling)
					{
						*out = new control_provider(m_s, all->present().front());
						return S_OK;
					}
					break;
				}

				if(target >= 0) *out = new node_provider(m_s, tree[target].id);

				return S_OK;
			}

			LRESULT on_getobject(HWND hwnd, WPARAM wp, LPARAM lp, window_state*& state, void* app_impl, int window_id)
			{
				if((long) lp != UiaRootObjectId) return 0;

				if(!state)
				{
					state = new window_state();
					state->a = static_cast<app::impl*>(app_impl);
					state->window_id = window_id;
					state->hwnd = hwnd;
					state->root = new root_provider(state);
				}

				return UiaReturnRawElementProvider(hwnd, wp, lp, state->root);
			}

			void after_update(window_state* s)
			{
				if(!s || s->gone || !UiaClientsAreListening()) return;

				embed::view* v = s->view();
				if(!v) return;

				int focus = v->accessibility_focus();
				if(focus != s->focus)
				{
					s->focus = focus;
					if(focus && s->node(focus) && GetFocus() == s->hwnd)
					{
						auto* p = new node_provider(s, focus);
						UiaRaiseAutomationEvent(p, UIA_AutomationFocusChangedEventId);
						p->Release();
					}
				}

				const embed::a11y_node* fn = focus ? s->node(focus) : nullptr;
				if(fn && (fn->role == embed::a11y_role::textbox || fn->role == embed::a11y_role::searchbox))
				{
					embed::a11y_text t;
					if(v->accessibility_text(focus, t))
					{
						bool same_field = s->field == focus;
						bool text_changed = same_field && t.text != s->field_text;
						bool sel_changed = same_field && (t.sel_start != s->field_sel_start || t.sel_end != s->field_sel_end);

						s->field = focus;
						s->field_text = t.text;
						s->field_sel_start = t.sel_start;
						s->field_sel_end = t.sel_end;

						if(text_changed || sel_changed)
						{
							// the events below may run a client's calls, which may renew the tree
							const bool password = has(*fn, embed::a11y_password);
							auto* p = new node_provider(s, focus);
							if(text_changed)
							{
								UiaRaiseAutomationEvent(p, UIA_Text_TextChangedEventId);

								VARIANT old_v;
								VARIANT new_v;
								VariantInit(&old_v);
								new_v.vt = VT_BSTR;
								new_v.bstrVal = SysAllocString(password ? L"" : t.text.c_str());

								UiaRaiseAutomationPropertyChangedEvent(p, UIA_ValueValuePropertyId, old_v, new_v);
								VariantClear(&new_v);
							}

							if(sel_changed) UiaRaiseAutomationEvent(p, UIA_Text_TextSelectionChangedEventId);
							p->Release();
						}
					}
				}
				else
				{
					s->field = 0;
				}

				uint64_t version = v->accessibility_version();
				ULONGLONG now = GetTickCount64();
				if(version != s->version) s->refresh();

				std::vector<embed::a11y_announcement> said;
				v->accessibility_announcements(said);
				for(const auto& a : said)
				{
					auto* p = new node_provider(s, a.node);
					notify(p, util::widen(a.text), a.assertive);
					p->Release();
				}

				// at most twice a second: animations change the version every frame
				if(version != s->announced && now - s->announced_at >= 500)
				{
					s->announced = version;
					s->announced_at = now;
					if(s->refresh() && !s->tree.empty())
					{
						auto* doc = new node_provider(s, s->tree[0].id);
						int id[2] = {UiaAppendRuntimeId, s->tree[0].id};
						UiaRaiseStructureChangedEvent(doc, StructureChangeType_ChildrenInvalidated, id, 2);
						doc->Release();
					}
				}
			}

			void destroy(HWND hwnd, window_state*& s)
			{
				if(!s) return;

				s->gone = true;
				UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);

				if(s->root)
				{
					UiaDisconnectProvider(s->root);
					s->root->Release();
					s->root = nullptr;
				}

				// leaked on purpose: providers that clients still hold point at it
				s = nullptr;
			}
		} // namespace uia
	} // namespace native
} // namespace yurba
