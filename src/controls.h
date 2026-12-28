#pragma once

#include <yurba/native/types.h>
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct ID3D11Texture2D;

namespace yurba
{
	namespace display
	{
		namespace d3d11
		{
			class device;
		}
	} // namespace display

	namespace native
	{
		enum class caption_button
		{
			none,
			minimize,
			maximize,
			close,
		};

		// The buttons at the top right of a frameless window. Pixels are the client area's.
		struct caption_buttons
		{
				window_controls look;
				bool shown = false;
				bool can_minimize = true;
				bool can_maximize = true;
				bool maximized = false;
				bool active = false;
				bool dark = false;
				caption_button hover = caption_button::none;
				caption_button pressed = caption_button::none;
				float scale = 1;
				int right = 0; // the client area's width
				int bottom = 0;

				// from left to right
				std::vector<caption_button> present() const;
				// empty: not there
				RECT bounds(caption_button b) const;
				// of all of them
				RECT strip() const;
				caption_button at(int x, int y) const;
				std::wstring name(caption_button b) const;

				// over what the strip has, premultiplied BGRA of strip()'s size
				bool paint(uint32_t* pixels) const;
				// over the page: frame gets the strip on top of page, which has the same size. shared: gpu is the engine's own
				// device. The caller holds gpu's lock.
				bool paint(ID3D11Texture2D* frame, ID3D11Texture2D* page, const display::d3d11::device& gpu, bool shared) const;
		};

		LRESULT hit_code(caption_button b);
		caption_button button_of_hit(WPARAM code);
		// false, true or {height, color, symbolColor}; what an object leaves out stays
		void controls_from(const json& j, window_controls& c);
	} // namespace native
} // namespace yurba
