#include "game.h"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <zlib.h>

const WeaponInfo WEAPONS[3] = {
  {0.5f, 2.5f, 0.006f, 10, 50, 1, {49, 100, 33, 33}, 50, false},
  {0.1f, 2.5f, 0.012f, 30, 120, 1, {29, 75, 18, 18}, 34, false},
  {1.0f, 0.5f, 0.024f, 6, 48, 8, {27, 37, 16, 16}, 34, true},
};
static const uint32_t TEAM_COLOR[2] = {0x2F5FE0, 0x2FAF3F};
static const char* LEVEL[5] = {"", "könnyű", "normál", "nehéz", "brutális"};
static const char* BOT_NAMES[] = {"Digger", "Sapka", "Lapat", "OldTimer", "Bunker", "Fozelek", "Sniper_Pista",
  "Moha", "BlockBela", "Pajti", "xX_Asos_Xx", "Tekla", "Kavics", "Paprika", "Vakond", "Rozsda", "Godor", "Csakany",
  "Turbo", "Hangya", "Zsombi", "Mokus", "Kifli", "Retek", "Bodza", "Szoszke", "Panda", "Gombocz", "Lekvar",
  "Csoki", "Tarkony", "Pogacsa", "Hernyo", "Vodor", "Tunder", "Morzsa", "Bogancs", "Pixel", "Borz", "Csiga", "Doktor_Aso"};

// UTF-8 to code page 437, which the original client reads; letters missing from it get a close relative.
static std::string cp437(const std::string& s) {
	static const char* T[][2] = {{"á", "\xA0"}, {"é", "\x82"}, {"í", "\xA1"}, {"ó", "\xA2"}, {"ö", "\x94"}, {"ő", "\x94"}, {"ú", "\xA3"},
	  {"ü", "\x81"}, {"ű", "\x81"}, {"Á", "A"}, {"É", "\x90"}, {"Í", "I"}, {"Ó", "O"}, {"Ö", "\x99"}, {"Ő", "\x99"}, {"Ú", "U"}, {"Ü", "\x9A"}, {"Ű", "\x9A"}};
	std::string r;
	for (size_t i = 0; i < s.size(); i++) {
		if ((unsigned char)s[i] < 128) { r += s[i]; continue; }
		for (auto& t : T)
			if (s.compare(i, 2, t[0]) == 0) { r += t[1]; break; }
		while (i + 1 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80) i++;
	}
	return r;
}

// ---------------------------------------------------------------- networking
void Game::sendTo(ENetPeer* p, const Packet& k, bool rel) {
	if (p) {
		ENetPacket* q = enet_packet_create(k.d.data(), k.d.size(), rel ? ENET_PACKET_FLAG_RELIABLE : 0);
		if (enet_peer_send(p, 0, q) < 0) enet_packet_destroy(q);
	}
}
void Game::broadcast(const Packet& k, int except, bool rel) {
	for (auto& p : pl)
		if (p.used && p.peer && p.id != except) sendTo(p.peer, k, rel);
}
void Game::system(const std::string& msg, ENetPeer* only) {
	bool ascii = std::all_of(msg.begin(), msg.end(), [](char c) { return (unsigned char)c < 128; });
	Packet modern(17), classic(17);
	modern.b(0).b(2);
	if (!ascii) modern.b(0xFF); // UTF-8 marker understood by OpenSpades/ZeroSpades
	modern.s(msg);
	classic.b(0).b(2).s(cp437(msg));
	for (auto& p : pl)
		if (p.used && p.peer && (!only || p.peer == only)) sendTo(p.peer, p.modern ? modern : classic);
}
void Game::botChat(Player& p, const char* msg) {
	if (cfg.chatter) broadcast(Packet(17).b(p.id).b(0).s(msg));
}
int Game::humans() const {
	int n = 0;
	for (auto& p : pl) n += p.used && !p.bot;
	return n;
}

bool Game::start(const Config& c) {
	cfg = c;
	ENetAddress a;
	a.port = cfg.port;
	if (cfg.lan) a.host = ENET_HOST_ANY;
	else enet_address_set_host(&a, "127.0.0.1");
	host = enet_host_create(&a, 8, 1, 0, 0);
	if (!host) return false;
	enet_host_compress_with_range_coder(host);
	for (int i = 0; i < MAXP; i++) pl[i].id = i;
	nav.begin();
	newMap();
	return true;
}
void Game::shutdown() {
	nav.stop();
	if (!host) return;
	for (auto& p : pl)
		if (p.used && p.peer) enet_peer_disconnect_now(p.peer, 5);
	enet_host_flush(host);
	enet_host_destroy(host);
	host = nullptr;
}

