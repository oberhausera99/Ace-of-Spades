// The server browser, in the spirit of the old buildandshoot.com list.
#include "serverlist.h"
#include "update.h"
#include <filesystem>
#include <fstream>

std::vector<ServerEntry> makeServers(const std::string& mapDir) {
	std::vector<ServerEntry> r;
	auto maps = listMaps(mapDir);
	// The rotation of the old aloha.pk server, as its description listed it in 2012.
	ServerEntry top;
	for (const char* n : {"minideckarena", "avstorage", "indiaarena", "generator2", "planeassault", "avseafort_aloha", "prisonbreak", "nuketown_aloha",
	                      "avsmallfortress", "facingworldsarena", "blueresort", "rigReloaded", "abandonedstronghold_aloha"})
		for (auto& i : maps)
			if (i.arena() && std::filesystem::u8path(i.file).stem().u8string() == n) {
				if (top.rotation.empty()) top.map = i.name;
				top.rotation.push_back(i.file);
			}
	top.name = "aloha.pk arena (top10)", top.mode = "arena";
	if (!top.rotation.empty()) r.push_back(top);
	for (bool arena : {true, false}) {
		std::vector<const MapInfo*> m;
		for (auto& i : maps)
			if (i.arena() == arena) m.push_back(&i);
		for (size_t i = 0; i < m.size(); i++) {
			ServerEntry e;
			e.mode = arena ? "arena" : "ctf";
			e.map = m[i]->name;
			e.name = std::string(arena ? "Botok Arénája" : "Botok CTF") + " | " + m[i]->name;
			for (size_t k = 0; k < m.size(); k++) e.rotation.push_back(m[(i + k) % m.size()]->file);
			r.push_back(e);
		}
	}
	const char* themes[3] = {"Zöld dombok", "Sivatag", "Téli hegyek"};
	for (int t = 0; t < 3; t++) {
		ServerEntry e;
		e.name = "Mindig új pálya | " + std::string(themes[t]);
		e.mode = "ctf", e.map = std::string(themes[t]) + " (véletlen)", e.theme = t;
		r.push_back(e);
	}
	return r;
}

void saveOption(const std::string& key, const std::string& value, const char* file) {
	std::ifstream in(file, std::ios::binary);
	std::string s((std::istreambuf_iterator<char>(in)), {}), out;
	in.close();
	bool done = false;
	for (size_t p = 0; p < s.size();) {
		size_t e = s.find('\n', p);
		std::string line = s.substr(p, e == std::string::npos ? e : e - p + 1);
		p += line.size();
		if (!done && line.rfind(key, 0) == 0 && line.find_first_not_of(" \t", key.size()) == line.find('=')) line = key + " = " + value + "\r\n", done = true;
		out += line;
	}
	if (!done) out += (out.empty() || out.back() == '\n' ? "" : "\r\n") + key + " = " + value + "\r\n";
	std::ofstream(file, std::ios::binary) << out;
}

#ifdef _WIN32
#include <windows.h>
#include <windowsx.h>

namespace {
std::wstring W(const std::string& s) {
	int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring w(n, 0);
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}
const char* LEVELS[5] = {"", "könnyű", "normál", "nehéz", "brutális"};
constexpr int WIDTH = 1080, HEIGHT = 720, LIST_TOP = 206, ROW = 50, LEFT = 40, RIGHT = 1026, BOTTOM = 700;

struct Browser {
	const std::vector<ServerEntry>& all;
	Config& cfg;
	std::vector<int> shown;
	int filter = 0, scroll = 0, sel = 0, hover = -1, mx = 0, my = 0, result = -1;
	bool done = false, dragging = false;
	float k = 1; // display scaling
	HWND wnd = nullptr;
	HBITMAP camo = nullptr;
	HFONT fTitle, fHead, fRow, fSmall;

