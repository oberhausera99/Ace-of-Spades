// The bots. Every bot perceives (field of view + line of sight + hearing),
// decides, then acts only through the same inputs a human player has.
#include "game.h"

namespace {
struct Level { float err0, errMin, react, turn, settle, view; };
const Level LEVELS[5] = {{}, // aim error in degrees when spotting / settled, reaction s, turn deg/s, settle s, view range
  {7.0f, 2.1f, .95f, 150, 1.6f, 85},
  {4.5f, 1.15f, .60f, 230, 1.1f, 105},
  {2.8f, .55f, .38f, 340, .75f, 120},
  {1.4f, .20f, .20f, 600, .40f, 127}};
constexpr float RAD = (float)M_PI / 180;

V3 fromAngles(float yaw, float pitch) { return {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)}; }
float turnTo(float cur, float want, float step) { return wrapAngle(cur + clampf(wrapAngle(want - cur), -step, step)); }

V3 torso(const Player& p) { return p.pos + V3(0, 0, p.crouching() ? .35f : .55f); }
V3 headOf(const Player& p) { return p.pos + V3(0, 0, -.1f); }
bool sees(const Game& g, const Player& a, const Player& b) { return g.map.canSee(a.pos, headOf(b)) || g.map.canSee(a.pos, torso(b)); }

bool carries(const Game& g, const Player& p) { return g.carrier[1 - p.team] == p.id; }

// Turns the wanted world direction into WASD relative to the view.
uint8_t wasd(float yaw, float moveYaw) {
	int o = (int)std::lround(wrapAngle(moveYaw - yaw) / (float)(M_PI / 4));
	switch ((o + 8) % 8) {
		case 0: return IN_FWD;
		case 1: return IN_FWD | IN_RIGHT;
		case 2: return IN_RIGHT;
		case 3: return IN_BACK | IN_RIGHT;
		case 4: return IN_BACK;
		case 5: return IN_BACK | IN_LEFT;
		case 6: return IN_LEFT;
		default: return IN_FWD | IN_LEFT;
	}
}

// Is it sensible to walk that way? (no cliffs, walls or needless baths)
bool walkable(const Game& g, const Player& p, float yaw, float dist) {
	int feet = (int)std::lround(p.feet());
	for (float d = 1; d <= dist; d += 1) {
		int x = (int)std::floor(p.pos.x + std::cos(yaw) * d), y = (int)std::floor(p.pos.y + std::sin(yaw) * d);
		if (x < 2 || y < 2 || x > 509 || y > 509) return false;
		int z = std::max(0, feet - 3);
		while (z < 63 && !g.map.solid(x, y, z)) z++;
		if (z < feet - 1 || z > feet + 3 || (z >= 63 && feet < 63)) return false;
		feet = z;
	}
	return true;
}

// Can the 0.9 wide body slide straight to (tx,ty) without touching a wall? One-block steps are fine.
bool corridor(const Game& g, const Player& p, float tx, float ty, int feet, bool drop = false) {
	float dx = tx - p.pos.x, dy = ty - p.pos.y, l = std::sqrt(dx * dx + dy * dy);
	for (float t = .3f; t < l + .3f; t += .3f) {
		float f = std::min(1.f, t / std::max(l, .01f)), x = p.pos.x + dx * f, y = p.pos.y + dy * f;
		for (int c = 0; c < 4; c++) {
			int cx = (int)std::floor(x + (c & 1 ? .46f : -.46f)), cy = (int)std::floor(y + (c & 2 ? .46f : -.46f));
			for (int z = feet - 3; z <= feet - 2; z++)
				if (g.map.solid(cx, cy, z)) return false;
		}
		bool floor = drop; // nor over a gap, unless jumping down is the plan
		for (int z = feet - 1; z <= feet + 2 && !floor; z++) floor = z >= 63 || g.map.solid((int)std::floor(x), (int)std::floor(y), z);
		if (!floor) return false;
	}
	return true;
}