void Game::newMap() {
	mapSerial = cfg.seed && !mapSerial ? cfg.seed : (uint32_t)rng()();
	map = Map();
	bool loaded = false;
	info = MapInfo();
	if (!cfg.rotation.empty()) {
		const std::string file = cfg.rotation[mapIndex++ % cfg.rotation.size()];
		std::ifstream f(std::filesystem::u8path(file), std::ios::binary);
		std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
		loaded = !d.empty() && map.fromVxl(d);
		if (!loaded) {
			printf("Nem sikerült betölteni a pályát: %s - helyette generálok egyet.\n", file.c_str());
			map = Map();
		} else info = readMapInfo(file), map.name = info.name, map.fog = info.fog;
	}
	if (!loaded) map.generate(mapSerial, cfg.theme >= 0 ? cfg.theme : (int)(mapSerial % 3));
	arena = loaded && info.arena();
	arena ? arenaLoad() : placeBases();
	nav.reset();
	navd.reset();
	nades.clear();
	roundEnd = nextNav = 0;
	for (int t = 0; t < 2; t++) teamScore[t] = 0, carrier[t] = -1;
	for (auto& p : pl) {
		p.score = 0, p.alive = false;
		if (p.peer && !p.modern) p.joined = false, p.team = 255; // the original client asks for the team again
	}
	printf("Pálya: %s (%u)\n", map.name.c_str(), mapSerial);
	balanceBots();
	for (auto& p : pl)
		if (p.used && p.peer) sendMap(p, true);
	if (arena) prepareRound(12);
	else
		for (auto& p : pl)
			if (p.active()) spawn(p);
}
static V3 onGround(const Map& m, float x, float y) { return {x, y, (float)m.top((int)x, (int)y)}; }
static V3 dryFlatSpot(const Map& map, float x, float y) {
	for (int tr = 0; tr < 4000; tr++) {
		float r = tr * .03f, a = tr * 2.4f, qx = x + r * std::cos(a), qy = y + r * std::sin(a);
		if (qx < 8 || qy < 8 || qx > 504 || qy > 504) continue;
		int z = map.top((int)qx, (int)qy);
		if (z >= 62 || z < 6) continue;
		int lo = 99, hi = 0; // reasonably flat, so not a tree or a wall
		for (int dx = -2; dx <= 2; dx++)
			for (int dy = -2; dy <= 2; dy++) {
				int q = map.top((int)qx + dx, (int)qy + dy);
				lo = std::min(lo, q), hi = std::max(hi, q);
			}
		if (hi - lo <= 2) return onGround(map, std::floor(qx) + .5f, std::floor(qy) + .5f);
	}
	return onGround(map, x, y);
}
static V3 settle(const Map& m, V3 p) {
	int x = (int)p.x, y = (int)p.y, z = (int)p.z;
	while (z > 1 && m.solid(x, y, z)) z--;
	while (z < 63 && !m.solid(x, y, z)) z++;
	return {p.x, p.y, (float)z};
}
void Game::placeFlag(int t) {
	if (info.flag[t].x > 0) {
		flagPos[t] = settle(map, info.flag[t]);
		return;
	}
	flagPos[t] = dryFlatSpot(map, basePos[t].x + (t ? -1 : 1) * rnd(8, 26), basePos[t].y + (rndi(0, 1) ? 1 : -1) * rnd(26, 60));
}
void Game::placeBases() {
	for (int t = 0; t < 2; t++) {
		basePos[t] = info.base[t].x > 0 ? settle(map, info.base[t]) : dryFlatSpot(map, t ? 402.5f : 110.5f, 256.5f);
		placeFlag(t);
	}
}
V3 Game::spawnPoint(int team) {
	for (int i = 0; i < 300; i++) {
		int x = (int)(basePos[team].x + (team ? 1 : -1) * rnd(-12, 48)), y = (int)(basePos[team].y + rnd(-44, 44));
		if (x < 4 || y < 4 || x > 507 || y > 507) continue;
		int z = map.top(x, y);
		if (z >= 62 || z < 5) continue;
		if (navd && navd->distance((1 - team) * NavData::LANES, x, y, z) == NavData::FAR_) continue; // treetop or closed-in spot
		int around = 63;
		for (int dx = -1; dx <= 1; dx++)
			for (int dy = -1; dy <= 1; dy++) around = std::min(around, std::abs(map.top(x + dx, y + dy) - z) > 2 ? 0 : 63);
		if (around) return {x + .5f, y + .5f, (float)z};
	}
	return basePos[team];
}

void Game::sendMap(Player& p, bool fresh) {
	std::vector<uint8_t> raw = map.toVxl();
	uLongf n = compressBound(raw.size());
	std::vector<uint8_t> z(n);
	compress2(z.data(), &n, raw.data(), raw.size(), 5);
	sendTo(p.peer, Packet(18).i(n));
	for (size_t o = 0; o < n; o += 8192) {
		Packet k(19);
		k.d.insert(k.d.end(), z.begin() + o, z.begin() + std::min<size_t>(o + 8192, n));
		sendTo(p.peer, k);
	}
	// The original client needs the players before the state data, the dead ones marked after it.
	for (auto& o : pl)
		if (o.used && o.joined && o.id != p.id)
			sendTo(p.peer, Packet(9).b(o.id).b(o.team).b(o.weapon).b(o.tool).i(o.score).c(o.blockColor).s(o.name));
	Packet s(15);
	s.b(p.id).c(map.fog).c(TEAM_COLOR[0]).c(TEAM_COLOR[1]).fixed("Blue", 10).fixed("Green", 10);
	s.b(0).b(teamScore[0]).b(teamScore[1]).b(cfg.captureLimit);
	s.b((carrier[1] >= 0 ? 1 : 0) | (carrier[0] >= 0 ? 2 : 0)); // bit0: team 0 holds team 1's intel
	for (int t = 0; t < 2; t++) {
		if (carrier[t] >= 0) {
			s.b(carrier[t]);
			for (int i = 0; i < 11; i++) s.b(0);
		} else s.v(flagPos[t]);
	}
	s.v(basePos[0]).v(basePos[1]);
	sendTo(p.peer, s);
	for (auto& o : pl) {
		if (!o.used || !o.joined || o.id == p.id) continue;
		if (fresh) continue; // everybody respawns right after this
		if (!o.alive && o.team < 2) sendTo(p.peer, Packet(16).b(o.id).b(o.id).b(KILL_CLASS).b(cfg.respawn));
		else if (o.input) sendTo(p.peer, Packet(3).b(o.id).b(o.input));
	}
}

