#pragma once
#include "uia.h"
#include "native_impl.h"
#include "util.h"
#include <UIAutomation.h>
#include <unordered_map>
#include <vector>

namespace yurba
{
	namespace native
	{
		namespace uia
		{
			namespace embed = yurba::embed;

			class root_provider;

			struct window_state
			{
					app::impl* a = nullptr;
					int window_id = 0;
					HWND hwnd = nullptr;
					root_provider* root = nullptr; // holds one reference
					std::vector<embed::a11y_node> tree;
					std::unordered_map<int, int> index; // node id -> index in tree
					uint64_t version = 0;
					ULONGLONG built_at = 0;
					int focus = 0;
					uint64_t announced = 0;
					ULONGLONG announced_at = 0;
					bool gone = false;
					int field = 0;
					std::wstring field_text;
					int field_sel_start = -1;
					int field_sel_end = -1;

					embed::view* view()
					{
						if(gone) return nullptr;

						window* w = a->find(window_id);
						return w && w->internal()->view ? w->internal()->view.get() : nullptr;
					}

					const caption_buttons* controls() const
					{
						window* w = gone ? nullptr : a->find(window_id);
						return w ? &w->internal()->controls : nullptr;
					}

					// at most ten rebuilds a second unless forced
					bool refresh(bool force = false)
					{
						embed::view* v = view();
						if(!v) return false;

						uint64_t now_version = v->accessibility_version();
						ULONGLONG now = GetTickCount64();

						if(!tree.empty() && now_version == version) return true;
						if(!tree.empty() && !force && now - built_at < 100) return true;

						v->accessibility_tree(tree);

						version = now_version;
						built_at = now;

						index.clear();
						for(size_t i = 0; i < tree.size(); i++)
							index[tree[i].id] = (int) i;

						return true;
					}

					const embed::a11y_node* node(int id, int* at = nullptr)
					{
						if(!refresh()) return nullptr;

						auto it = index.find(id);

						if(it == index.end())
						{
							if(!refresh(true)) return nullptr;
							it = index.find(id);
							if(it == index.end()) return nullptr;
						}

						if(at) *at = it->second;
						return &tree[it->second];
					}

					// client px of the view -> screen
					RECT to_screen(int x, int y, int w, int h) const
					{
						POINT p = {x, y};
						ClientToScreen(hwnd, &p);
						return RECT{p.x, p.y, p.x + w, p.y + h};
					}
			};

			IRawElementProviderSimple* make_node(window_state* s, int id);
			ITextRangeProvider* make_text_range(window_state* s, int node, int start, int end);
			SAFEARRAY* provider_array(const std::vector<IUnknown*>& items);
		} // namespace uia
	} // namespace native
} // namespace yurba
