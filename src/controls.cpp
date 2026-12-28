#include "controls.h"
#include <yurba/display/d3d11.h>
#include <yurba/display/draw.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <optional>

namespace yurba
{
	namespace native
	{
		using Microsoft::WRL::ComPtr;
		namespace draw = yurba::display::draw;

		namespace
		{
			// where the buttons of a Windows title bar start, in DIPs from the window's right edge
			const float slots[] = {0, 47, 92, 138};
			const float symbol_size = 10;

			int px(float dips, float scale)
			{
				return (int) std::lround(dips * scale);
			}

			bool windows_11()
			{
				static const bool is = []
				{
					using version_fn = LONG(WINAPI*)(OSVERSIONINFOW*);
					const auto get = (version_fn) GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");

					OSVERSIONINFOW v{sizeof(v)};
					return get && get(&v) == 0 && v.dwBuildNumber >= 22000;
				}();

				return is;
			}

			bool high_contrast()
			{
				HIGHCONTRASTW hc{sizeof(hc)};
				return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
			}

			draw::color system_color(int index)
			{
				const COLORREF c = GetSysColor(index);
				return draw::color::rgb(GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c));
			}

			// #RGB, #RRGGBB or #RRGGBBAA
			std::optional<draw::color> parse_color(const std::string& text)
			{
				if(text.empty() || text[0] != '#') return std::nullopt;

				std::string hex = text.substr(1);
				if(hex.size() == 3) hex = {hex[0], hex[0], hex[1], hex[1], hex[2], hex[2]};
				if(hex.size() == 6) hex += "ff";
				if(hex.size() != 8 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return std::nullopt;

				const uint32_t v = (uint32_t) std::stoul(hex, nullptr, 16);
				return draw::color::rgb(v >> 8, (v & 0xff) / 255.f);
			}

			// the font Windows draws its own title bar buttons with
			struct symbol_font
			{
					ComPtr<IDWriteFontFace> face;
					float ascent = 1; // in ems

					symbol_font()
					{
						IDWriteFactory5* factory = draw::dwrite_factory();
						ComPtr<IDWriteFontCollection> fonts;
						if(!factory || FAILED(factory->GetSystemFontCollection(&fonts, FALSE))) return;

						for(const wchar_t* family_name : {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"})
						{
							UINT32 index = 0;
							BOOL exists = FALSE;
							ComPtr<IDWriteFontFamily> family;
							ComPtr<IDWriteFont> font;

							if(FAILED(fonts->FindFamilyName(family_name, &index, &exists)) || !exists) continue;
							if(FAILED(fonts->GetFontFamily(index, &family)) ||
							   FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
							                                       DWRITE_FONT_STYLE_NORMAL, &font)) ||
							   FAILED(font->CreateFontFace(&face)))
								continue;

							DWRITE_FONT_METRICS m;
							face->GetMetrics(&m);
							ascent = (float) m.ascent / m.designUnitsPerEm;
							return;
						}
					}
			};

			void draw_symbol(draw::context& c, caption_button b, bool restore, const RECT& r, float scale, const draw::color& color)
			{
				// whole pixels, rounded down as Windows does
				const float em = (float) px(symbol_size, scale);
				const float x = std::floor((r.left + r.right - em) / 2);
				const float y = std::floor((r.top + r.bottom - em) / 2);

				// a sharp line at any scale, the glyph's falls between pixels
				if(b == caption_button::minimize)
				{
					const float top = y + std::floor(em / 2);
					c.fill_rect({x, top, x + em, top + std::max(1.f, std::floor(scale))}, draw::paint::of(color));
					return;
				}

				static const symbol_font font;
				if(!font.face) return;

				const UINT32 code = b == caption_button::close ? 0xE8BB : restore ? 0xE923 : 0xE922;
				UINT16 glyph = 0;
				if(FAILED(font.face->GetGlyphIndicesW(&code, 1, &glyph)) || !glyph) return;

				const float advance = 0;

				draw::glyph_run run;
				run.face = font.face.Get();
				run.em = em;
				run.count = 1;
				run.glyphs = &glyph;
				run.advances = &advance;

				c.draw_glyphs({x, y + font.ascent * em}, run, draw::paint::of(color), color);
			}

			// The colors are those of the Windows theme (aero.msstyles, class DWMWindow).
			void draw_buttons(draw::context& c, const caption_buttons& s, int left)
			{
				const bool contrast = high_contrast();
				const bool eleven = windows_11();

				const auto fill = [&](const RECT& r, const draw::color& color)
				{
					c.fill_rect({(float) (r.left - left), (float) r.top, (float) (r.right - left), (float) r.bottom},
					            draw::paint::of(color));
				};

				draw::color symbol = contrast ? system_color(COLOR_WINDOWTEXT) : draw::color::rgb(s.dark ? 0xffffff : 0);
				bool light_symbol = s.dark;

				if(contrast)
				{
					fill(s.strip(), system_color(COLOR_WINDOW));
				}
				else
				{
					if(const auto own = parse_color(s.look.color)) fill(s.strip(), *own);

					if(const auto own = parse_color(s.look.symbol_color))
					{
						symbol = *own;
						light_symbol = own->r * 0.299f + own->g * 0.587f + own->b * 0.114f > 0.5f;
					}
				}

				for(const caption_button b : s.present())
				{
					const bool hot = s.hover == b && (s.pressed == caption_button::none || s.pressed == b);
					const bool down = hot && s.pressed == b;
					const RECT r = s.bounds(b);
					draw::color color = symbol;

					if(contrast)
					{
						if(hot) fill(r, system_color(COLOR_HIGHLIGHT));
						color = hot ? system_color(COLOR_HIGHLIGHTTEXT) : s.active ? symbol : system_color(COLOR_GRAYTEXT);
					}
					else if(hot && b == caption_button::close)
					{
						if(eleven)
							fill(r, down ? draw::color::rgb(0xc32b1b, 229 / 255.f) : draw::color::rgb(0xc42b1c));
						else
							fill(r, draw::color::rgb(0xe81123, down ? 0.6f : 1.f));

						color = draw::color::rgb(0xffffff);
					}
					else if(hot)
					{
						const float alpha = !eleven ? (down ? 51.f : 26.f) : light_symbol ? (down ? 11.f : 15.f) : (down ? 6.f : 10.f);
						fill(r, draw::color::rgb(light_symbol ? 0xffffff : 0, alpha / 255));
					}
					else if(!s.active)
					{
						color.a *= 0.4f;
					}

					draw_symbol(c, b, s.maximized, {r.left - left, r.top, r.right - left, r.bottom}, s.scale, color);
				}
			}
		} // namespace

