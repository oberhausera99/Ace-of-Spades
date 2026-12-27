#include "serverlist.h"
#include "update.h"
#include <chrono>
#include <csignal>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

static volatile std::sig_atomic_t g_quit = 0;

static std::string trim(std::string s) {
	size_t a = s.find_first_not_of(" \t\r\n\xEF\xBB\xBF"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
static void setOption(Config& c, const std::string& k, const std::string& v) {
	int n = atoi(v.c_str());
	bool yes = v == "igen" || v == "yes" || v == "1" || v == "true";
	if (k == "nehezseg") c.difficulty = std::min(std::max(n, 1), 4);
	else if (k == "csapatletszam") c.perTeam = std::min(std::max(n, 1), 16);
	else if (k == "pontlimit") c.captureLimit = std::min(std::max(n, 1), 100);
	else if (k == "ujraeledes") c.respawn = std::min(std::max(n, 1), 60);
	else if (k == "taj") c.theme = v == "zold" ? 0 : v == "sivatag" ? 1 : v == "tel" ? 2 : -1;
	else if (k == "palya") { if (!v.empty()) c.rotation = {v}; }
	else if (k == "seed") c.seed = (unsigned)strtoul(v.c_str(), nullptr, 10);
	else if (k == "port") c.port = n;
	else if (k == "teljeskepernyo") c.fullscreen = yes;
	else if (k == "halozat") c.lan = yes;
	else if (k == "csevej") c.chatter = yes;
	else if (k == "jatek") c.gameExe = v;
	else if (k == "inditas") c.launch = yes;
	else printf("Ismeretlen beállítás: %s\n", k.c_str());
}

#ifdef _WIN32
static void complain(const std::string& msg) {
	wchar_t w[1024] = {0};
	MultiByteToWideChar(CP_UTF8, 0, msg.c_str(), -1, w, 1023);
	MessageBoxW(nullptr, w, L"Ace of Spades botokkal", MB_ICONWARNING | MB_SETFOREGROUND);
}
// Stretches the window of the original client over its whole monitor, without a frame.
static BOOL CALLBACK coverScreen(HWND w, LPARAM pid) {
	DWORD owner = 0;
	GetWindowThreadProcessId(w, &owner);
	LONG style = GetWindowLongW(w, GWL_STYLE);
	MONITORINFO mi{};
	mi.cbSize = sizeof mi;
	RECT r;
	if (owner != (DWORD)pid || !IsWindowVisible(w) || IsIconic(w) || !(style & (WS_CAPTION | WS_POPUP)) || GetWindow(w, GW_OWNER)) return TRUE;
	wchar_t title[64] = {0};
	GetWindowTextW(w, title, 63);
	if (wcscmp(title, L"Ace of Spades") || !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi) || !GetWindowRect(w, &r)) return TRUE;
	bool framed = (style & WS_CAPTION) == WS_CAPTION;
	if (!framed && EqualRect(&r, &mi.rcMonitor)) return TRUE;
	if (IsZoomed(w)) ShowWindowAsync(w, SW_RESTORE);
	if (framed) SetWindowLongW(w, GWL_STYLE, (style & ~(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP);
	SetWindowPos(w, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
	             SWP_FRAMECHANGED | SWP_ASYNCWINDOWPOS | SWP_NOOWNERZORDER);
	return TRUE;
}
static HANDLE launchClient(const Config& cfg, bool& original) {
	std::string exe = cfg.gameExe;
	auto exists = [](const std::string& f) { return GetFileAttributesA(f.c_str()) != INVALID_FILE_ATTRIBUTES; };
	if (exe.empty() || exe == "auto") {
		exe = "client.exe";
		for (const char* c : {"ZeroSpades.exe", "C:\\Ace of Spades\\ZeroSpades.exe", "C:\\Ace of Spades\\client.exe", "client.exe"})
			if (exists(c)) exe = c; // the last match wins: the original client next to us comes first
	}
	// The original client only understands the address as a number, after a dash.
	size_t sl = exe.find_last_of("\\/");
	std::string folder = sl == std::string::npos ? "" : exe.substr(0, sl), base = exe.substr(sl == std::string::npos ? 0 : sl + 1);
	for (char& c : base) c = (char)tolower((unsigned char)c);
	original = base == "client.exe";
	std::string ini = (folder.empty() ? "" : folder + "\\") + "config.ini";
	if (original && cfg.fullscreen && exists(ini)) saveOption("windowed", "1", ini.c_str()); // we take care of the size
	std::string cmd = "\"" + exe + "\" " + (original ? "-" : "") + "aos://16777343:" + std::to_string(cfg.port);
	STARTUPINFOA si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	if (!CreateProcessA(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(), &si, &pi)) {
		complain("Nem találom a játékot (" + exe + ").\n\nMásold ezt a programot a client.exe mellé!");
		return nullptr;
	}
	CloseHandle(pi.hThread);
	return pi.hProcess;
}
#endif

// Headless bots-only match for testing, faster than real time.
static void simulate(Game& game, float seconds) {
	const float DT = 1 / 60.f;
	while (!game.navd) {
		if (game.nav.wantsInput()) game.tick(DT);
		else std::this_thread::sleep_for(std::chrono::milliseconds(5));
		game.navd = game.nav.get();
	}
	float travelled = 0;
	std::vector<V3> last(Game::MAXP);
	for (int i = 0; game.now < seconds; i++) {
		game.tick(DT);
		if (i % 60) continue;
		game.service(0);
		for (auto& p : game.pl) {
			float d = (p.pos - last[p.id]).len2D();
			if (p.alive && d < 12) travelled += d;
			last[p.id] = p.pos;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(12)); // let the route planner keep up
	}
	auto& s = game.stats;
	printf("ido=%.0f kills=%d shots=%d hits=%d pickups=%d captures=%d score=%d:%d walls=%d nades=%d stuck=%d digs=%d falls=%d travelled=%.0f korok=%d dontetlen=%d kornyezet=%d\n",
	       game.now, s.kills, s.shots, s.hits, s.pickups, s.captures, game.teamScore[0], game.teamScore[1], s.walls, s.nades, s.stuck, s.digs, s.falls, travelled, s.rounds, s.ties, s.env);
}

// Runs one server until the client is closed (or for ever without one).
static bool play(Config cfg, float simulation) {
	auto game = std::make_unique<Game>();
	game->verbose = simulation > 0;
	bool ok = game->start(cfg);
	for (int i = 0; !ok && cfg.launch && i < 20; i++) cfg.port++, ok = game->start(cfg); // somebody else has the port
	if (!ok) {
		printf("\nA %d-es port foglalt: valószínűleg már fut egy botszerver.\n", cfg.port);
		return false;
	}
	if (simulation > 0) {
		simulate(*game, simulation);
		game->shutdown();
		return true;
	}
	printf("%d botos csapatok, nehézség: %d. Cím: aos://16777343:%d\n", cfg.perTeam, cfg.difficulty, cfg.port);
#ifdef _WIN32
	HANDLE proc = nullptr;
	bool original = false;
	int frames = 0;
	if (cfg.launch && !(proc = launchClient(cfg, original))) {
		game->shutdown();
		return false;
	}
#endif
	using clk = std::chrono::steady_clock;
	auto next = clk::now();
	auto step = std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(1 / 60.0));
	while (!g_quit) {
		game->service(1);
		auto t = clk::now();
		if (t - next > std::chrono::milliseconds(500)) next = t; // the computer slept
		while (next <= t) game->tick(1 / 60.f), next += step;
#ifdef _WIN32
		if (proc && WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) break;
		if (original && cfg.fullscreen && ++frames % 100 == 0) EnumWindows(coverScreen, (LPARAM)GetProcessId(proc));
#endif
	}
#ifdef _WIN32
	if (proc) CloseHandle(proc);
#endif
	game->shutdown();
	return true;
}

int main(int argc, char** argv) {
#ifdef _WIN32
	wchar_t path[MAX_PATH];
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	if (wchar_t* e = wcsrchr(path, L'\\')) *e = 0;
	SetCurrentDirectoryW(path);
	timeBeginPeriod(1);
#endif
	Config cfg;
	std::string source = UPDATE_SOURCE;
	[[maybe_unused]] bool update = true, updated = false, oldSettings = true;
	std::string direct; // name of a server to start without showing the list
	std::ifstream ini("botok.ini");
	for (std::string line; std::getline(ini, line);) {
		line = trim(line);
		size_t e = line.find('=');
		if (line.empty() || line[0] == ';' || line[0] == '#' || e == std::string::npos) continue;
		std::string k = trim(line.substr(0, e)), v = trim(line.substr(e + 1));
		if (k == "teljeskepernyo") oldSettings = false;
		if (k == "frissites") update = v != "nem";
		else setOption(cfg, k, v);
	}
	ini.close();
	float simulation = 0;
	for (int i = 1; i < argc; i++) { // --kulcs=ertek
		std::string s = argv[i];
		size_t e = s.find('=');
		if (s.rfind("--szimulacio=", 0) == 0) simulation = (float)atof(s.c_str() + 13), cfg.launch = false;
		else if (s.rfind("--frissitve", 0) == 0) updated = true;
		else if (s.rfind("--frissitesforras=", 0) == 0) source = s.substr(18);
		else if (s.rfind("--szerver=", 0) == 0) direct = s.substr(10);
		else if (s.rfind("--", 0) == 0 && e != std::string::npos) setOption(cfg, s.substr(2, e - 2), s.substr(e + 1));
	}
#ifdef _WIN32
	if (!cfg.launch && !GetConsoleWindow() && AllocConsole()) { // server only: something has to be visible
		freopen("CONOUT$", "w", stdout);
		SetConsoleOutputCP(CP_UTF8);
		SetConsoleTitleA("Ace of Spades - botszerver");
	}
#endif
#ifdef _WIN32
	if (cfg.launch && update && !updated && updateFiles(source)) return 0;
	if (cfg.launch && oldSettings) { // a botok.ini from before 16 a side
		cfg.perTeam = 16;
		saveOption("csapatletszam", "16");
		saveOption("teljeskepernyo", "igen");
	}
#endif
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (enet_initialize() != 0) return 1;
	std::signal(SIGINT, [](int) { g_quit = 1; });
	auto servers = makeServers("palyak");
	auto use = [&](int i) {
		Config c = cfg;
		c.rotation = servers[i].rotation, c.theme = servers[i].theme;
		return c;
	};
	int chosen = -1;
	if (!direct.empty())
		for (int i = (int)servers.size() - 1; i >= 0; i--)
			if (servers[i].name.find(direct) != std::string::npos) chosen = i;
	bool ok = true;
#ifdef _WIN32
	if (cfg.launch && chosen < 0 && cfg.rotation.empty()) {
		for (int sel = 0; (sel = pickServer(servers, cfg, sel)) >= 0;) play(use(sel), 0);
	} else
#endif
		ok = play(chosen >= 0 ? use(chosen) : cfg, simulation);
	enet_deinitialize();
	return ok ? 0 : 1;
}
