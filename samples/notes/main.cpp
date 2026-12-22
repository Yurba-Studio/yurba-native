// development: yurba-native-notes.exe --dev --ui <YurbaNative>\samples\notes\ui
#include <yurba/native/native.h>
#include <windows.h>

namespace native = yurba::native;

static native::json stats(const std::string& text)
{
	int words = 0;
	int lines = text.empty() ? 0 : 1;
	int chars = 0;
	bool in_word = false;

	for(unsigned char c : text)
	{
		if((c & 0xC0) != 0x80) chars++;
		if(c == '\n') lines++;

		bool space = c == ' ' || c == '\n' || c == '\r' || c == '\t';
		if(!space && !in_word) words++;
		in_word = !space;
	}

	return native::json::object({{"words", words}, {"lines", lines}, {"chars", chars}});
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	native::app app({.name = "YurbaNative Notes", .id = "YurbaNativeNotes", .single_instance = true});
	if(!app.primary()) return 0;

	if(!app.ok())
	{
		MessageBoxW(nullptr, L"Direct3D 11 is not available.", L"YurbaNative Notes", MB_ICONERROR);
		return 1;
	}

	app.expose("notes.stats", [](const native::json& args) { return stats(args[0].str()); });

	native::window_options w;
	w.title = "Notes";
	w.width = 980;
	w.height = 660;
	w.min_width = 560;
	w.min_height = 380;
	w.frame = false;
	w.background = native::backdrop::mica;

	app.open(w);

	return app.run();
}