void Game::service(int ms) {
	ENetEvent e;
	while (host && enet_host_service(host, &e, ms) > 0) {
		ms = 0;
		if (e.type == ENET_EVENT_TYPE_CONNECT) {
			if (e.data != 3) {
				enet_peer_disconnect(e.peer, 3);
				continue;
			}
			int id = -1;
			for (int i = 0; i < MAXP && id < 0; i++)
				if (!pl[i].used) id = i;
			if (id < 0) { // full: the weakest bot of the bigger team makes room
				int n[2] = {0, 0};
				for (auto& o : pl)
					if (o.active()) n[o.team]++;
				Player* w = nullptr;
				for (int k = 0; k < 2 && !w; k++) w = weakestBot((n[1] > n[0]) ^ k);
				if (w) id = w->id, removePlayer(*w);
			}
			if (id < 0) {
				enet_peer_disconnect(e.peer, 4);
				continue;
			}
			Player& p = pl[id];
			p = Player();
			p.id = id, p.used = true, p.peer = e.peer, p.team = 255;
			e.peer->data = &p;
			enet_peer_timeout(e.peer, 0, 10000, 30000);
			sendMap(p);
			// OpenSpades/ZeroSpades answer this, the original client ignores it, but only after the map.
			sendTo(p.peer, Packet(31).i(42));
		} else if (e.type == ENET_EVENT_TYPE_RECEIVE) {
			Player* p = (Player*)e.peer->data;
			if (p && p->used && p->peer == e.peer) onPacket(*p, e.packet->data, e.packet->dataLength);
			enet_packet_destroy(e.packet);
		} else if (e.type == ENET_EVENT_TYPE_DISCONNECT) {
			Player* p = (Player*)e.peer->data;
			if (p && p->used && p->peer == e.peer) {
				p->peer = nullptr;
				printf("%s kilépett.\n", p->name.c_str());
				removePlayer(*p);
				balanceBots();
			}
			e.peer->data = nullptr;
		}
	}
}

struct Reader {
	const uint8_t* d;
	size_t n, o = 1;
	bool ok = true;
	int b() { return o < n ? d[o++] : (ok = false, 0); }
	uint32_t i() { uint32_t v = 0; for (int k = 0; k < 4; k++) v |= (uint32_t)b() << (8 * k); return v; }
	float f() { uint32_t u = i(); float v; memcpy(&v, &u, 4); return v; }
	V3 v() { float x = f(), y = f(), z = f(); return {x, y, z}; }
	std::string s() { std::string r; while (o < n && d[o]) r += (char)d[o++]; return r; }
};

void Game::onPacket(Player& p, const uint8_t* d, size_t n) {
	if (!n) return;
	Reader r{d, n};
	switch (d[0]) {
		case 0: {
			V3 v = r.v();
			if (!r.ok || !v.finite() || !p.alive) break;
			if ((v - p.pos).len() > 12) { // too far off: put the client back where it should be
				sendTo(p.peer, Packet(0).v(p.pos));
				break;
			}
			p.pos = v;
		} break;
		case 1: {
			V3 v = r.v();
			if (r.ok && v.finite() && v.len2() > .01f) p.dir = v.norm();
		} break;
		case 3: {
			r.b();
			int in = r.b();
			if (r.ok && p.alive) setInput(p, in);
		} break;
		case 4: {
			r.b();
			int in = r.b();
			if (r.ok && p.alive) setWeaponInput(p, in);
		} break;
		case 5: { // the client reports whom it hit
			int id = r.b(), type = r.b();
			if (!r.ok || id >= MAXP || type > HIT_MELEE || !p.alive || roundEnd || (arena && phase != FIGHT)) break;
			Player& v = pl[id];
			if (!v.active() || !v.alive || v.team == p.team || (type == HIT_MELEE && (v.pos - p.pos).len() > 6)) break;
			int dmg = type == HIT_MELEE ? 80 : WEAPONS[p.weapon].dmg[type];
			damage(v, p, dmg, type == HIT_MELEE ? KILL_MELEE : type == HIT_HEAD ? KILL_HEADSHOT : KILL_WEAPON, p.pos);
		} break;
		case 6: {
			r.b();
			float fuse = r.f();
			V3 pos = r.v(), vel = r.v();
			if (!r.ok || !pos.finite() || !vel.finite() || p.grenades <= 0 || !p.active()) break;
			p.grenades--;
			fuse = std::isfinite(fuse) ? clampf(fuse, 0, 3) : 3;
			nades.push_back({pos, vel, fuse, p.id, p.team});
			broadcast(Packet(6).b(p.id).f(fuse).v(pos).v(vel), p.id);
		} break;
		case 7: {
			r.b();
			int t = r.b();
			if (r.ok && t <= 3 && p.alive) setTool(p, t);
		} break;
		case 8: {
			r.b();
			int b = r.b(), g = r.b(), rr = r.b();
			if (!r.ok) break;
			p.blockColor = rr << 16 | g << 8 | b;
			broadcast(Packet(8).b(p.id).c(p.blockColor), p.id);
		} break;
		case 9: {
			r.b();
			int team = r.b(), weapon = r.b();
			r.b();
			r.i();
			r.b(), r.b(), r.b();
			if (r.ok) onJoin(p, team, weapon, r.s());
		} break;
		case 13: {
			r.b();
			int act = r.b();
			I3 c{(int)r.i(), (int)r.i(), (int)r.i()};
			if (!r.ok || !p.alive || !Map::inXY(c.x, c.y) || c.z < 0 || c.z > 62) break;
			if (arena) break; // the classic arena servers allowed neither building nor digging
			V3 cv(c.x + .5f, c.y + .5f, c.z + .5f);
			if (act == 0) {
				if (p.blocks <= 0 || c.z > 61 || map.solid(c.x, c.y, c.z) || (cv - p.pos).len() > 8) break;
				p.blocks--;
				map.set(c.x, c.y, c.z, p.blockColor);
				broadcast(Packet(13).b(p.id).b(0).i(c.x).i(c.y).i(c.z));
			} else if (act == 1 || act == 2) {
				if ((cv - p.pos).len() > (act == 2 || p.tool == TOOL_SPADE ? 8 : 150)) break;
				if (act == 1 && p.tool == TOOL_SPADE) p.blocks = std::min(p.blocks + 1, 50);
				broadcast(Packet(13).b(p.id).b(act).i(c.x).i(c.y).i(c.z));
				if (act == 1) destroyCells({c});
				else destroyCells({{c.x, c.y, c.z - 1}, c, {c.x, c.y, c.z + 1}});
			}
		} break;
		case 14: {
			r.b();
			I3 a{(int)r.i(), (int)r.i(), (int)r.i()}, b{(int)r.i(), (int)r.i(), (int)r.i()};
			if (r.ok && p.alive && !arena) buildLine(p, a, b);
		} break;
		case 17: {
			r.b();
			int type = r.b();
			std::string s = r.s();
			if (s.empty() || !p.joined) break;
			if (s[0] == '/') {
				command(p, s.substr(1));
				break;
			}
			Packet k(17);
			k.b(p.id).b(type == 1 ? 1 : 0).s(s.substr(0, 200));
			for (auto& o : pl)
				if (o.used && o.peer && (type != 1 || o.team == p.team)) sendTo(o.peer, k);
		} break;
		case 32: // handshake answered: a modern client
			p.modern = true;
			break;
		case 28:
			// If a shot got lost on our side, the client still waits for an answer.
			if (p.clip >= WEAPONS[p.weapon].clip) p.clip = WEAPONS[p.weapon].clip - 1;
			startReload(p);
			break;
		case 29: {
			r.b();
			int t = r.b();
			if (!r.ok || !p.joined || t == p.team) break;
			t = t > 1 ? 255 : t;
			if (p.alive) dropFlag(p), kill(p, p.id, KILL_TEAM);
			p.team = t;
			balanceBots();
			if (t > 1) spawn(p);
			else if (arena) phase == FIGHT && onlyHuman(p) ? prepareRound(10) : spawn(p);
			else p.respawnAt = now + 1;
		} break;
		case 30: {
			r.b();
			int w = r.b();
			if (!r.ok || !p.joined || w > 2 || (w == p.weapon && p.nextWeapon < 0)) break;
			if (arena && phase != PREP) { // no need to die for it
				p.nextWeapon = w;
				if (p.alive) system("Az új fegyvert a következő körben kapod meg.", p.peer);
				break;
			}
			if (p.alive) {
				dropFlag(p), kill(p, p.id, KILL_CLASS);
				p.respawnAt = now + 1;
			}
			p.weapon = w;
		} break;
	}
}