		std::vector<caption_button> caption_buttons::present() const
		{
			std::vector<caption_button> out;
			if(!shown) return out;

			if(can_minimize) out.push_back(caption_button::minimize);
			if(can_maximize) out.push_back(caption_button::maximize);
			out.push_back(caption_button::close);

			return out;
		}

		RECT caption_buttons::bounds(caption_button b) const
		{
			const std::vector<caption_button> all = present();
			const auto it = std::find(all.begin(), all.end(), b);
			if(it == all.end()) return RECT{};

			const size_t slot = all.end() - it - 1;
			const UINT dpi = (UINT) std::lround(scale * 96);

			int height = px((float) look.height, scale);
			if(look.height <= 0)
			{
				height = GetSystemMetricsForDpi(SM_CYCAPTION, dpi) + GetSystemMetricsForDpi(SM_CYFRAME, dpi) +
				         GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
			}

			return RECT{std::max(0, right - px(slots[slot + 1], scale)), 0, std::max(0, right - px(slots[slot], scale)),
			            std::min(height, bottom)};
		}

		RECT caption_buttons::strip() const
		{
			const std::vector<caption_button> all = present();
			if(all.empty()) return RECT{};

			RECT r = bounds(all.front());
			r.right = right;

			return r;
		}

		caption_button caption_buttons::at(int x, int y) const
		{
			for(const caption_button b : present())
			{
				const RECT r = bounds(b);
				if(PtInRect(&r, {x, y})) return b;
			}

			return caption_button::none;
		}

