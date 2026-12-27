// Arena, after the classic pyspades script: both teams wait behind gates, nobody
// comes back until the round is over, the last team standing scores.
#include "game.h"
#include <unordered_set>

static const uint32_t TEAM_FOG[2] = {0x2F5FE0, 0x2FAF3F};
static const V3 HIDDEN(0, 0, 63); // tents and intels are not needed
static constexpr int SERVER_ID = 32;
static constexpr float ROUND_TIME = 180;
static const int DIRS[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

int Game::aliveCount(int t) const {
	int n = 0;
	for (auto& p : pl) n += p.active() && p.alive && p.team == t;
	return n;
}
bool Game::onlyHuman(const Player& p) const {
	for (auto& o : pl)
		if (o.id != p.id && o.active() && !o.bot) return false;
	return true;
}
static bool standable(const Map& m, int x, int y, int z) { return Map::inXY(x, y) && z > 2 && z < 63 && m.solid(x, y, z) && !m.solid(x, y, z - 1) && !m.solid(x, y, z - 2) && !m.solid(x, y, z - 3); }
static int floorBelow(const Map& m, int x, int y, int z) {
	while (z > 0 && m.solid(x, y, z)) z--;
	while (z < 63 && !m.solid(x, y, z)) z++;
	return z;
}

void Game::arenaLoad() {
	auto key = [](const I3& c) { return (c.y * Map::N + c.x) * Map::D + c.z; };
	gates.clear();
	gatesOpen = false;
	std::unordered_set<int> seen;
	for (const I3& start : info.gates) {
		if (seen.count(key(start))) continue;
		if (!map.solid(start.x, start.y, start.z)) {
			if (verbose) printf("Nincs kapu itt: %d %d %d\n", start.x, start.y, start.z);
			continue;
		}
		Gate g;
		g.color = map.color[key(start)];
		std::vector<I3> todo{start};
		seen.insert(key(start));
		while (!todo.empty() && g.cells.size() < 20000) {
			I3 c = todo.back();
			todo.pop_back();
			g.cells.push_back(c);
			bool edge = false;
			for (auto& d : DIRS) {
				I3 n{c.x + d[0], c.y + d[1], c.z + d[2]};
				if (!Map::inXY(n.x, n.y) || n.z < 0 || n.z > 63 || !map.solid(n.x, n.y, n.z)) continue;
				if (map.color[key(n)] != g.color || n.z > 62) edge = true;
				else if (seen.insert(key(n)).second) todo.push_back(n);
			}
			if (edge) g.support.push_back(c);
		}
		// describe it with as few block lines as possible
		for (int axis = 0; axis < 3; axis++) {
			auto at = [&](const I3& c, int i) { return i == 0 ? c.x : i == 1 ? c.y : c.z; };
			auto cells = g.cells;
			std::sort(cells.begin(), cells.end(), [&](const I3& a, const I3& b) {
				for (int i : {(axis + 1) % 3, (axis + 2) % 3, axis})
					if (at(a, i) != at(b, i)) return at(a, i) < at(b, i);
				return false;
			});
			std::vector<std::pair<I3, I3>> lines;
			int len = 0;
			for (const I3& c : cells) {
				I3 want = lines.empty() ? I3{-9, -9, -9} : lines.back().second;
				(axis == 0 ? want.x : axis == 1 ? want.y : want.z)++;
				if (len && len < 40 && want == c) lines.back().second = c, len++;
				else lines.push_back({c, c}), len = 1;
			}
			if (!axis || lines.size() < g.lines.size()) g.lines = lines;
		}
		gates.push_back(g);
	}
	for (int t = 0; t < 2; t++) basePos[t] = flagPos[t] = HIDDEN;

	// Where can one get to from both spawns once the gates are gone?
	auto bits = map.bits;
	for (auto& g : gates)
		for (auto& c : g.cells) bits[c.y * Map::N + c.x] &= ~(1ull << c.z);
	NavData nd;
	nd.build(bits);
	std::vector<uint8_t> mark(nd.start.back(), 0);
	std::vector<V3> common;
	for (int t = 0; t < 2; t++) {
		struct Q { int x, y, L; };
		std::vector<Q> q;
		auto push = [&](int x, int y, int L) {
			int n = nd.nodeAt(x, y, L);
			if (n < 0 || (mark[n] >> t & 1) || (info.waterDamage && L == 64) || !info.inside(x + .5f, y + .5f)) return;
			mark[n] |= 1 << t;
			q.push_back({x, y, L});
		};
		for (auto& s : info.spawns[t]) push((int)s.x, (int)s.y, nd.levelNear((int)s.x, (int)s.y, floorBelow(map, (int)s.x, (int)s.y, (int)s.z), 3));
		for (size_t i = 0; i < q.size(); i++) {
			Q c = q[i];
			if (t == 1 && mark[nd.nodeAt(c.x, c.y, c.L)] == 3 && c.L < 62) common.push_back(V3(c.x + .5f, c.y + .5f, (float)c.L));
			for (int k = 0; k < 8; k++) {
				static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
				int x = c.x + DX[k], y = c.y + DY[k];
				if (!Map::inXY(x, y)) continue;
				for (uint64_t m = nd.stand[y * Map::N + x]; m; m &= m - 1) {
					int L = NavData::levelOf(__builtin_ctzll(m));
					if (nd.canStep(c.x, c.y, c.L, DX[k], DY[k], L)) push(x, y, L);
				}
			}
		}
	}
	if (verbose) printf("%s: %d kapu, %d közös mező\n", map.name.c_str(), (int)gates.size(), (int)common.size());
	places.clear();
	for (int i = 0; i < NavData::TARGETS - 2 && !common.empty(); i++) { // half of them far apart, half anywhere
		V3 best;
		float bd = -1;
		for (int tries = 0; tries < (i % 2 ? 4 : 60); tries++) {
			V3 c = common[rndi(0, (int)common.size() - 1)];
			float d = 1e9f;
			for (auto& p : places) d = std::min(d, (p - c).len());
			for (int t = 0; t < 2 && places.empty(); t++) d = std::min(d, (info.spawns[t][0] - c).len());
			if (d > bd) bd = d, best = c;
		}
		places.push_back(best);
	}
}

V3 Game::arenaSpawn(int team) {
	auto& list = info.spawns[team];
	V3 s = list[rndi(0, (int)list.size() - 1)];
	int x = (int)s.x, y = (int)s.y, z = floorBelow(map, x, y, (int)s.z);
	// not everybody on the very same spot
	std::vector<I3> q{{x, y, z}};
	for (size_t i = 0; i < q.size() && q.size() < 60; i++)
		for (int k = 0; k < 4; k++) {
			I3 n{q[i].x + DIRS[k][0], q[i].y + DIRS[k][1], q[i].z};
			if (std::abs(n.x - x) > 3 || std::abs(n.y - y) > 3 || !standable(map, n.x, n.y, n.z) || std::find(q.begin(), q.end(), n) != q.end()) continue;
			q.push_back(n);
		}
	I3 best = q[0];
	float bd = -1;
	for (int tries = 0; tries < 12; tries++) {
		I3 c = q[rndi(0, (int)q.size() - 1)];
		float d = 1e9f;
		for (auto& p : pl)
			if (p.active() && p.alive && p.team == team) d = std::min(d, (p.pos - V3(c.x + .5f, c.y + .5f, c.z - 2.4f)).len());
		if (d > bd) bd = d, best = c;
	}
	return V3(best.x + .5f, best.y + .5f, (float)best.z);
}

void Game::prepareRound(float delay) {
	phase = PREP;
	phaseStart = now, phaseEnd = now + delay;
	countdown = 6;
	nades.clear();
	if (gatesOpen)
		for (auto& g : gates) {
			broadcast(Packet(8).b(SERVER_ID).c(g.color));
			for (auto& c : g.cells) map.set(c.x, c.y, c.z, g.color);
			for (auto& l : g.lines) broadcast(Packet(14).b(SERVER_ID).i(l.first.x).i(l.first.y).i(l.first.z).i(l.second.x).i(l.second.y).i(l.second.z));
		}
	gatesOpen = false;
	for (auto& p : pl) p.alive = false;
	for (auto& p : pl)
		if (p.active()) spawn(p);
	sight[0].at = sight[1].at = -100;
	system("A kör " + std::to_string((int)delay) + " másodperc múlva indul.");
}
void Game::openGates() {
	if (gatesOpen) return;
	gatesOpen = true;
	for (auto& g : gates) { // what is left hanging in the air falls by itself, here and in the clients
		for (auto& c : g.support) broadcast(Packet(13).b(SERVER_ID).b(1).i(c.x).i(c.y).i(c.z));
		for (auto& c : g.cells) map.clear(c.x, c.y, c.z);
		map.collapseAround(g.cells);
	}
}
void Game::endRound(int winner) {
	phase = OVER;
	phaseEnd = now + 4;
	stats.rounds++;
	if (winner < 0) {
		stats.ties++;
		system("Döntetlen kör.");
		return;
	}
	Player* who = nullptr;
	for (auto& p : pl)
		if (p.active() && p.team == winner && (!who || (p.alive && !who->alive) || (p.alive == who->alive && p.score > who->score))) who = &p;
	if (!who) return;
	teamScore[winner]++;
	bool last = teamScore[winner] >= cfg.captureLimit;
	broadcast(Packet(24).b(who->id)); // the clients only count captured intels
	broadcast(Packet(23).b(who->id).b(last));
	broadcast(Packet(11).b(1 - winner).b(0).v(HIDDEN));
	who->score += 10;
	broadcast(Packet(27).b(0).c(TEAM_FOG[winner]));
	fogBack = now + 3.5f;
	system(std::string("A ") + (winner ? "Green" : "Blue") + " csapat nyerte a kört! Állás: Blue " + std::to_string(teamScore[0]) + " - " + std::to_string(teamScore[1]) + " Green");
	if (last) {
		system("Vége a meccsnek! Új pálya 10 másodperc múlva.");
		roundEnd = now + 10;
	}
}
void Game::hazards(Player& p) {
	int hit = 0;
	if (info.waterDamage && p.pos.z >= 61) hit = info.waterDamage;
	if (!info.inside(p.pos.x, p.pos.y)) hit = std::max(hit, info.boundDamage);
	if (hit) {
		if (p.hp <= hit) stats.env++;
		damage(p, p, hit, KILL_FALL, p.pos);
	}
}

void Game::arenaTick() {
	if (fogBack && now >= fogBack) fogBack = 0, broadcast(Packet(27).b(0).c(map.fog));
	if (roundEnd) return;
	if (phase == OVER) {
		if (now >= phaseEnd) prepareRound(10);
		return;
	}
	if (phase == PREP) {
		int left = (int)std::ceil(phaseEnd - now);
		if (left < countdown && left > 0 && left <= 5) system(std::to_string(countdown = left) + "...");
		for (auto& p : pl) { // nobody leaves early
			if (!p.active() || !p.alive) continue;
			float d = 1e9f;
			for (auto& s : info.spawns[p.team]) d = std::min(d, (s - p.pos).len());
			if (d < 15) continue;
			p.pos = arenaSpawn(p.team) + V3(0, 0, -2.4f);
			p.vel = V3();
			if (p.peer) sendTo(p.peer, Packet(0).v(p.pos));
		}
		if (now < phaseEnd) return;
		if (!aliveCount(0) || !aliveCount(1)) {
			prepareRound(10);
			return;
		}
		phase = FIGHT;
		phaseStart = now, phaseEnd = now + ROUND_TIME;
		openGates();
		for (auto& p : pl)
			if (p.active() && p.alive) {
				p.hp = 100, p.grenades = 3, p.blocks = 50, p.stock = WEAPONS[p.weapon].stock;
				if (p.peer) sendTo(p.peer, Packet(26).b(p.id));
			}
		countdown = aliveCount(0) * 100 + aliveCount(1);
		system("Rajt! A kör legfeljebb 3 perc.");
		return;
	}
	if (now >= nextHazard) {
		nextHazard = now + .5f;
		for (auto& p : pl)
			if (p.active() && p.alive) hazards(p);
	}
	if (verbose) { // who has not left the spawn?
		static V3 from[MAXP];
		static float round = -1;
		static int step = 0;
		if (round != phaseStart) {
			round = phaseStart, step = 0;
			for (auto& p : pl) from[p.id] = p.pos;
		}
		if (now - phaseStart > (step ? 25 : 10) && step < 2) {
			int still = 0, all = 0;
			for (auto& p : pl) {
				if (!p.active() || !p.alive || !p.bot) continue;
				all++;
				if ((p.pos - from[p.id]).len2D() > 6) continue;
				still++;
			}
			printf("KOR %d all=%d el=%d\n", step, still, all);
			step++;
		}
	}
	int a = aliveCount(0), b = aliveCount(1);
	bool people = false, watching = false; // do not keep the fallen waiting for the bots too long
	for (auto& p : pl)
		if (p.active() && !p.bot) (p.alive ? people : watching) = true;
	if (watching && !people) phaseEnd = std::min(phaseEnd, now + 45);
	if (!a || !b) endRound(a ? 0 : b ? 1 : -1);
	else if (now >= phaseEnd) system("Lejárt az idő!"), endRound(a > b ? 0 : b > a ? 1 : -1);
	else if (a * 100 + b != countdown) {
		countdown = a * 100 + b;
		if (std::min(a, b) <= 3) system("Életben: Blue " + std::to_string(a) + " - " + std::to_string(b) + " Green");
	}
}

void Game::arenaTargets(NavInput& in) {
	in.lanes = false;
	in.dry = info.waterDamage > 0;
	if (info.boundDamage) in.left = info.left, in.right = info.right, in.top = info.top, in.bottom = info.bottom;
	if (phase != FIGHT) // plan with open gates already
		for (auto& g : gates)
			for (auto& c : g.cells) in.bits[c.y * Map::N + c.x] &= ~(1ull << c.z);
	for (int t = 0; t < 2; t++) { // the prey: last sighting, later (or against the last ones) whoever is closest
		V3 at = info.spawns[1 - t][0];
		at.z = (float)floorBelow(map, (int)at.x, (int)at.y, (int)at.z);
		bool late = phase == FIGHT && (now - phaseStart > 50 || aliveCount(1 - t) <= 2);
		if (now - sight[t].at < 10) at = sight[t].pos;
		else if (late) {
			float bd = 1e9f;
			for (auto& p : pl)
				for (auto& e : pl)
					if (p.active() && p.alive && p.team == t && e.active() && e.alive && e.team == 1 - t && (e.pos - p.pos).len() < bd)
						bd = (e.pos - p.pos).len(), at = V3(e.pos.x, e.pos.y, e.feet());
		}
		in.targets[t] = at;
	}
	for (int i = 2; i < NavData::TARGETS; i++) in.targets[i] = places.empty() ? in.targets[i % 2] : places[(i - 2) % places.size()];
}

void Game::spawnDead(Player& p) { // arrived in the middle of a round
	V3 at = arenaSpawn(p.team);
	p.pos = at + V3(0, 0, -2.4f);
	p.alive = false;
	p.respawnAt = 1e9f;
	broadcast(Packet(12).b(p.id).b(p.weapon).b(p.team).v(at).s(p.name));
	broadcast(Packet(16).b(p.id).b(p.id).b(KILL_TEAM).b(0));
}
void Game::nextMapNamed(const std::string& part) {
	auto low = [](std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; };
	for (size_t i = 0; i < cfg.rotation.size(); i++)
		if (low(cfg.rotation[i] + " " + readMapInfo(cfg.rotation[i]).name).find(low(part)) != std::string::npos) {
			mapIndex = i;
			return;
		}
}