void Game::command(Player& p, std::string line) {
	std::string cmd = line.substr(0, line.find(' ')), arg = line.size() > cmd.size() ? line.substr(cmd.size() + 1) : "";
	for (char& c : cmd) c = std::tolower((unsigned char)c);
	int n = atoi(arg.c_str());
	if (cmd == "nehezseg" || cmd == "szint" || cmd == "level") {
		if (n >= 1 && n <= 4) {
			cfg.difficulty = n;
			system(std::string("Nehézség: ") + LEVEL[n]);
		} else system("Használat: /szint 1-4 (1 könnyű, 2 normál, 3 nehéz, 4 brutális)", p.peer);
	} else if (cmd == "botok" || cmd == "bots") {
		if (n >= 1 && n <= MAXP / 2) {
			cfg.perTeam = n;
			balanceBots();
			system("Csapatonként " + std::to_string(n) + " játékos.");
		} else system("Használat: /botok 1-16 (játékos csapatonként)", p.peer);
	} else if (cmd == "palya" || cmd == "map") {
		if (!arg.empty()) nextMapNamed(arg);
		if (!roundEnd) system("Új pálya 3 másodperc múlva..."), roundEnd = now + 3;
	} else if (cmd == "kill" || cmd == "halal") {
		if (p.alive) dropFlag(p), kill(p, p.id, KILL_FALL);
	} else {
		system("/szint 1-4: a botok nehézsége   /botok 1-16: csapatlétszám", p.peer);
		system("/palya: következő pálya   /palya név: egy bizonyos pálya   /kill: újraéledés", p.peer);
	}
}

// ---------------------------------------------------------------- players
void Game::onJoin(Player& p, int team, int weapon, const std::string& name) {
	if (p.joined) return;
	p.name = name.substr(0, 15);
	if (p.name.empty()) p.name = "Deuce";
	p.weapon = weapon > 2 ? 0 : weapon;
	p.team = team > 1 ? 255 : team;
	p.joined = true;
	printf("%s csatlakozott.\n", p.name.c_str());
	balanceBots();
	if (arena && p.team < 2 && onlyHuman(p)) prepareRound(12);
	else spawn(p);
	if (arena) {
		system("Üdv, " + p.name + "! Aréna: körönként egy életed van, az utolsó talpon maradt csapat nyer.", p.peer);
		system("Pálya: " + map.name + (info.author.empty() ? "" : ", készítette: " + info.author), p.peer);
	} else system("Üdv, " + p.name + "! Szerezd meg az ellenfél aktatáskáját, és vidd haza a sátrunkhoz!", p.peer);
	system(std::string("Botok: ") + LEVEL[cfg.difficulty] + ". Parancsok: /segitseg", p.peer);
}
void Game::spawn(Player& p) {
	if (arena && phase == FIGHT && p.team < 2) return spawnDead(p);
	if (p.nextWeapon >= 0) p.weapon = p.nextWeapon, p.nextWeapon = -1;
	V3 at = p.team > 1 ? V3(256, 256, 20) : arena ? arenaSpawn(p.team) : spawnPoint(p.team);
	p.alive = p.team < 2;
	p.pos = at + V3(0, 0, -2.4f);
	p.vel = V3();
	p.input = p.winput = 0;
	p.tool = TOOL_WEAPON;
	p.airborne = p.wade = p.lastJump = p.reloading = false;
	p.hp = 100, p.grenades = 3, p.blocks = 50;
	p.clip = WEAPONS[p.weapon].clip, p.stock = WEAPONS[p.weapon].stock;
	p.nextShot = 0, p.lastRestock = now;
	p.dir = V3(p.team == 1 ? -1.f : 1.f, 0, 0);
	broadcast(Packet(12).b(p.id).b(p.weapon).b(p.team).v(at).s(p.name));
	if (p.bot) {
		uint32_t t = TEAM_COLOR[p.team & 1];
		p.blockColor = ((t >> 1) & 0x7F7F7F) + 0x202020 + rndi(0, 24) * 0x010101;
		broadcast(Packet(8).b(p.id).c(p.blockColor));
		botSpawned(*this, p);
	}
}
int Game::addBot(int team) {
	for (auto& p : pl) {
		if (p.used) continue;
		int id = p.id;
		p = Player();
		p.id = id, p.used = p.bot = p.joined = true, p.team = team;
		for (int tries = 0; tries < 200; tries++) {
			p.name = BOT_NAMES[rndi(0, (int)(sizeof BOT_NAMES / sizeof *BOT_NAMES) - 1)];
			bool dup = false;
			for (auto& o : pl) dup |= o.used && o.id != id && o.name == p.name;
			if (!dup) break;
		}
		int w = rndi(0, 9);
		p.weapon = w < 5 ? 0 : w < 8 ? 1 : 2;
		int defenders = 0, rovers = 0;
		for (auto& o : pl)
			if (o.bot && o.used && o.id != id && o.team == team) defenders += o.ai.role == 1, rovers += o.ai.role == 2;
		p.ai.role = defenders < cfg.perTeam / 4 ? 1 : rovers < cfg.perTeam / 4 ? 2 : 0;
		p.ai.lane = rndi(0, NavData::LANES - 1);
		p.ai.skill = rnd(.75f, 1.3f);
		return id;
	}
	return -1;
}
void Game::removePlayer(Player& p) {
	if (p.alive) dropFlag(p);
	if (p.joined) broadcast(Packet(20).b(p.id));
	p.used = p.alive = p.joined = false;
	p.team = 255;
}
Player* Game::weakestBot(int team) {
	Player* w = nullptr;
	for (auto& p : pl)
		if (p.active() && p.bot && p.team == team && (!w || (w->alive && !p.alive) || (w->alive == p.alive && p.score < w->score))) w = &p;
	return w;
}
void Game::balanceBots() {
	int n[2] = {0, 0}, free = -1; // one slot is kept for the player who is about to arrive
	for (auto& p : pl) {
		if (p.active()) n[p.team]++;
		free += !p.used;
	}
	for (auto& p : pl)
		if (p.used && !p.bot) {
			free++; // already here
			break;
		}
	for (int t = 0; t < 2; t++) // first make room, then fill up
		for (; n[t] > cfg.perTeam; n[t]--, free++) {
			Player* w = weakestBot(t);
			if (!w) break;
			removePlayer(*w);
		}
	for (; free > 0; free--) {
		int t = n[1] < n[0];
		if (n[t] >= cfg.perTeam) break;
		int id = addBot(t);
		if (id < 0) break;
		n[t]++;
		if (arena && phase == FIGHT) spawnDead(pl[id]);
		else spawn(pl[id]);
	}
}