		std::wstring caption_buttons::name(caption_button b) const
		{
			// Windows' own words for them, in its language
			static const HMENU menu = []
			{
				const HWND owner =
					CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP | WS_SYSMENU, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
				const HMENU system = GetSystemMenu(owner, FALSE);

				const HMENU copy = CreatePopupMenu();
				for(const UINT id : {SC_MINIMIZE, SC_MAXIMIZE, SC_RESTORE, SC_CLOSE})
				{
					wchar_t text[128] = L"";
					if(GetMenuStringW(system, id, text, (int) std::size(text), MF_BYCOMMAND)) AppendMenuW(copy, MF_STRING, id, text);
				}

				DestroyWindow(owner);
				return copy;
			}();

			UINT id = SC_CLOSE;
			std::wstring text = L"Close";
			if(b == caption_button::minimize)
			{
				id = SC_MINIMIZE;
				text = L"Minimize";
			}
			else if(b == caption_button::maximize)
			{
				id = maximized ? SC_RESTORE : SC_MAXIMIZE;
				text = maximized ? L"Restore" : L"Maximize";
			}

			wchar_t found[128] = L"";
			if(GetMenuStringW(menu, id, found, (int) std::size(found), MF_BYCOMMAND) > 0) text = found;

			// "&Close\tAlt+F4"
			text = text.substr(0, text.find(L'\t'));
			std::erase(text, L'&');

			return text;
		}

		bool caption_buttons::paint(uint32_t* pixels) const
		{
			const RECT r = strip();

			return draw::device::get().paint_pixels(pixels, r.right - r.left, r.bottom,
			                                        [&](draw::context& c) { draw_buttons(c, *this, r.left); });
		}

		bool caption_buttons::paint(ID3D11Texture2D* frame, ID3D11Texture2D* page, const display::d3d11::device& gpu, bool shared) const
		{
			const RECT r = strip();
			if(r.right <= r.left || r.bottom <= 0) return true;

			if(shared)
			{
				draw::context& c = draw::device::get().thread_context();

				draw::bitmap_options o;
				o.target = true;
				o.cannot_draw = true;
				if(const draw::bitmap_ptr target = c.create_bitmap(frame, o))
				{
					c.set_target(target.get());
					c.begin_draw();
					c.set_transform({});
					draw_buttons(c, *this, 0);
					const bool ok = c.end_draw();
					c.set_target(nullptr);

					return ok;
				}
			}

			// a device the drawing library can't draw on: the strip goes through memory
			D3D11_TEXTURE2D_DESC d;
			page->GetDesc(&d);
			d.Width = r.right - r.left;
			d.Height = r.bottom;
			d.BindFlags = 0;
			d.MiscFlags = 0;
			d.Usage = D3D11_USAGE_STAGING;
			d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

			ComPtr<ID3D11Texture2D> copy;
			if(FAILED(gpu.d3d()->CreateTexture2D(&d, nullptr, &copy))) return false;

			const D3D11_BOX from{(UINT) r.left, 0, 0, (UINT) r.right, (UINT) r.bottom, 1};
			gpu.context()->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, page, 0, &from);

			D3D11_MAPPED_SUBRESOURCE map;
			if(FAILED(gpu.context()->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;

			std::vector<uint32_t> pixels((size_t) d.Width * d.Height);
			for(UINT y = 0; y < d.Height; y++)
				memcpy(&pixels[(size_t) y * d.Width], (const char*) map.pData + (size_t) y * map.RowPitch, d.Width * 4);

			gpu.context()->Unmap(copy.Get(), 0);
			if(!paint(pixels.data())) return false;

			gpu.context()->UpdateSubresource(frame, 0, &from, pixels.data(), d.Width * 4, 0);
			return true;
		}

		LRESULT hit_code(caption_button b)
		{
			switch(b)
			{
			case caption_button::minimize:
				return HTMINBUTTON;
			case caption_button::maximize:
				return HTMAXBUTTON;
			case caption_button::close:
				return HTCLOSE;
			default:
				return HTCLIENT;
			}
		}

		caption_button button_of_hit(WPARAM code)
		{
			switch(code)
			{
			case HTMINBUTTON:
				return caption_button::minimize;
			case HTMAXBUTTON:
				return caption_button::maximize;
			case HTCLOSE:
				return caption_button::close;
			default:
				return caption_button::none;
			}
		}

		void controls_from(const json& j, window_controls& c)
		{
			if(j.is_object())
			{
				c.visible = j["visible"].boolean(true);
				c.height = j["height"].integer(c.height);
				if(j["color"].is_string()) c.color = j["color"].str();
				if(j["symbolColor"].is_string()) c.symbol_color = j["symbolColor"].str();
			}
			else
			{
				c.visible = j.boolean(c.visible);
			}
		}
	} // namespace native
} // namespace yurba