// Launch velocity (speed 1 = 32 blocks/s) reaching `to`; prefers the flat arc.
bool ballistic(V3 from, V3 to, V3& vel, float& time) {
	V3 d = to - from;
	float x = d.len2D(), h = -d.z, v2 = 1024, G = 32;
	float disc = v2 * v2 - G * (G * x * x + 2 * h * v2);
	if (disc < 0 || x < 4) return false;
	float a = std::atan2(v2 - std::sqrt(disc), G * x);
	vel = V3(d.x / x * std::cos(a), d.y / x * std::cos(a), -std::sin(a));
	time = x / (32 * std::cos(a));
	return true;
}
bool arcClear(const Map& m, V3 pos, V3 vel, float time) {
	V3 v = vel;
	for (float t = 0; t < time * .85f; t += .05f) {
		v.z += .05f;
		pos = pos + v * (.05f * 32);
		if (m.solid((int)std::floor(pos.x), (int)std::floor(pos.y), (int)std::floor(pos.z))) return false;
	}
	return true;
}

void scan(Game& g, Player& p, const Level& L) {
	BotBrain& a = p.ai;
	a.nextScan = g.now + rnd(.12f, .22f);
	int best = -1;
	float bestScore = 1e9f;
	V3 look = fromAngles(a.yaw, a.pitch);
	for (auto& o : g.pl) {
		if (!o.active() || !o.alive || o.team == p.team) continue;
		V3 d = o.pos - p.pos;
		float dist = d.len();
		if (dist > L.view) continue;
		bool alert = a.alertId == o.id && g.now < a.alertUntil;
		bool heard = dist < 45 && g.now - o.lastShotTime < .6f;
		bool inView = look.dot(d * (1 / std::max(dist, .1f))) > .42f; // about 65 degrees to each side
		if (!inView && !alert && !heard && dist > 5 && o.id != a.target) continue;
		if (o.crouching() && dist > 60 && o.id != a.target && rnd() < .7f) continue;
		if (!sees(g, p, o)) continue;
		float score = dist * (o.id == a.target ? .65f : 1) * (alert ? .6f : 1) * (carries(g, o) ? .4f : 1);
		if (score < bestScore) bestScore = score, best = o.id;
	}
	if (best >= 0) {
		const Player& o = g.pl[best];
		if (best != a.target || g.now - a.lastSeen > 1.5f) {
			a.target = best;
			a.seenSince = g.now;
			float slow = (1 + (o.pos - p.pos).len() / 130) / a.skill;
			a.reactAt = g.now + L.react * slow * rnd(.7f, 1.3f);
			a.errYaw = gauss() * L.err0 * RAD;
			a.errPitch = gauss() * L.err0 * .5f * RAD;
		}
		a.lastSeen = g.now;
		a.lastPos = o.pos;
		g.sight[p.team].at = g.now, g.sight[p.team].pos = V3(o.pos.x, o.pos.y, o.feet());
	} else if (a.target >= 0 && g.now - a.lastSeen > 3.5f) a.target = -1;
}

// A quick 3x2 wall between the bot and its enemy, the classic Ace of Spades reflex.
void planCover(Game& g, Player& p, V3 enemy) {
	BotBrain& a = p.ai;
	V3 d = enemy - p.pos;
	bool alongX = std::fabs(d.y) > std::fabs(d.x);
	int fx = (int)std::floor(p.pos.x), fy = (int)std::floor(p.pos.y), z = (int)std::lround(p.feet()) - 1;
	int cx = fx + (alongX ? 0 : (d.x > 0 ? 2 : -2)), cy = fy + (alongX ? (d.y > 0 ? 2 : -2) : 0);
	while (z < 61 && !g.map.solid(cx, cy, z + 1) && z < p.feet() + 1) z++;
	while (z > 3 && g.map.solid(cx, cy, z)) z--;
	if (z > 61 || std::fabs(z - (p.feet() - 1)) > 1.5f) return;
	a.coverA = {cx - (alongX ? 1 : 0), cy - (alongX ? 0 : 1), z};
	a.coverB = {cx + (alongX ? 1 : 0), cy + (alongX ? 0 : 1), z};
	a.coverStage = 1;
	a.coverAt = g.now + .3f;
	a.nextCover = g.now + rnd(9, 18);
}