void Game::setInput(Player& p, uint8_t in) {
	if (in == p.input) return;
	if ((in ^ p.input) & IN_CROUCH) {
		if (!p.bot && p.airborne) { // people tuck their legs up in the air: the eyes stay put
		} else if (in & IN_CROUCH) p.pos.z += .9f;
		else { // standing up needs headroom
			float x1 = p.pos.x + .45f, x2 = p.pos.x - .45f, y1 = p.pos.y + .45f, y2 = p.pos.y - .45f;
			auto cl = [&](float z) { return map.clipBox(x1, y1, z) || map.clipBox(x2, y1, z) || map.clipBox(x1, y2, z) || map.clipBox(x2, y2, z); };
			if (p.bot && !p.airborne && cl(p.pos.z - 1.35f)) in |= IN_CROUCH;
			else p.pos.z -= .9f;
		}
	}
	if (in == p.input) return;
	p.input = in;
	broadcast(Packet(3).b(p.id).b(in), p.id);
}
void Game::setWeaponInput(Player& p, uint8_t in) {
	if (in == p.winput) return;
	bool pressed = (in & 1) && !(p.winput & 1);
	p.winput = in;
	broadcast(Packet(4).b(p.id).b(in), p.id);
	if (pressed) updateWeapon(p); // so that a very short click still counts
}
void Game::setTool(Player& p, int t) {
	if (t == p.tool) return;
	if (p.bot) setWeaponInput(p, 0);
	p.tool = t;
	broadcast(Packet(7).b(p.id).b(t), p.id);
}
void Game::startReload(Player& p) {
	const WeaponInfo& w = WEAPONS[p.weapon];
	if (!p.alive || p.reloading || p.clip >= w.clip || p.stock <= 0) return;
	p.reloading = true;
	p.reloadEnd = now + w.reload;
	broadcast(Packet(28).b(p.id).b(p.clip).b(p.stock), p.id);
}
void Game::updateWeapon(Player& p) {
	const WeaponInfo& w = WEAPONS[p.weapon];
	bool firing = (p.winput & 1) && p.tool == TOOL_WEAPON && p.clip > 0;
	if (firing && p.reloading && w.perShell) p.reloading = false;
	if (firing && !p.reloading && now >= p.nextShot) {
		p.clip--;
		p.nextShot = std::max(p.nextShot + w.delay, now + w.delay - 1 / 60.f);
		p.lastShotTime = now;
		if (p.bot) fireBotWeapon(p);
	}
	if (p.reloading && now >= p.reloadEnd) {
		int take = w.perShell ? 1 : std::min(w.clip - p.clip, p.stock);
		p.clip += take, p.stock -= take;
		p.reloading = w.perShell && p.clip < w.clip && p.stock > 0;
		p.reloadEnd = now + w.reload;
		if (p.peer) sendTo(p.peer, Packet(28).b(p.id).b(p.clip).b(p.stock));
		else if (p.reloading) broadcast(Packet(28).b(p.id).b(p.clip).b(p.stock));
	}
}

