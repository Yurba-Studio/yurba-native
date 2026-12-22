#include "uia_internal.h"
#include <algorithm>
#include <atomic>

namespace yurba
{
	namespace native
	{
		namespace uia
		{
			namespace
			{
				bool space(wchar_t c)
				{
					return c == L' ' || c == L'\n' || c == L'\t' || c == 0xA0;
				}

				// Format counts as a word, Paragraph as a line, Page as the document
				TextUnit unit_of(TextUnit u)
				{
					switch(u)
					{
					case TextUnit_Format:
						return TextUnit_Word;
					case TextUnit_Paragraph:
						return TextUnit_Line;
					case TextUnit_Page:
						return TextUnit_Document;
					default:
						return u;
					}
				}

				// a unit starts at pos
				bool boundary(const std::wstring& t, TextUnit u, int pos)
				{
					int len = (int) t.size();
					if(pos <= 0 || pos >= len) return true;

					switch(unit_of(u))
					{
					case TextUnit_Character:
						return !(t[pos] >= 0xDC00 && t[pos] <= 0xDFFF); // not inside a surrogate pair
					case TextUnit_Word:
						return t[pos - 1] == L'\n' || (!space(t[pos]) && space(t[pos - 1]));
					case TextUnit_Line:
						return t[pos - 1] == L'\n';
					default:
						return false;
					}
				}

				int next_boundary(const std::wstring& t, TextUnit u, int pos)
				{
					int len = (int) t.size();
					for(int p = pos + 1; p < len; p++)
						if(boundary(t, u, p)) return p;

					return len;
				}

				int prev_boundary(const std::wstring& t, TextUnit u, int pos)
				{
					for(int p = pos - 1; p > 0; p--)
						if(boundary(t, u, p)) return p;

					return 0;
				}

				// returns how many units it moved
				int move_by(const std::wstring& t, TextUnit u, int& pos, int count)
				{
					int moved = 0;
					int len = (int) t.size();

					while(count > 0 && pos < len)
					{
						pos = next_boundary(t, u, pos);
						moved++;
						count--;
					}

					while(count < 0 && pos > 0)
					{
						pos = prev_boundary(t, u, pos);
						moved--;
						count++;
					}

					return moved;
				}

				class text_range : public ITextRangeProvider
				{
					public:
						text_range(window_state* s, int node, int start, int end) : m_s(s), m_node(node), m_start(start), m_end(end) {}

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

							if(riid == __uuidof(IUnknown) || riid == __uuidof(ITextRangeProvider))
								*out = static_cast<ITextRangeProvider*>(this);
							else
								return E_NOINTERFACE;

