#pragma once
#include "map.h"
#include "mapinfo.h"
#include "nav.h"
#include <enet/enet.h>

enum { IN_FWD = 1, IN_BACK = 2, IN_LEFT = 4, IN_RIGHT = 8, IN_JUMP = 16, IN_CROUCH = 32, IN_SNEAK = 64, IN_SPRINT = 128 };
enum { TOOL_SPADE, TOOL_BLOCK, TOOL_WEAPON, TOOL_GRENADE };
enum { HIT_TORSO, HIT_HEAD, HIT_ARMS, HIT_LEGS, HIT_MELEE };
enum { KILL_WEAPON, KILL_HEADSHOT, KILL_MELEE, KILL_GRENADE, KILL_FALL, KILL_TEAM, KILL_CLASS };

struct WeaponInfo {
	float delay, reload, spread;
	int clip, stock, pellets, dmg[4], blockDmg;
	bool perShell;
};
extern const WeaponInfo WEAPONS[3];

struct Config {
	int port = 32887, perTeam = 16, difficulty = 2, captureLimit = 5, respawn = 8, theme = -1;
	bool lan = false, launch = true, fullscreen = true, chatter = true;
	unsigned seed = 0;
	std::vector<std::string> rotation; // .vxl files played one after the other; empty: generated maps
	std::string gameExe = "auto";
};

struct BotBrain {
	int lane = 0, role = 0;        // role: 0 attacker, 1 defender, 2 rover
	float skill = 1;               // personal variation
	float yaw = 0, pitch = 0;      // where the bot is looking
	int target = -1;
	float seenSince = 0, lastSeen = -100, nextScan = 0, reactAt = 0;
	V3 lastPos;
	float errYaw = 0, errPitch = 0, kick = 0;
	float triggerUntil = 0, nextTrigger = 0;
	bool runner = false;           // goes for the intel, fights only up close
	int strafe = 0;
	bool push = false;             // advances while shooting
	float strafeUntil = 0, crouchUntil = 0;
	float jumpUntil = 0, sidestepUntil = 0, sidestepDir = 1;
	V3 progressPos;
	float progressTime = 0;
	int stuck = 0;
	float digUntil = 0, nextDig = 0;
	I3 digCell{0, 0, 0};
	float grenadeAt = 0, nextGrenade = 0;
	V3 grenadeVel;
	float grenadeFuse = 0;
	int coverStage = 0;
	float coverAt = 0, nextCover = 0;
	I3 coverA{0, 0, 0}, coverB{0, 0, 0};
	float wanderUntil = 0, wanderYaw = 0;
	float alertUntil = 0;          // knows about an enemy outside its view
	int alertId = -1;
	float moveYaw = 0;
	bool wantMove = false;
	int spot = -1;                 // arena: target being visited
	float spotUntil = 0, holdUntil = 0;
	bool arrived = false;
};

struct Player {
	bool used = false, alive = false, bot = false, joined = false;
	int id = 0, team = 0, weapon = 0, tool = TOOL_WEAPON;
	std::string name;
	ENetPeer* peer = nullptr;
	V3 pos, vel, dir{1, 0, 0};
	uint8_t input = 0, winput = 0;
	bool airborne = false, wade = false, lastJump = false;
	int hp = 100, grenades = 3, blocks = 50, clip = 10, stock = 50, score = 0;
	uint32_t blockColor = 0x707070;
	float nextShot = 0, reloadEnd = 0, respawnAt = 0, lastRestock = -100, lastShotTime = -100, lastHurt = -100;
	bool reloading = false;
	int nextWeapon = -1;           // arena: chosen for the next round
	bool modern = false;           // OpenSpades family; false for the original Voxlap client
	BotBrain ai;

	bool crouching() const { return input & IN_CROUCH; }
	float feet() const { return pos.z + (crouching() ? 1.35f : 2.25f); }
	bool active() const { return used && joined && team < 2; }
	bool onGround() const { return vel.z >= 0 && vel.z < 0.017f && !airborne; }
};

struct Grenade {
	V3 pos, vel;
	float fuse;
	int owner, team;
};