static bool rayBox(V3 o, V3 d, V3 lo, V3 hi, float& t) {
	float a = 0, b = 1e9f, O[3] = {o.x, o.y, o.z}, D[3] = {d.x, d.y, d.z}, L[3] = {lo.x, lo.y, lo.z}, H[3] = {hi.x, hi.y, hi.z};
	for (int i = 0; i < 3; i++) {
		if (std::fabs(D[i]) < 1e-9f) {
			if (O[i] < L[i] || O[i] > H[i]) return false;
			continue;
		}
		float t1 = (L[i] - O[i]) / D[i], t2 = (H[i] - O[i]) / D[i];
		a = std::max(a, std::min(t1, t2)), b = std::min(b, std::max(t1, t2));
	}
	t = a;
	return a <= b;
}
void Game::fireBotWeapon(Player& p) {
	const WeaponInfo& w = WEAPONS[p.weapon];
	float spread = w.spread;
	if (p.winput & 2) spread /= 2;
	if (p.crouching() && p.weapon != 2) spread /= 2;
	stats.shots++;
	int dmg[MAXP] = {0};
	bool head[MAXP] = {false}, brokeBlock = false;
	for (int k = 0; k < w.pellets; k++) {
		V3 d = (p.dir + V3(rnd(-1, 1) + rnd(-1, 1), rnd(-1, 1) + rnd(-1, 1), rnd(-1, 1) + rnd(-1, 1)) * spread).norm();
		I3 cell;
		float wall = 128, best = 128;
		bool hitWall = map.raycast(p.pos, d, 128, &cell, &wall);
		if (hitWall) best = wall;
		int who = -1, part = 0;
		for (auto& o : pl) {
			if (!o.active() || !o.alive || o.team == p.team) continue;
			bool cr = o.crouching();
			float e = o.pos.z, tz = cr ? .15f : .2f, t;
			V3 c(o.pos.x, o.pos.y, e);
			struct { float r, a, b; int part; } box[3] = {
			  {.3f, cr ? -.45f : -.4f, cr ? .15f : .2f, HIT_HEAD}, {.42f, tz, cr ? .85f : 1.1f, HIT_TORSO}, {.38f, cr ? .85f : 1.1f, cr ? 1.35f : 2.25f, HIT_LEGS}};
			for (auto& b : box)
				if (rayBox(p.pos, d, c + V3(-b.r, -b.r, b.a), c + V3(b.r, b.r, b.b), t) && t < best) best = t, who = o.id, part = b.part;
		}
		if (who >= 0) {
			dmg[who] += w.dmg[part];
			head[who] |= part == HIT_HEAD;
		} else if (hitWall && !brokeBlock && cell.z < 62 && !arena && rnd() < (p.weapon ? .3f : .5f)) {
			// roughly every 2nd-3rd bullet removes the block it lands in
			brokeBlock = true;
			broadcast(Packet(13).b(p.id).b(1).i(cell.x).i(cell.y).i(cell.z));
			destroyCells({cell});
		}
	}
	for (auto& o : pl)
		if (dmg[o.id]) stats.hits++, damage(o, p, dmg[o.id], head[o.id] ? KILL_HEADSHOT : KILL_WEAPON, p.pos);
}

void Game::damage(Player& v, Player& by, int amount, int type, V3 from) {
	if (!v.alive || roundEnd || (arena && phase != FIGHT)) return;
	v.hp -= amount;
	v.lastHurt = now;
	if (v.hp <= 0) {
		kill(v, by.id, type);
		return;
	}
	if (v.peer) sendTo(v.peer, Packet(5).b(v.hp).b(type == KILL_FALL ? 0 : 1).v(from));
	if (v.bot && by.id != v.id) botHurt(*this, v, by.id);
}
void Game::kill(Player& v, int by, int type) {
	dropFlag(v);
	v.alive = false;
	v.hp = 0;
	v.reloading = false;
	v.input = v.winput = 0;
	int wait = arena ? 0 : cfg.respawn;
	v.respawnAt = arena && phase != PREP ? 1e9f : now + wait;
	broadcast(Packet(16).b(v.id).b(by).b(type).b(wait));
	if (type == KILL_FALL) stats.falls++;
	if (by == v.id) return;
	Player& k = pl[by];
	k.score++;
	stats.kills++;
	if (!k.bot) stats.humanKills++;
	if (!v.bot) stats.humanDeaths++;
	if (rnd() < .05f) {
		static const char* L[] = {"gg", "nice", "lol", "hehe", "szep volt", "ezt megkaptad", "gyere csak"};
		static const char* D[] = {"na neee", "hogyan??", "ezt nem hiszem el", "bosszu!", "szep loves", "wtf"};
		if (v.bot && rnd() < .5f) botChat(v, D[rndi(0, 5)]);
		else if (k.bot) botChat(k, L[rndi(0, 6)]);
	}
}