// The planner knows cells, but a body is almost one block wide: at an edge its middle may hang over
// nothing. Then the closest cell with a way out is where the route starts.
bool anchor(const Game& g, const Player& p, int feet, NavData::Step& out) {
	int px = (int)std::floor(p.pos.x), py = (int)std::floor(p.pos.y);
	if (!g.navd) return false;
	auto leads = [&](int x, int y, int level) {
		for (int t = 0; t < NavData::TARGETS; t++)
			if (g.navd->distance(t, x, y, level) != NavData::FAR_) return true;
		return false;
	};
	int own = g.navd->levelNear(px, py, feet, 2);
	if (own < 0 || !leads(px, py, own)) // stepping off a ledge: over the middle of the gap one falls
		for (int z = feet + 1; z <= feet + NavData::MAX_DROP + 1 && z <= 64; z++) {
			int L = g.navd->levelNear(px, py, z, 0);
			if (L < 0) continue;
			if (!g.navd->clearBetween(px, py, feet - 3, L - 1) || !leads(px, py, L)) break;
			out = {px, py, L};
			return true;
		}
	float best = 1e9f;
	for (int R = 0; R <= 4 && best > 1e8f; R += 2) // the own cell first, then around it
		for (int y = py - R; y <= py + R; y++)
			for (int x = px - R; x <= px + R; x++) {
				int L = g.navd->levelNear(x, y, feet, 2);
				if (L < 0 || !leads(x, y, L)) continue;
				if (x == px && y == py) {
					out = {x, y, L};
					return true;
				}
				float d = std::hypot(x + .5f - p.pos.x, y + .5f - p.pos.y) + std::abs(L - feet) * .5f;
				if (!corridor(g, p, x + .5f, y + .5f, std::min(feet, L))) d += 4;
				if (d < best) best = d, out = {x, y, L};
			}
	return best < 1e8f;
}

// Arena: patrol between places, hold them for a while, or hunt.
V3 pickSpot(Game& g, Player& p, int x, int y, int feet) {
	BotBrain& a = p.ai;
	int mine = g.aliveCount(p.team), theirs = g.aliveCount(1 - p.team);
	auto dist = [&](int t) { return g.navd ? g.navd->distance(t, x, y, feet) : NavData::FAR_; };
	if (a.spot >= 0) {
		int d = dist(a.spot);
		if (!a.arrived && d <= 25 && g.now - g.phaseStart > 8) {
			a.arrived = true;
			a.holdUntil = a.spotUntil = g.now + (a.spot < 2 ? 0 : rnd(1, 4) * (a.role == 1 ? 2.5f : 1) * (mine < theirs ? 1.6f : 1));
		}
		if (g.now > a.spotUntil || d == NavData::FAR_) a.spot = -1;
	}
	if (a.spot < 0) {
		float t = g.now - g.phaseStart, hunt = .35f + (mine > theirs ? .2f : mine < theirs ? -.15f : 0) + (t > 60 ? .35f : 0) - (a.role == 1 ? .2f : 0);
		a.spot = rnd() < (t < 8 ? .25f : hunt) ? p.team : rndi(2, NavData::TARGETS - 1);
		int tooClose = t < 10 ? 200 : 0; // do not linger at the start
		for (int k = 0; k < 12 && (dist(a.spot) == NavData::FAR_ || (k < 8 && dist(a.spot) < tooClose)); k++) a.spot = rndi(0, 3) ? rndi(2, NavData::TARGETS - 1) : p.team;
		if (dist(a.spot) == NavData::FAR_) a.spot = -1;
		a.arrived = false;
		a.holdUntil = 0;
		a.spotUntil = g.now + (a.spot < 2 ? rnd(6, 14) : 40);
	}
	return a.spot < 0 ? p.pos : a.spot < 2 ? g.sight[p.team].pos : g.places.empty() ? p.pos : g.places[(a.spot - 2) % g.places.size()];
}
} // namespace

