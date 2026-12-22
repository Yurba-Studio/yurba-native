#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace yurba
{
	namespace native
	{
		namespace uia
		{
			struct window_state;

			// returns 0 when DefWindowProc should handle it; creates state on first use
			LRESULT on_getobject(HWND hwnd, WPARAM wp, LPARAM lp, window_state*& state, void* app, int window_id);
			void after_update(window_state* state);
			// call on WM_DESTROY
			void destroy(HWND hwnd, window_state*& state);
		} // namespace uia
	} // namespace native
} // namespace yurba