	Browser(const std::vector<ServerEntry>& a, Config& c) : all(a), cfg(c) {}
	int s(float v) const { return (int)std::lround(v * k); }
	RECT box(float x, float y, float w, float h) const { return {s(x), s(y), s(x + w), s(y + h)}; }
	int viewHeight() const { return BOTTOM - LIST_TOP; }
	int maxScroll() const { return std::max(0, (int)shown.size() * ROW - viewHeight()); }
	void apply() {
		shown.clear();
		for (int i = 0; i < (int)all.size(); i++)
			if (!filter || all[i].mode == (filter == 1 ? "arena" : "ctf")) shown.push_back(i);
		sel = std::min(std::max(sel, 0), std::max(0, (int)shown.size() - 1));
		scroll = std::min(std::max(scroll, 0), maxScroll());
	}
	void reveal() {
		if (sel * ROW < scroll) scroll = sel * ROW;
		if ((sel + 1) * ROW > scroll + viewHeight()) scroll = (sel + 1) * ROW - viewHeight();
	}
	RECT tab(int i) const { return box(LEFT + i * 112.f, 116, 104, 34); }
	RECT fullBox() const { return box(396, 116, 160, 34); }
	RECT stepper(int which, int dir) const { return box((which ? 954.f : 726.f) + (dir > 0 ? 42 : 0), 116, 34, 34); }

	void fill(HDC dc, RECT r, COLORREF c) {
		SetDCBrushColor(dc, c);
		FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
	}
	void text(HDC dc, HFONT f, COLORREF c, RECT r, const std::string& t, UINT fmt = 0) {
		SelectObject(dc, f);
		SetTextColor(dc, c);
		std::wstring w = W(t);
		DrawTextW(dc, w.c_str(), (int)w.size(), &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | fmt);
	}
	void dim(HDC dc, RECT r, BYTE alpha) { // dark glass over the camouflage
		HDC m = CreateCompatibleDC(dc);
		HBITMAP b = CreateCompatibleBitmap(dc, 1, 1);
		HGDIOBJ old = SelectObject(m, b);
		SetPixel(m, 0, 0, RGB(8, 10, 5));
		BLENDFUNCTION bf{AC_SRC_OVER, 0, alpha, 0};
		AlphaBlend(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, m, 0, 0, 1, 1, bf);
		SelectObject(m, old);
		DeleteObject(b);
		DeleteDC(m);
	}
	bool over(const RECT& r) const { return PtInRect(&r, POINT{mx, my}); }