void botSpawned(Game& g, Player& p) {
	BotBrain& a = p.ai;
	BotBrain fresh;
	fresh.role = a.role, fresh.skill = a.skill;
	fresh.lane = rndi(0, NavData::LANES - 1); // another route after every death
	fresh.yaw = p.team ? (float)M_PI : 0;
	fresh.progressPos = p.pos;
	fresh.progressTime = g.now;
	fresh.nextGrenade = g.now + rnd(4, 12);
	fresh.runner = !g.arena && a.role == 0 && rnd() < .5f;
	fresh.nextCover = g.now + rnd(2, 6);
	a = fresh;
}
void botHurt(Game& g, Player& p, int by) {
	BotBrain& a = p.ai;
	a.alertId = by;
	a.alertUntil = g.now + 4;
	a.nextScan = std::min(a.nextScan, g.now + .1f);
	const Player& o = g.pl[by];
	if (a.target < 0) { // turn towards the shot
		a.lastPos = o.pos + V3(rnd(-6, 6), rnd(-6, 6), 0);
		a.target = by;
		a.lastSeen = g.now;
		a.seenSince = g.now;
		a.reactAt = g.now + LEVELS[g.cfg.difficulty].react;
	}
	float dist = (o.pos - p.pos).len();
	if (!g.arena && g.now > a.nextCover && !a.coverStage && dist > 22 && p.blocks >= 6 && !carries(g, p) && !p.airborne && !p.wade && rnd() < .45f) planCover(g, p, o.pos);
	if (rnd() < .4f) a.strafeUntil = 0; // change direction at once
}

