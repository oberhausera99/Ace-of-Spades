#include "game.h"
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
	else if (k == "csapatletszam") c.perTeam = std::min(std::max(n, 1), 12);
	else if (k == "pontlimit") c.captureLimit = std::min(std::max(n, 1), 100);
	else if (k == "ujraeledes") c.respawn = std::min(std::max(n, 1), 60);
	else if (k == "taj") c.theme = v == "zold" ? 0 : v == "sivatag" ? 1 : v == "tel" ? 2 : -1;
	else if (k == "palya") c.mapFile = v;
	else if (k == "seed") c.seed = (unsigned)strtoul(v.c_str(), nullptr, 10);
	else if (k == "port") c.port = n;
	else if (k == "halozat") c.lan = yes;
	else if (k == "csevej") c.chatter = yes;
	else if (k == "jatek") c.gameExe = v;
	else if (k == "inditas") c.launch = yes;
	else printf("Ismeretlen beállítás: %s\n", k.c_str());
}

int main(int argc, char** argv) {
	std::string dir;
#ifdef _WIN32
	SetConsoleOutputCP(CP_UTF8);
	char path[MAX_PATH];
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	dir = path;
	dir = dir.substr(0, dir.find_last_of("\\/") + 1);
	SetCurrentDirectoryA(dir.c_str());
	SetConsoleTitleA("Ace of Spades - botszerver");
	timeBeginPeriod(1);
#endif
	setvbuf(stdout, nullptr, _IONBF, 0);
	Config cfg;
	std::ifstream ini("botok.ini");
	for (std::string line; std::getline(ini, line);) {
		line = trim(line);
		size_t e = line.find('=');
		if (line.empty() || line[0] == ';' || line[0] == '#' || e == std::string::npos) continue;
		setOption(cfg, trim(line.substr(0, e)), trim(line.substr(e + 1)));
	}
	float speedTest = 0;
	for (int i = 1; i < argc; i++) { // --kulcs=ertek
		std::string s = argv[i];
		size_t e = s.find('=');
		if (s.rfind("--szimulacio=", 0) == 0) speedTest = (float)atof(s.c_str() + 13), cfg.launch = false;
		else if (s.rfind("--", 0) == 0 && e != std::string::npos) setOption(cfg, s.substr(2, e - 2), s.substr(e + 1));
	}
	printf("=== Ace of Spades botszerver ===\n");
	if (enet_initialize() != 0) return 1;
	std::signal(SIGINT, [](int) { g_quit = 1; });
	auto game = std::make_unique<Game>();
	if (!game->start(cfg)) {
		printf("\nA %d-es port foglalt: valószínűleg már fut egy botszerver. Zárd be, és próbáld újra!\n", cfg.port);
#ifdef _WIN32
		if (cfg.launch) Sleep(8000);
#endif
		return 1;
	}
	const float DT = 1 / 60.f;
	if (speedTest > 0) { // headless bots-only match for testing, faster than real time
		while (!game->navd) game->nav.wantsInput() ? (void)game->tick(DT) : (void)std::this_thread::sleep_for(std::chrono::milliseconds(5)), game->navd = game->nav.get();
		float travelled = 0;
		std::vector<V3> last(Game::MAXP);
		for (int i = 0; game->now < speedTest; i++) {
			game->tick(DT);
			if (i % 60 == 0) {
				game->service(0);
				for (auto& p : game->pl) {
					float d = (p.pos - last[p.id]).len2D();
					if (p.alive && d < 12) travelled += d;
					last[p.id] = p.pos;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(12)); // let the route planner keep up
			}
		}
		auto& s = game->stats;
		printf("ido=%.0f kills=%d shots=%d hits=%d pickups=%d captures=%d score=%d:%d walls=%d nades=%d stuck=%d digs=%d falls=%d travelled=%.0f\n", game->now, s.kills, s.shots, s.hits, s.pickups,
		       s.captures, game->teamScore[0], game->teamScore[1], s.walls, s.nades, s.stuck, s.digs, s.falls, travelled);
		game->shutdown();
		return 0;
	}
	printf("%d botos csapatok, nehézség: %d. Cím: aos://16777343:%d\n", cfg.perTeam, cfg.difficulty, cfg.port);
#ifdef _WIN32
	HANDLE proc = nullptr;
	if (cfg.launch) {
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
		std::string cmd = "\"" + exe + "\" " + (base == "client.exe" ? "-" : "") + "aos://16777343:" + std::to_string(cfg.port);
		STARTUPINFOA si{};
		si.cb = sizeof si;
		PROCESS_INFORMATION pi{};
		if (CreateProcessA(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(), &si, &pi)) {
			proc = pi.hProcess;
			CloseHandle(pi.hThread);
			printf("A játék indul... Ezt az ablakot hagyd nyitva, a játékkal együtt magától bezárul.\n");
		} else printf("Nem találom a játékot (%s). Másold ezt a programot a client.exe mellé!\nAddig is fut a szerver, kézzel is csatlakozhatsz.\n", exe.c_str());
	}
#endif
	using clk = std::chrono::steady_clock;
	auto next = clk::now();
	auto step = std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(1 / 60.0));
	while (!g_quit) {
		game->service(1);
		auto t = clk::now();
		if (t - next > std::chrono::milliseconds(500)) next = t; // the computer slept
		while (next <= t) game->tick(DT), next += step;
#ifdef _WIN32
		if (proc && WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) break;
#endif
	}
	game->shutdown();
	enet_deinitialize();
	return 0;
}