							AddRef();
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** out) override
						{
							*out = new text_range(m_s, m_node, m_start, m_end);
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* other, BOOL* out) override
						{
							auto* o = dynamic_cast<text_range*>(other);
							if(!o) return E_INVALIDARG;

							*out = o->m_node == m_node && o->m_start == m_start && o->m_end == m_end;
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint ep, ITextRangeProvider* other,
						                                           TextPatternRangeEndpoint oep, int* out) override
						{
							auto* o = dynamic_cast<text_range*>(other);
							if(!o || o->m_node != m_node) return E_INVALIDARG;

							int a = ep == TextPatternRangeEndpoint_Start ? m_start : m_end;
							int b = oep == TextPatternRangeEndpoint_Start ? o->m_start : o->m_end;

							*out = a - b;
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override
						{
							std::wstring t;
							if(!text(t)) return UIA_E_ELEMENTNOTAVAILABLE;

							int len = (int) t.size();

							if(unit_of(unit) == TextUnit_Document)
							{
								m_start = 0;
								m_end = len;
								return S_OK;
							}

							int pos = m_start >= len && len > 0 ? prev_boundary(t, unit, len) : m_start;
							if(!boundary(t, unit, pos)) pos = prev_boundary(t, unit, pos);

							m_start = pos;
							m_end = next_boundary(t, unit, pos);

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL, ITextRangeProvider** out) override
						{
							*out = nullptr;
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE FindText(BSTR what, BOOL backward, BOOL ignore_case, ITextRangeProvider** out) override
						{
							*out = nullptr;

							std::wstring t;
							if(!text(t)) return UIA_E_ELEMENTNOTAVAILABLE;

							std::wstring w = what ? what : L"";
							if(w.empty()) return S_OK;

							std::wstring hay = t.substr(m_start, m_end - m_start);

							if(ignore_case)
							{
								CharLowerBuffW(hay.data(), (DWORD) hay.size());
								CharLowerBuffW(w.data(), (DWORD) w.size());
							}

							size_t at = backward ? hay.rfind(w) : hay.find(w);
							if(at != std::wstring::npos)
								*out = new text_range(m_s, m_node, m_start + (int) at, m_start + (int) (at + w.size()));

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID id, VARIANT* v) override
						{
							VariantInit(v);

							embed::a11y_text t;
							embed::view* view = m_s->view();
							if(!view || !view->accessibility_text(m_node, t)) return UIA_E_ELEMENTNOTAVAILABLE;

							if(id == UIA_IsReadOnlyAttributeId)
							{
								v->vt = VT_BOOL;
								v->boolVal = t.editable ? VARIANT_FALSE : VARIANT_TRUE;
								return S_OK;
							}

							v->vt = VT_UNKNOWN;
							return UiaGetReservedNotSupportedValue(&v->punkVal);
						}

						HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** out) override
						{
							*out = nullptr;

							embed::view* v = m_s->view();
							if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

							std::vector<embed::rect> rects;
							v->accessibility_text_rects(m_node, m_start, m_end, rects);

							*out = SafeArrayCreateVector(VT_R8, 0, (ULONG) rects.size() * 4);
							if(!*out) return E_OUTOFMEMORY;

							LONG i = 0;
							for(const auto& r : rects)
							{
								RECT sr = m_s->to_screen(r.x, r.y, r.width, r.height);
								double vals[4] = {(double) sr.left, (double) sr.top, (double) (sr.right - sr.left),
								                  (double) (sr.bottom - sr.top)};

								for(double d : vals)
								{
									SafeArrayPutElement(*out, &i, &d);
									i++;
								}
							}

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** out) override
						{
							*out = nullptr;

							embed::view* v = m_s->view();
							if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

							int id = v->accessibility_text_node(m_node, m_start);
							if(!id || !m_s->node(id)) id = m_node;

							*out = make_node(m_s, id);
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE GetText(int max, BSTR* out) override
						{
							std::wstring t;
							if(!text(t)) return UIA_E_ELEMENTNOTAVAILABLE;

							int n = m_end - m_start;
							if(max >= 0 && max < n) n = max;

							*out = SysAllocStringLen(t.data() + m_start, (UINT) n);
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* moved) override
						{
							*moved = 0;

							std::wstring t;
							if(!text(t)) return UIA_E_ELEMENTNOTAVAILABLE;

							if(count == 0) return S_OK;

							bool empty = m_start == m_end;
							int pos = m_start;

							// moving back to the start of the current unit counts as one move
							if(count < 0 && !boundary(t, unit, pos))
							{
								pos = prev_boundary(t, unit, pos);
								count++;
								(*moved)--;
							}

							*moved += move_by(t, unit, pos, count);

							int len = (int) t.size();
							// a unit can't start at the end, unless the range is a caret
							if(!empty && pos >= len && len > 0)
							{
								if(*moved > 0) (*moved)--;
								pos = prev_boundary(t, unit, len);
							}

							m_start = pos;
							m_end = empty ? pos : next_boundary(t, unit, pos);

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint ep, TextUnit unit, int count,
						                                             int* moved) override
						{
							*moved = 0;

							std::wstring t;
							if(!text(t)) return UIA_E_ELEMENTNOTAVAILABLE;

							int& pos = ep == TextPatternRangeEndpoint_Start ? m_start : m_end;
							*moved = move_by(t, unit, pos, count);

							if(m_start > m_end)
							{
								if(ep == TextPatternRangeEndpoint_Start)
									m_end = m_start;
								else
									m_start = m_end;
							}

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint ep, ITextRangeProvider* other,
						                                              TextPatternRangeEndpoint oep) override
						{
							auto* o = dynamic_cast<text_range*>(other);
							if(!o || o->m_node != m_node) return E_INVALIDARG;

							int to = oep == TextPatternRangeEndpoint_Start ? o->m_start : o->m_end;

							if(ep == TextPatternRangeEndpoint_Start)
							{
								m_start = to;
								if(m_end < m_start) m_end = m_start;
							}
							else
							{
								m_end = to;
								if(m_start > m_end) m_start = m_end;
							}

							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE Select() override
						{
							embed::view* v = m_s->view();
							if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

							if(m_s->a->in_tick) return UIA_E_TIMEOUT;

							if(!v->accessibility_text_select(m_node, m_start, m_end)) return UIA_E_INVALIDOPERATION;

							m_s->a->wake();
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE AddToSelection() override { return UIA_E_INVALIDOPERATION; }

						HRESULT STDMETHODCALLTYPE RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }

						HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL) override
						{
							embed::view* v = m_s->view();
							if(!v) return UIA_E_ELEMENTNOTAVAILABLE;

							if(m_s->a->in_tick) return UIA_E_TIMEOUT;

							int id = v->accessibility_text_node(m_node, m_start);
							v->accessibility_action(id ? id : m_node, embed::a11y_action::scroll_into_view);

							m_s->a->wake();
							return S_OK;
						}

						HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** out) override
						{
							*out = provider_array({});
							return *out ? S_OK : E_OUTOFMEMORY;
						}

					private:
						window_state* m_s;
						int m_node;
						int m_start;
						int m_end;
						std::atomic<ULONG> m_refs{1};

						// also clamps the range to the current text
						bool text(std::wstring& out)
						{
							embed::view* v = m_s->view();
							embed::a11y_text t;
							if(!v || !v->accessibility_text(m_node, t)) return false;

							out = std::move(t.text);
							int len = (int) out.size();

							m_start = std::max(0, std::min(m_start, len));
							m_end = std::max(m_start, std::min(m_end, len));

							return true;
						}
				};
			} // namespace

			ITextRangeProvider* make_text_range(window_state* s, int node, int start, int end)
			{
				return new text_range(s, node, start, end);
			}
		} // namespace uia
	} // namespace native
} // namespace yurba