// ---------------------------------------------------------------- movement (port of the client's physics)
void Game::movePlayer(Player& p, float dt) {
	uint8_t in = p.input;
	if ((in & IN_JUMP) && !p.lastJump && p.onGround()) {
		p.lastJump = true;
		p.vel.z = -0.36f;
	} else if (!(in & IN_JUMP)) p.lastJump = false;
	float f = dt;
	if (p.airborne) f *= .1f;
	else if (in & IN_CROUCH) f *= .3f;
	else if ((p.tool == TOOL_WEAPON && (p.winput & 2)) || (in & IN_SNEAK)) f *= .5f;
	else if (in & IN_SPRINT) f *= 1.3f;
	if ((in & 3) && (in & 12)) f *= .70710678f;
	V3 right = V3(-p.dir.y, p.dir.x, 0).norm();
	if (in & IN_FWD) p.vel.x += p.dir.x * f, p.vel.y += p.dir.y * f;
	else if (in & IN_BACK) p.vel.x -= p.dir.x * f, p.vel.y -= p.dir.y * f;
	if (in & IN_LEFT) p.vel.x -= right.x * f, p.vel.y -= right.y * f;
	else if (in & IN_RIGHT) p.vel.x += right.x * f, p.vel.y += right.y * f;
	f = dt + 1;
	p.vel.z = (p.vel.z + dt) / f;
	if (p.wade) f = dt * 6 + 1;
	else if (!p.airborne) f = dt * 4 + 1;
	p.vel.x /= f, p.vel.y /= f;
	float fall = p.vel.z;
	boxClipMove(p, dt);
	if (p.vel.z == 0 && fall > .24f) {
		p.vel.x *= .5f, p.vel.y *= .5f;
		if (fall > .58f) {
			float d = fall - .58f;
			damage(p, p, (int)(d * d * 4096), KILL_FALL, p.pos);
		}
	}
}
void Game::boxClipMove(Player& p, float dt) {
	bool climb = false, cr = p.crouching();
	const float size = .45f;
	float offset = cr ? .45f : .9f, m = cr ? .9f : 1.35f, f = dt * 32, z;
	float nx = f * p.vel.x + p.pos.x, ny = f * p.vel.y + p.pos.y, nz = p.pos.z + offset;
	bool mayClimb = !cr && p.dir.z < .5f && !(p.input & IN_SPRINT);
	float bx = nx + (p.vel.x < 0 ? -size : size);
	auto xc = [&](float zz) { return map.clipBox(bx, p.pos.y - size, nz + zz) || map.clipBox(bx, p.pos.y + size, nz + zz); };
	for (z = m; z >= -1.36f && !xc(z);) z -= .9f;
	if (z < -1.36f) p.pos.x = nx;
	else if (mayClimb) {
		for (z = .35f; z >= -2.36f && !xc(z);) z -= .9f;
		if (z < -2.36f) p.pos.x = nx, climb = true;
		else p.vel.x = 0;
	} else p.vel.x = 0;
	float by = ny + (p.vel.y < 0 ? -size : size);
	auto yc = [&](float zz) { return map.clipBox(p.pos.x - size, by, nz + zz) || map.clipBox(p.pos.x + size, by, nz + zz); };
	for (z = m; z >= -1.36f && !yc(z);) z -= .9f;
	if (z < -1.36f) p.pos.y = ny;
	else if (mayClimb && !climb) {
		for (z = .35f; z >= -2.36f && !yc(z);) z -= .9f;
		if (z < -2.36f) p.pos.y = ny, climb = true;
		else p.vel.y = 0;
	} else if (!climb) p.vel.y = 0;
	if (climb) {
		p.vel.x *= .5f, p.vel.y *= .5f;
		nz--;
		m = -1.35f;
	} else {
		if (p.vel.z < 0) m = -m;
		nz += p.vel.z * f;
	}
	p.airborne = true;
	float x1 = p.pos.x + size, x2 = p.pos.x - size, y1 = p.pos.y + size, y2 = p.pos.y - size;
	if (map.clipBox(x2, y2, nz + m) || map.clipBox(x2, y1, nz + m) || map.clipBox(x1, y2, nz + m) || map.clipBox(x1, y1, nz + m)) {
		if (p.vel.z >= 0) {
			p.wade = p.pos.z > 61;
			p.airborne = false;
		}
		p.vel.z = 0;
	} else p.pos.z = nz - offset;
}

// ---------------------------------------------------------------- world changes
void Game::destroyCells(const std::vector<I3>& cells) {
	std::vector<I3> gone;
	for (const I3& c : cells) {
		if (!Map::inXY(c.x, c.y) || c.z < 0 || c.z >= (cells.size() == 1 ? 63 : 62) || !map.solid(c.x, c.y, c.z)) continue;
		map.clear(c.x, c.y, c.z);
		gone.push_back(c);
	}
	map.collapseAround(gone);
}
void Game::digAt(Player& p, I3 c) {
	broadcast(Packet(13).b(p.id).b(2).i(c.x).i(c.y).i(c.z));
	destroyCells({{c.x, c.y, c.z - 1}, c, {c.x, c.y, c.z + 1}});
	stats.digs++;
}
bool Game::buildLine(Player& p, I3 a, I3 b) {
	for (const I3& c : {a, b})
		if (!Map::inXY(c.x, c.y) || c.z < 0 || c.z > 61 || (V3(c.x + .5f, c.y + .5f, c.z + .5f) - p.pos).len() > (p.bot ? 9 : 60)) return false;
	auto cells = cubeLine(a, b, 50);
	if ((int)cells.size() > p.blocks) return false;
	bool attached = false;
	for (const I3& c : cells) {
		attached |= map.hasNeighbour(c.x, c.y, c.z);
		if (p.bot)
			for (auto& o : pl)
				if (o.alive && std::fabs(c.x + .5f - o.pos.x) < 1 && std::fabs(c.y + .5f - o.pos.y) < 1 && c.z + 1 > o.pos.z - .5f && c.z < o.feet()) return false;
	}
	if (!attached) return false;
	for (const I3& c : cells)
		if (!map.solid(c.x, c.y, c.z)) map.set(c.x, c.y, c.z, p.blockColor);
	p.blocks -= (int)cells.size();
	broadcast(Packet(14).b(p.id).i(a.x).i(a.y).i(a.z).i(b.x).i(b.y).i(b.z));
	return true;
}
void Game::throwGrenade(Player& p, V3 vel, float fuse) {
	if (p.grenades <= 0) return;
	p.grenades--;
	stats.nades++;
	V3 pos = p.pos + vel.norm() * .1f;
	nades.push_back({pos, vel, fuse, p.id, p.team});
	broadcast(Packet(6).b(p.id).f(fuse).v(pos).v(vel));
}
void Game::updateGrenades(float dt) {
	for (size_t i = 0; i < nades.size();) {
		Grenade& g = nades[i];
		g.fuse -= dt;
		if (g.fuse < 0) {
			Grenade e = g;
			nades.erase(nades.begin() + i);
			explode(e);
			continue;
		}
		V3 old = g.pos;
		g.vel.z += dt;
		g.pos = g.pos + g.vel * (dt * 32);
		I3 a{(int)std::floor(g.pos.x), (int)std::floor(g.pos.y), (int)std::floor(g.pos.z)};
		I3 b{(int)std::floor(old.x), (int)std::floor(old.y), (int)std::floor(old.z)};
		if (map.clipWorld(a.x, a.y, a.z)) {
			if (a.z != b.z && ((a.x == b.x && a.y == b.y) || !map.clipWorld(a.x, a.y, b.z))) g.vel.z = -g.vel.z;
			else if (a.x != b.x && ((a.y == b.y && a.z == b.z) || !map.clipWorld(b.x, a.y, a.z))) g.vel.x = -g.vel.x;
			else if (a.y != b.y && ((a.x == b.x && a.z == b.z) || !map.clipWorld(a.x, b.y, a.z))) g.vel.y = -g.vel.y;
			g.pos = old;
			g.vel = g.vel * .36f;
		}
		i++;
	}
}
void Game::explode(const Grenade& g) {
	Player& by = pl[g.owner];
	for (auto& v : pl) {
		if (!v.active() || !v.alive || (v.team == g.team && v.id != g.owner)) continue;
		V3 d = v.pos - g.pos;
		if (std::fabs(d.x) >= 16 || std::fabs(d.y) >= 16 || std::fabs(d.z) >= 16 || !map.canSee(v.pos, g.pos)) continue;
		int dmg = std::min(100, (int)std::ceil(4096 / std::max(d.len2(), 1.f)));
		// the thrower may have left the game meanwhile
		damage(v, by.used && by.joined ? by : v, dmg, KILL_GRENADE, g.pos);
	}
	I3 c{(int)std::floor(g.pos.x), (int)std::floor(g.pos.y), (int)std::floor(g.pos.z)};
	if (!Map::inXY(c.x, c.y) || c.z < 0 || c.z > 63) return;
	if (arena) return;
	broadcast(Packet(13).b(g.owner).b(3).i(c.x).i(c.y).i(c.z));
	std::vector<I3> cells;
	for (int x = -1; x <= 1; x++)
		for (int y = -1; y <= 1; y++)
			for (int z = -1; z <= 1; z++) cells.push_back({c.x + x, c.y + y, c.z + z});
	destroyCells(cells);
}