class Packet {
public:
	std::vector<uint8_t> d;
	explicit Packet(int type) { d.push_back(type); }
	Packet& b(int v) { d.push_back((uint8_t)v); return *this; }
	Packet& i(uint32_t v) { for (int k = 0; k < 4; k++) d.push_back(v >> (8 * k)); return *this; }
	Packet& f(float v) { uint32_t u; memcpy(&u, &v, 4); return i(u); }
	Packet& v(const V3& p) { return f(p.x).f(p.y).f(p.z); }
	Packet& c(uint32_t rgb) { return b(rgb).b(rgb >> 8).b(rgb >> 16); } // BGR order
	Packet& s(const std::string& t) { d.insert(d.end(), t.begin(), t.end()); return b(0); }
	Packet& fixed(const std::string& t, size_t n) { for (size_t k = 0; k < n; k++) b(k < t.size() ? t[k] : 0); return *this; }
};

class Game {
public:
	static constexpr int MAXP = 32;
	Config cfg;
	Map map;
	Player pl[MAXP];
	std::vector<Grenade> nades;
	float now = 0;
	V3 basePos[2], flagPos[2];
	int carrier[2] = {-1, -1}; // who holds the flag OF team i
	int teamScore[2] = {0, 0};
	float roundEnd = 0;
	NavWorker nav;
	std::shared_ptr<const NavData> navd;
	bool verbose = false;
	// arena
	enum Phase { PREP, FIGHT, OVER };
	bool arena = false;
	Phase phase = PREP;
	float phaseEnd = 0, phaseStart = 0;
	MapInfo info;
	std::vector<V3> places;    // worth visiting, reachable from both spawns
	struct { V3 pos; float at = -100; } sight[2]; // where team i last saw an enemy
	int aliveCount(int team) const;
	struct { int kills = 0, humanKills = 0, humanDeaths = 0, captures = 0, pickups = 0, shots = 0, hits = 0, walls = 0, nades = 0, stuck = 0, falls = 0, digs = 0, rounds = 0, ties = 0, env = 0; } stats;

	bool start(const Config& c);
	void tick(float dt); // fixed step
	void service(int ms);
	void shutdown();
	int humans() const;

	// used by the bot brain
	void setInput(Player& p, uint8_t in);
	void setWeaponInput(Player& p, uint8_t in);
	void setTool(Player& p, int tool);
	void startReload(Player& p);
	void fireBotWeapon(Player& p);
	void throwGrenade(Player& p, V3 vel, float fuse);
	bool buildLine(Player& p, I3 a, I3 b);
	void digAt(Player& p, I3 c);
	void damage(Player& victim, Player& by, int amount, int killType, V3 from);
	void botChat(Player& p, const char* msg);

private:
	ENetHost* host = nullptr;
	float nextUpdate = 0, nextNav = 0, nextSecond = 0;
	uint32_t mapSerial = 0;
	size_t mapIndex = 0;
	struct Gate { std::vector<I3> cells, support; std::vector<std::pair<I3, I3>> lines; uint32_t color; };
	std::vector<Gate> gates;
	bool gatesOpen = false;
	int countdown = 0;
	float nextHazard = 0, fogBack = 0;

	void arenaLoad();              // arena.cpp
	void arenaTick();
	void prepareRound(float delay);
	void openGates();
	void endRound(int winner);
	void hazards(Player& p);
	V3 arenaSpawn(int team);
	void arenaTargets(NavInput& in);
	bool onlyHuman(const Player& p) const;
	void nextMapNamed(const std::string& part);

	void newMap();
	void placeBases();
	void placeFlag(int team);
	V3 spawnPoint(int team);
	void sendTo(ENetPeer* p, const Packet& k, bool reliable = true);
	void broadcast(const Packet& k, int except = -1, bool reliable = true);
	void system(const std::string& msg, ENetPeer* only = nullptr);
	void sendMap(Player& p, bool fresh = false);
	void onPacket(Player& p, const uint8_t* d, size_t n);
	void command(Player& p, std::string line);
	void onJoin(Player& p, int team, int weapon, const std::string& name);
	void onLeave(Player& p);
	void spawn(Player& p);
	void spawnDead(Player& p);
	void balanceBots();
	Player* weakestBot(int team);
	int addBot(int team);
	void removePlayer(Player& p);
	void kill(Player& v, int by, int type);
	void dropFlag(Player& p);
	void movePlayer(Player& p, float dt);
	void boxClipMove(Player& p, float dt);
	void updateWeapon(Player& p);
	void updateObjectives();
	void updateGrenades(float dt);
	void explode(const Grenade& g);
	void destroyCells(const std::vector<I3>& cells);
	void sendWorld();
};

void botThink(Game& g, Player& p, float dt); // bot.cpp
void botHurt(Game& g, Player& p, int by);
void botSpawned(Game& g, Player& p);