	void paint(HDC dc, int w, int h) {
		if (!camo) {
			std::vector<uint32_t> px;
			const int cell = 14, cw = w / cell + 1, ch = h / cell + 1;
			std::mt19937 r(75);
			std::vector<uint32_t> c(cw * ch);
			for (int y = 0; y < ch; y++)
				for (int x = 0; x < cw; x++) {
					float n = std::sin(x * .31f + std::sin(y * .23f) * 2) + std::sin(y * .37f + x * .11f) + (r() % 100) / 90.f - .5f;
					int g = 14 + r() % 10;
					c[y * cw + x] = n > 1 ? (38 + g) << 16 | (52 + g) << 8 | (16 + g / 2) : n > .1f ? (24 + g) << 16 | (36 + g) << 8 | (8 + g / 2) : n > -.8f ? (26 + g) << 16 | (22 + g) << 8 | (8 + g / 2) : g << 16 | g << 8 | g / 2;
				}
			px.resize(w * h);
			for (int y = 0; y < h; y++)
				for (int x = 0; x < w; x++) px[y * w + x] = c[y / cell * cw + x / cell];
			BITMAPINFO bi{};
			bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
			camo = CreateCompatibleBitmap(dc, w, h);
			SetDIBits(dc, camo, 0, h, px.data(), &bi, DIB_RGB_COLORS);
		}
		HDC bg = CreateCompatibleDC(dc);
		HGDIOBJ old = SelectObject(bg, camo);
		BitBlt(dc, 0, 0, w, h, bg, 0, 0, SRCCOPY);
		SelectObject(bg, old);
		DeleteDC(bg);
		SetBkMode(dc, TRANSPARENT);
		RECT panel = box(20, 0, WIDTH - 40, HEIGHT);
		dim(dc, panel, 178);
		text(dc, fTitle, RGB(226, 40, 32), box(LEFT, 14, 130, 56), "ACE");
		text(dc, fHead, RGB(225, 225, 225), box(LEFT + 112, 22, 40, 48), "OF");
		text(dc, fTitle, RGB(76, 156, 62), box(LEFT + 146, 14, 300, 56), "SPADES");
		text(dc, fSmall, RGB(170, 170, 160), box(LEFT, 68, 700, 24), "Válassz szervert, és kattints rá. A játékból kilépve (Esc, majd Y) ide térsz vissza.");

		const char* tabs[3] = {"Összes", "Aréna", "CTF"};
		for (int i = 0; i < 3; i++) {
			RECT r = tab(i);
			fill(dc, r, i == filter ? RGB(62, 98, 150) : over(r) ? RGB(50, 56, 44) : RGB(16, 18, 12));
			text(dc, fRow, RGB(235, 235, 235), r, tabs[i], DT_CENTER);
		}
		RECT f = fullBox();
		fill(dc, f, over(f) ? RGB(50, 56, 44) : RGB(16, 18, 12));
		fill(dc, box(404, 124, 18, 18), RGB(200, 200, 190));
		fill(dc, box(406, 126, 14, 14), cfg.fullscreen ? RGB(82, 174, 82) : RGB(16, 18, 12));
		text(dc, fSmall, RGB(235, 235, 235), box(430, 116, 124, 34), "Teljes képernyő");
		auto step = [&](int which, const std::string& label, const std::string& value) {
			float x = which ? 954.f : 726.f;
			text(dc, fSmall, RGB(170, 170, 160), box(x - 142, 108, 136, 24), label, DT_RIGHT);
			text(dc, fRow, RGB(255, 226, 90), box(x - 142, 128, 136, 24), value, DT_RIGHT);
			for (int d : {-1, 1}) {
				RECT r = stepper(which, d);
				fill(dc, r, over(r) ? RGB(74, 116, 172) : RGB(40, 62, 94));
				text(dc, fHead, RGB(255, 255, 255), r, d < 0 ? "–" : "+", DT_CENTER);
			}
		};
		step(0, "A botok ereje", LEVELS[cfg.difficulty]);
		step(1, "Csapatlétszám", std::to_string(cfg.perTeam) + " fő");

		struct { float x, w; const char* t; } col[5] = {{LEFT + 10, 80, "Slots"}, {LEFT + 96, 330, "Name"}, {500, 80, "Mode"}, {590, 200, "Map"}, {800, 70, "Version"}};
		for (auto& c : col) text(dc, fHead, RGB(255, 255, 255), box(c.x, 166, c.w + 20, 34), c.t);
		fill(dc, box(LEFT, 202, RIGHT - LEFT, 2), RGB(200, 200, 190));

		RECT clip = box(LEFT, LIST_TOP, RIGHT - LEFT, (float)viewHeight());
		HRGN rgn = CreateRectRgnIndirect(&clip);
		SelectClipRgn(dc, rgn);
		for (int i = 0; i < (int)shown.size(); i++) {
			float y = (float)(LIST_TOP + i * ROW - scroll);
			if (y > BOTTOM || y + ROW < LIST_TOP) continue;
			const ServerEntry& e = all[shown[i]];
			RECT row = box(LEFT, y, RIGHT - LEFT, ROW - 1);
			if (i == hover || i == sel) fill(dc, row, i == hover ? RGB(58, 86, 130) : RGB(34, 48, 70));
			COLORREF c = RGB(222, 222, 216);
			text(dc, fRow, c, box(col[0].x, y, col[0].w, ROW), std::to_string(cfg.perTeam * 2 - 1) + "/32");
			for (int f = 0; f < 3; f++) fill(dc, box(col[1].x, y + 18 + f * 5, 21, 5), f == 0 ? RGB(205, 42, 62) : f == 1 ? RGB(255, 255, 255) : RGB(67, 111, 77));
			text(dc, fRow, c, box(col[1].x + 30, y, col[1].w - 24, ROW), e.name);
			text(dc, fRow, c, box(col[2].x, y, col[2].w, ROW), e.mode);
			text(dc, fRow, c, box(col[3].x, y, col[3].w, ROW), e.map);
			text(dc, fRow, c, box(col[4].x, y, col[4].w, ROW), "0.75");
			RECT b = box(RIGHT - 146, y + 7, 136, ROW - 15);
			fill(dc, b, i == hover ? RGB(104, 204, 104) : RGB(82, 174, 82));
			POINT tri[3] = {{s(RIGHT - 122), s(y + 18)}, {s(RIGHT - 122), s(y + 32)}, {s(RIGHT - 110), s(y + 25)}};
			SelectObject(dc, GetStockObject(DC_BRUSH));
			SelectObject(dc, GetStockObject(NULL_PEN));
			SetDCBrushColor(dc, RGB(255, 255, 255));
			Polygon(dc, tri, 3);
			b.left = s(RIGHT - 104);
			text(dc, fRow, RGB(255, 255, 255), b, "Connect");
		}
		SelectClipRgn(dc, nullptr);
		DeleteObject(rgn);
		if (maxScroll()) {
			fill(dc, box(RIGHT + 6, LIST_TOP, 8, (float)viewHeight()), RGB(30, 32, 26));
			fill(dc, thumb(), dragging ? RGB(160, 160, 150) : RGB(105, 108, 98));
		}
	}
	RECT thumb() const {
		float v = (float)viewHeight(), len = v * v / (shown.size() * ROW), pos = maxScroll() ? (v - len) * scroll / maxScroll() : 0;
		return box(RIGHT + 6, LIST_TOP + pos, 8, len);
	}
	int rowAt(int x, int y) const {
		if (x < s(LEFT) || x >= s(RIGHT) || y < s(LIST_TOP) || y >= s(BOTTOM)) return -1;
		int i = (int)((y / k - LIST_TOP + scroll) / ROW);
		return i < (int)shown.size() ? i : -1;
	}
	void scrollTo(int y) {
		scroll = (int)((y / k - LIST_TOP) / viewHeight() * maxScroll());
		scroll = std::min(std::max(scroll, 0), maxScroll());
	}
	void choose(int i) {
		if (i >= 0 && i < (int)shown.size()) result = shown[i], done = true;
	}
	void press(int x, int y) {
		mx = x, my = y;
		for (int i = 0; i < 3; i++)
			if (over(tab(i))) filter = i, scroll = sel = 0, apply();
		if (over(fullBox())) cfg.fullscreen = !cfg.fullscreen, saveOption("teljeskepernyo", cfg.fullscreen ? "igen" : "nem");
		for (int d : {-1, 1}) {
			if (over(stepper(0, d))) cfg.difficulty = std::min(std::max(cfg.difficulty + d, 1), 4), saveOption("nehezseg", std::to_string(cfg.difficulty));
			if (over(stepper(1, d))) cfg.perTeam = std::min(std::max(cfg.perTeam + d, 1), 16), saveOption("csapatletszam", std::to_string(cfg.perTeam));
		}
		if (maxScroll() && over(box(RIGHT + 2, LIST_TOP, 18, (float)viewHeight()))) dragging = true, SetCapture(wnd), scrollTo(y);
	}
	void key(int vk) {
		if (vk == VK_ESCAPE) done = true;
		if (vk == VK_RETURN) choose(sel);
		int d = vk == VK_DOWN ? 1 : vk == VK_UP ? -1 : vk == VK_NEXT ? 9 : vk == VK_PRIOR ? -9 : 0;
		if (d) sel = std::min(std::max(sel + d, 0), (int)shown.size() - 1), reveal();
	}
};

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	Browser* b = (Browser*)GetWindowLongPtrW(h, GWLP_USERDATA);
	if (!b) return DefWindowProcW(h, m, w, l);
	switch (m) {
		case WM_CLOSE: b->done = true; return 0;
		case WM_ERASEBKGND: return 1;
		case WM_PAINT: {
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(h, &ps), mem = CreateCompatibleDC(dc);
			RECT r;
			GetClientRect(h, &r);
			HBITMAP bm = CreateCompatibleBitmap(dc, r.right, r.bottom);
			HGDIOBJ old = SelectObject(mem, bm);
			b->paint(mem, r.right, r.bottom);
			BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
			SelectObject(mem, old);
			DeleteObject(bm);
			DeleteDC(mem);
			EndPaint(h, &ps);
			return 0;
		}
		case WM_MOUSEMOVE:
			b->mx = GET_X_LPARAM(l), b->my = GET_Y_LPARAM(l);
			if (b->dragging) b->scrollTo(b->my);
			b->hover = b->dragging ? -1 : b->rowAt(b->mx, b->my);
			break;
		case WM_LBUTTONDOWN: b->press(GET_X_LPARAM(l), GET_Y_LPARAM(l)); break;
		case WM_LBUTTONUP: // on release, so that the click does not leak into the game
			if (b->dragging) b->dragging = false, ReleaseCapture();
			else b->choose(b->rowAt(GET_X_LPARAM(l), GET_Y_LPARAM(l)));
			break;
		case WM_MOUSEWHEEL:
			b->scroll = std::min(std::max(b->scroll - GET_WHEEL_DELTA_WPARAM(w) * ROW * 2 / 120, 0), b->maxScroll());
			b->hover = b->rowAt(b->mx, b->my);
			break;
		case WM_KEYDOWN: b->key((int)w); break;
		default: return DefWindowProcW(h, m, w, l);
	}
	InvalidateRect(h, nullptr, FALSE);
	return 0;
}
} // namespace