// ---------------------------------------------------------------- capture the flag
void Game::dropFlag(Player& p) {
	for (int t = 0; t < 2; t++) {
		if (carrier[t] != p.id) continue;
		carrier[t] = -1;
		int x = (int)clampf(p.pos.x, 0, 511), y = (int)clampf(p.pos.y, 0, 511), z = std::max(0, (int)p.pos.z);
		while (z < 63 && !map.solid(x, y, z)) z++;
		flagPos[t] = V3(p.pos.x, p.pos.y, (float)z);
		broadcast(Packet(25).b(p.id).v(flagPos[t]));
	}
}
void Game::updateObjectives() {
	if (roundEnd || arena) return;
	for (auto& p : pl) {
		if (!p.active() || !p.alive) continue;
		V3 feet(p.pos.x, p.pos.y, p.feet());
		int foe = 1 - p.team;
		if (carrier[foe] < 0 && (flagPos[foe] - feet).len() < 3) {
			carrier[foe] = p.id;
			stats.pickups++;
			broadcast(Packet(24).b(p.id));
		}
		if ((basePos[p.team] - feet).len() < 3.5f) {
			if (carrier[foe] == p.id) {
				carrier[foe] = -1;
				teamScore[p.team]++;
				p.score += 10;
				stats.captures++;
				bool win = teamScore[p.team] >= cfg.captureLimit;
				broadcast(Packet(23).b(p.id).b(win));
				placeFlag(foe);
				broadcast(Packet(11).b(foe).b(0).v(flagPos[foe]));
				if (win) {
					system("Vége a körnek! Új pálya 10 másodperc múlva.");
					roundEnd = now + 10;
					return;
				}
			}
			if (now - p.lastRestock > 15 && (p.hp < 100 || p.stock < WEAPONS[p.weapon].stock || p.blocks < 50 || p.grenades < 3)) {
				p.lastRestock = now;
				p.hp = 100, p.grenades = 3, p.blocks = 50, p.stock = WEAPONS[p.weapon].stock;
				if (p.peer) sendTo(p.peer, Packet(26).b(p.id));
			}
		}
	}
	if (now >= nextSecond) { // things resting on destroyed ground fall down
		nextSecond = now + .5f;
		for (int t = 0; t < 2; t++)
			for (int k = 0; k < 2; k++) {
				V3& o = k ? basePos[t] : flagPos[t];
				if (!k && carrier[t] >= 0) continue;
				int x = (int)o.x, y = (int)o.y, z = (int)o.z;
				while (z < 63 && !map.solid(x, y, z)) z++;
				while (z > 1 && map.solid(x, y, z - 1)) z--; // or get lifted by new blocks
				if (z != (int)o.z) {
					o.z = (float)z;
					broadcast(Packet(11).b(k * 2 + t).b(0).v(o));
				}
			}
	}
}

void Game::sendWorld() {
	Packet k(2);
	for (auto& p : pl) k.v(p.pos).v(p.dir);
	broadcast(k, -1, false);
}
void Game::tick(float dt) {
	now += dt;
	if (roundEnd && now >= roundEnd) newMap();
	if (now >= nextNav && nav.wantsInput()) {
		nextNav = now + .5f;
		NavInput in;
		in.bits = map.bits, in.seed = mapSerial;
		if (arena) arenaTargets(in);
		else for (int t = 0; t < 2 * NavData::LANES; t++) {
			int f = t / NavData::LANES;
			in.targets[t] = carrier[f] >= 0 ? V3(pl[carrier[f]].pos.x, pl[carrier[f]].pos.y, pl[carrier[f]].feet()) : flagPos[f];
			in.targets[t + 2 * NavData::LANES] = basePos[f];
		}
		nav.submit(std::move(in));
	}
	navd = nav.get();
	for (auto& p : pl) {
		if (!p.active()) continue;
		if (!p.alive) {
			if (now >= p.respawnAt && !roundEnd) spawn(p);
			continue;
		}
		if (p.bot) botThink(*this, p, dt);
		if (p.alive) updateWeapon(p);
		if (p.alive) movePlayer(p, dt);
	}
	updateGrenades(dt);
	updateObjectives();
	if (arena) arenaTick();
	if (now >= nextUpdate) {
		nextUpdate = now + 1 / 30.f;
		sendWorld();
	}
}