void botThink(Game& g, Player& p, float dt) {
	BotBrain& a = p.ai;
	const Level& L = LEVELS[g.cfg.difficulty];
	const WeaponInfo& W = WEAPONS[p.weapon];
	if (g.roundEnd) {
		g.setWeaponInput(p, 0);
		g.setInput(p, (int)(g.now * 2 + p.id) % 3 == 0 ? IN_JUMP : 0); // celebrate
		return;
	}
	if (g.arena && g.phase != Game::FIGHT) { // waiting behind the gate, or the round has just ended
		g.setWeaponInput(p, 0);
		g.setTool(p, TOOL_WEAPON);
		a.target = -1;
		if (g.now > a.wanderUntil) {
			a.wanderUntil = g.now + rnd(1, 4);
			a.wanderYaw = rnd(-3.14f, 3.14f);
			a.wantMove = rnd() < .4f;
			if (rnd() < .15f) a.jumpUntil = g.now + .1f;
		}
		a.yaw = turnTo(a.yaw, a.wanderYaw, 200 * RAD * dt);
		a.pitch *= .95f;
		p.dir = fromAngles(a.yaw, a.pitch);
		g.setInput(p, (a.wantMove && walkable(g, p, a.yaw, 2) ? IN_FWD : 0) | (g.now < a.jumpUntil ? IN_JUMP : 0));
		return;
	}
	if (g.now >= a.nextScan) scan(g, p, L);
	if (a.target >= 0 && (!g.pl[a.target].active() || !g.pl[a.target].alive || g.pl[a.target].team == p.team)) a.target = -1, a.coverStage = 0;

	Player* foe = a.target >= 0 ? &g.pl[a.target] : nullptr;
	bool visible = foe && g.now - a.lastSeen < .35f;
	float foeDist = foe ? ((visible ? foe->pos : a.lastPos) - p.pos).len() : 1e9f;
	bool carrying = carries(g, p);
	int feet = (int)std::lround(p.feet()), px = (int)std::floor(p.pos.x), py = (int)std::floor(p.pos.y);

	// ---- where to go
	int goal = 0, target;
	V3 goalPos;
	bool lowOnStuff = !g.arena && ((p.stock + p.clip < W.clip) || (p.hp < 35 && !visible));
	NavData::Step at{px, py, feet};
	bool astray = anchor(g, p, feet, at) && (at.x != px || at.y != py || at.level > feet + 2);
	if (g.arena) goalPos = pickSpot(g, p, at.x, at.y, at.level);
	else if (carrying || lowOnStuff) goal = 2 + p.team, goalPos = g.basePos[p.team];
	else if (a.role == 1 || (a.role == 2 && g.carrier[p.team] >= 0)) goal = p.team; // guard / chase our own intel
	else goal = 1 - p.team;
	if (!g.arena && goal < 2) goalPos = g.carrier[goal] >= 0 ? g.pl[g.carrier[goal]].pos : g.flagPos[goal];
	float goalDist = (goalPos - p.pos).len2D();
	// Friends of the carrier walk with him, defenders and escorts loiter near their post.
	bool post = !g.arena && !carrying && !lowOnStuff && ((goal == p.team && g.carrier[p.team] < 0) || (goal == 1 - p.team && g.carrier[goal] >= 0));

	target = g.arena ? a.spot : goal * NavData::LANES + a.lane;
	bool jump = false, climbing = false;
	a.wantMove = true;
	NavData::Step st[6];
	int n = g.navd && target >= 0 ? g.navd->follow(target, at.x, at.y, at.level, st, 6) : 0;
	if (astray) st[0] = at, n = 1; // back onto the route first
	float radius = a.role == 1 ? 16.f : 9.f;
	if (post && goalDist >= radius) a.wanderUntil = 0; // head inwards first when coming back
	if (g.arena && n == 0 && g.now >= a.holdUntil) { // no way known from here: try something
		if (g.now > a.wanderUntil) a.wanderUntil = g.now + rnd(.5f, 1.5f), a.wanderYaw = rnd(-3.14f, 3.14f);
		a.moveYaw = a.wanderYaw;
		a.wantMove = walkable(g, p, a.moveYaw, 2);
	} else if (g.arena && g.now < a.holdUntil && !astray) a.wantMove = false;
	else if (post && goalDist < radius) {
		if (g.now > a.wanderUntil) {
			a.wanderUntil = g.now + rnd(1.5f, 5);
			a.wantMove = true;
			a.wanderYaw = goalDist > radius * .7f ? std::atan2(goalPos.y - p.pos.y, goalPos.x - p.pos.x) + rnd(-.6f, .6f) : rnd(-3.14f, 3.14f);
			if (rnd() < .35f) a.wanderYaw = 100; // just stand and watch
		}
		if (a.wanderYaw > 50 || !walkable(g, p, a.wanderYaw, 3)) a.wantMove = false;
		else a.moveYaw = a.wanderYaw;
	} else if (n > 0) {
		int k = 0; // look a little ahead for a smooth walk, but never cut a corner
		while (k + 1 < std::min(n, 5) && std::abs(st[k + 1].level - feet) <= 1 && corridor(g, p, st[k + 1].x + .5f, st[k + 1].y + .5f, feet)) k++;
		float tx = st[k].x + .5f, ty = st[k].y + .5f;
		if (!astray && k == 0 && !corridor(g, p, tx, ty, std::min(feet, st[0].level), st[0].level > feet + 2) && (V3(px + .5f, py + .5f, 0) - V3(p.pos.x, p.pos.y, 0)).len() > .2f) tx = px + .5f, ty = py + .5f;
		a.moveYaw = std::atan2(ty - p.pos.y, tx - p.pos.x);
		int prev = feet;
		for (int i = 0; i < std::min(n, 3); i++) {
			if (st[i].level < prev) climbing = true;
			if (i == 0 && prev - st[i].level >= 2) jump = true;
			prev = st[i].level;
		}
	} else if (goalDist < 2.5f) {
		a.wantMove = false; // waiting for supplies
	} else {
		a.moveYaw = std::atan2(goalPos.y - p.pos.y, goalPos.x - p.pos.x);
		climbing = true;
	}
	// keep some distance from team mates
	if (a.wantMove && !carrying)
		for (auto& o : g.pl)
			if (o.id != p.id && o.alive && o.team == p.team) {
				V3 d = p.pos - o.pos;
				float l = d.len2D();
				if (l < 1.8f && l > .01f && std::fabs(d.z) < 3) {
					V3 m = V3(std::cos(a.moveYaw), std::sin(a.moveYaw), 0) + V3(d.x / l, d.y / l, 0) * .7f;
					float y = std::atan2(m.y, m.x);
					if (walkable(g, p, y, 2)) a.moveYaw = y;
				}
			}

	// ---- fighting movement
	bool crouch = false, sprint = !climbing && a.wantMove;
	bool engaged = visible && g.now > a.reactAt - .2f;
	if (engaged && a.runner && !carrying && foeDist > 32) { // runners do not stop for distant enemies
		visible = engaged = false;
		foe = nullptr;
	}
	if (engaged) {
		sprint = false;
		float ideal = p.weapon == 0 ? 55 : p.weapon == 1 ? 26 : 8;
		if (g.now > a.strafeUntil) {
			a.strafeUntil = g.now + rnd(.45f, 1.5f);
			float r = rnd();
			a.strafe = r < .38f ? 1 : r < .76f ? -1 : 0;
			a.push = a.role != 1 && rnd() < (foeDist < 18 ? .3f : .65f);
			if (rnd() < (p.weapon == 0 && !a.push && foeDist > 35 ? .4f : .12f)) a.crouchUntil = g.now + rnd(.8f, 2);
			if (foeDist < 25 && rnd() < .12f) a.jumpUntil = g.now + .15f;
		}
		float toFoe = std::atan2(foe->pos.y - p.pos.y, foe->pos.x - p.pos.x);
		if (a.push && !carrying) { // keep advancing, zigzagging
			float y = a.moveYaw + a.strafe * .55f;
			if (a.strafe && walkable(g, p, y, 3)) a.moveYaw = y;
		} else if (!carrying && !(foeDist > ideal * 1.4f)) {
			float y = a.strafe ? toFoe + a.strafe * 1.4f : foeDist > ideal ? toFoe : toFoe + (float)M_PI;
			if (foeDist > ideal * .8f && a.strafe) y = toFoe + a.strafe * .9f;
			if (walkable(g, p, y, 3)) a.moveYaw = y, a.wantMove = true, jump = false;
			else a.strafe = -a.strafe, a.wantMove = false;
		}
		crouch = g.now < a.crouchUntil && !carrying;
	} else if (foe && !carrying && g.now - a.lastSeen < 3 && a.role != 1 && foeDist < 45 && walkable(g, p, std::atan2(a.lastPos.y - p.pos.y, a.lastPos.x - p.pos.x), 3)) {
		a.moveYaw = std::atan2(a.lastPos.y - p.pos.y, a.lastPos.x - p.pos.x); // hunt the one who just hid
		sprint = false;
	}
	if (p.reloading) sprint = sprint && !visible;

	// ---- stuck handling: hop, sidestep, finally dig through
	if (!a.wantMove || a.coverStage || engaged) a.progressPos = p.pos, a.progressTime = g.now;
	else if ((p.pos - a.progressPos).len2D() > 1.2f) {
		a.progressPos = p.pos, a.progressTime = g.now;
		if (a.stuck && g.now > a.digUntil) a.stuck = 0;
	} else if (g.now - a.progressTime > .9f) {
		a.progressTime = g.now;
		a.stuck++;
		g.stats.stuck++;
		if (g.verbose && a.stuck == 3) printf("elakadt %d %d %d cel %d kov %d %d %d\n", px, py, feet, a.spot, n ? st[0].x : -1, n ? st[0].y : -1, n ? st[0].level : -1);
		a.jumpUntil = g.now + .3f;
		if (a.stuck % 2 == 0) a.sidestepUntil = g.now + .5f, a.sidestepDir = rnd() < .5f ? 1 : -1;
		if (a.stuck >= 3 && !g.arena) a.digUntil = g.now + 2.6f;
		if (a.stuck >= 3) a.spot = -1;
	}
	if (sprint) // sprinting players cannot step up
		for (float r : {.8f, 1.7f}) {
			int x = (int)std::floor(p.pos.x + std::cos(a.moveYaw) * r), y = (int)std::floor(p.pos.y + std::sin(a.moveYaw) * r);
			if (g.map.solid(x, y, feet - 1)) sprint = false;
		}
	if (g.now < a.sidestepUntil && g.now > a.digUntil) a.moveYaw += a.sidestepDir * 1.2f;
	if (g.now < a.jumpUntil) jump = true;

	// ---- view
	float wantYaw = a.moveYaw, wantPitch = climbing ? -.05f : .04f;
	if (!a.wantMove && g.arena && g.now < a.holdUntil) { // watch where they may come from
		V3 d = (g.now - g.sight[p.team].at < 15 ? g.sight[p.team].pos : g.info.spawns[1 - p.team][0]) - p.pos;
		wantYaw = std::atan2(d.y, d.x) + std::sin(g.now * .8f + p.id * 2) * .9f;
		crouch = p.id % 3 == 0;
	} else if (!a.wantMove) wantYaw = a.yaw + std::sin(g.now * .7f + p.id) * .5f; // look around
	float turn = L.turn * RAD * dt;
	if (visible) {
		V3 aim = torso(*foe);
		if (!g.map.canSee(p.pos, aim) || (p.weapon == 0 && a.skill > 1.1f && g.cfg.difficulty >= 3 && foeDist < 70)) aim = headOf(*foe);
		V3 d = aim - p.pos;
		// The error shrinks while tracking, but fast sideways targets and recoil keep it alive.
		float seen = std::max(0.f, g.now - a.reactAt);
		V3 lat = foe->vel - d.norm() * foe->vel.dot(d.norm());
		float sd = (L.errMin + (L.err0 - L.errMin) * std::exp(-seen / L.settle) + lat.len() * L.errMin * 4) / a.skill * RAD;
		if (foe->bot) sd *= 1.6f; // bots go easier on each other, so battles last longer
		float k = std::exp(-dt * 2.5f), q = std::sqrt(1 - k * k);
		a.errYaw = a.errYaw * k + gauss() * sd * q;
		a.errPitch = a.errPitch * k + gauss() * sd * .7f * q;
		a.kick *= std::exp(-dt * 5);
		wantYaw = std::atan2(d.y, d.x) + a.errYaw;
		wantPitch = std::atan2(d.z, d.len2D()) + a.errPitch - a.kick;
	} else if (foe) {
		V3 d = a.lastPos - p.pos;
		wantYaw = std::atan2(d.y, d.x);
		wantPitch = std::atan2(d.z, d.len2D());
		if (carrying) wantYaw = a.moveYaw;
	} else turn = std::min(turn, 280 * RAD * dt);

	// ---- tools
	uint8_t wi = 0;
	int tool = TOOL_WEAPON;
	if (a.coverStage) {
		tool = TOOL_BLOCK;
		crouch = true;
		a.wantMove = jump = false;
		if (g.now >= a.coverAt) {
			I3 A = a.coverA, B = a.coverB;
			if (a.coverStage == 2) A.z--, B.z--;
			bool ok = g.buildLine(p, A, B);
			if (ok && a.coverStage == 1) g.stats.walls++;
			a.coverAt = g.now + .5f;
			if (!ok || ++a.coverStage > 2) {
				a.coverStage = 0;
				a.crouchUntil = g.now + 1.5f;
				g.startReload(p);
			}
		}
	} else if (a.grenadeAt > 0) {
		tool = TOOL_GRENADE;
		wi = 1;
		sprint = false;
		wantYaw = std::atan2(a.grenadeVel.y, a.grenadeVel.x);
		wantPitch = std::asin(clampf(a.grenadeVel.z, -1, 1));
		if (g.now >= a.grenadeAt) {
			g.throwGrenade(p, a.grenadeVel, a.grenadeFuse);
			a.grenadeAt = 0;
			wi = 0;
		}
	} else if (g.now < a.digUntil && !visible) {
		tool = TOOL_SPADE;
		wi = 2;
		sprint = false;
		wantYaw = a.moveYaw;
		wantPitch = .45f;
		if (g.now > a.nextDig) {
			a.nextDig = g.now + .8f;
			for (float r : {.9f, 1.6f}) {
				int x = (int)std::floor(p.pos.x + std::cos(a.moveYaw) * r), y = (int)std::floor(p.pos.y + std::sin(a.moveYaw) * r);
				bool blocked = g.map.solid(x, y, feet - 1) || g.map.solid(x, y, feet - 2) || g.map.solid(x, y, feet - 3);
				if (blocked && feet - 2 < 61 && feet > 4) {
					g.digAt(p, {x, y, feet - 2});
					break;
				}
			}
		}
	} else if (visible && g.now > a.reactAt) {
		// ---- shooting
		if (p.clip == 0) g.startReload(p);
		else if (!p.reloading || W.perShell) {
			V3 d = torso(*foe) - p.pos;
			float off = std::fabs(wrapAngle(std::atan2(d.y, d.x) - a.yaw)) + std::fabs(std::atan2(d.z, d.len2D()) - a.pitch);
			float ok = std::max(.8f / std::max(foeDist, 1.f), .012f) + (p.weapon == 2 ? .03f : 0) + L.errMin * RAD;
			if (p.weapon == 0 || foeDist > 40) wi |= 2; // look down the sights
			if (off < ok && g.now >= a.nextTrigger) {
				if (p.weapon == 1) {
					a.triggerUntil = g.now + (foeDist < 20 ? rnd(.6f, 1.4f) : rnd(.25f, .6f));
					a.nextTrigger = a.triggerUntil + rnd(.15f, .5f);
				} else {
					a.triggerUntil = g.now + .14f;
					a.nextTrigger = g.now + W.delay * rnd(1.02f, 1.5f) + (g.cfg.difficulty == 1 ? .35f : 0);
				}
				if (p.weapon == 2 && foeDist > 32) a.triggerUntil = 0; // hopeless range
			}
			if (g.now < a.triggerUntil) wi |= 1;
		}
	} else {
		if (p.clip < W.clip * .5f || (p.clip < W.clip && !foe)) g.startReload(p);
		// flush out somebody hiding behind cover
		if (foe && g.now - a.lastSeen > .7f && g.now - a.lastSeen < 3 && g.now > a.nextGrenade && p.grenades > 0 && foeDist > 9 && foeDist < 30 && !p.reloading) {
			a.nextGrenade = g.now + rnd(6, 16);
			float t;
			bool friendNear = false;
			for (auto& o : g.pl) friendNear |= o.alive && o.team == p.team && (o.pos - a.lastPos).len() < 9;
			if (!friendNear && ballistic(p.pos, a.lastPos + V3(rnd(-1.5f, 1.5f), rnd(-1.5f, 1.5f), 1.5f), a.grenadeVel, t) && arcClear(g.map, p.pos, a.grenadeVel, t)) {
				a.grenadeFuse = clampf(t + rnd(.2f, .7f), .6f, 2.6f);
				a.grenadeAt = g.now + clampf(3 - a.grenadeFuse, .35f, 1.2f);
			}
		}
	}
	if (tool == TOOL_WEAPON && p.stock + p.clip == 0) tool = TOOL_SPADE; // out of ammo: charge with the spade
	if (tool == TOOL_SPADE && visible && foeDist < 3 && g.now > a.nextDig) {
		a.nextDig = g.now + .5f;
		wi = 1;
		g.damage(*foe, p, 80, KILL_MELEE, p.pos);
	}
	g.setTool(p, tool);

	a.yaw = turnTo(a.yaw, wantYaw, turn);
	a.pitch = clampf(a.pitch + clampf(wantPitch - a.pitch, -turn, turn), -1.45f, 1.45f);
	p.dir = fromAngles(a.yaw, a.pitch);

	// ---- legs
	if (g.arena && g.info.waterDamage && a.wantMove && feet < 58) // never over the edge into deadly water
		for (float r : {.6f, 1.2f}) {
			int x = (int)std::floor(p.pos.x + std::cos(a.moveYaw) * r), y = (int)std::floor(p.pos.y + std::sin(a.moveYaw) * r), z = std::max(0, feet - 3);
			while (z < 63 && !g.map.solid(x, y, z)) z++;
			if (z >= 61) a.wantMove = jump = false, a.strafe = -a.strafe;
		}
	uint8_t in = a.wantMove ? wasd(a.yaw, a.moveYaw) : 0;
	if (crouch) in |= IN_CROUCH;
	if (jump && !crouch) in |= IN_JUMP;
	if (jump && !p.onGround()) in &= ~IN_JUMP; // released in the air, ready for the next hop
	if (sprint && !(wi & 3) && !visible && (in & IN_FWD) && !crouch) in |= IN_SPRINT;
	if (visible && in & IN_SPRINT) in &= ~IN_SPRINT;
	int before = p.clip;
	g.setInput(p, in);
	g.setWeaponInput(p, wi);
	if (p.clip < before) a.kick += (p.weapon == 0 ? 1.1f : p.weapon == 1 ? .35f : 2.0f) * RAD;
}