int pickServer(const std::vector<ServerEntry>& servers, Config& cfg, int selected) {
	Browser b(servers, cfg);
	static int filter = 0; // remembered between games
	b.filter = filter;
	b.apply();
	for (int i = 0; i < (int)b.shown.size(); i++)
		if (b.shown[i] == selected) b.sel = i;
	b.reveal();
	HINSTANCE inst = GetModuleHandleW(nullptr);
	static bool registered = false;
	if (!registered) {
		SetProcessDPIAware();
		WNDCLASSW wc{};
		wc.lpfnWndProc = proc, wc.hInstance = inst, wc.lpszClassName = L"AosSzerverlista";
		wc.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW), wc.hIcon = LoadIconW(nullptr, (LPCWSTR)IDI_APPLICATION);
		registered = RegisterClassW(&wc) != 0;
	}
	HDC screen = GetDC(nullptr);
	b.k = GetDeviceCaps(screen, LOGPIXELSX) / 96.f;
	ReleaseDC(nullptr, screen);
	RECT area;
	SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
	b.k = std::min(b.k, std::min((area.right - area.left - 20) / (float)WIDTH, (area.bottom - area.top - 50) / (float)HEIGHT));
	auto font = [&](float px, int weight) {
		return CreateFontW(-b.s(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
	};
	b.fTitle = font(44, 900), b.fHead = font(18, 700), b.fRow = font(16, 400), b.fSmall = font(14, 400);
	const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	RECT r{0, 0, b.s(WIDTH), b.s(HEIGHT)};
	AdjustWindowRect(&r, style, FALSE);
	int w = r.right - r.left, h = r.bottom - r.top;
	HWND wnd = CreateWindowW(L"AosSzerverlista", (L"Ace of Spades - szerverlista (" + std::to_wstring(VERSION) + L". v\u00e1ltozat)").c_str(), style, area.left + (area.right - area.left - w) / 2,
	                         area.top + std::max(0L, (area.bottom - area.top - h) / 2), w, h, nullptr, nullptr, inst, nullptr);
	b.wnd = wnd;
	SetWindowLongPtrW(wnd, GWLP_USERDATA, (LONG_PTR)&b);
	ShowWindow(wnd, SW_SHOWNORMAL);
	SetForegroundWindow(wnd);
	MSG msg;
	while (!b.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	DestroyWindow(wnd);
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
	for (HGDIOBJ o : {(HGDIOBJ)b.fTitle, (HGDIOBJ)b.fHead, (HGDIOBJ)b.fRow, (HGDIOBJ)b.fSmall, (HGDIOBJ)b.camo}) DeleteObject(o);
	filter = b.filter;
	return b.result;
}
#endif
