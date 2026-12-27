// Scripted player: joins a running server and checks what comes back.
#include "../src/common.h"
#include <chrono>
#include <enet/enet.h>
#include <functional>
#include <map>
#include <thread>
#include <zlib.h>

static ENetHost* host;
static ENetPeer* peer;
static std::map<int, int> count;
static std::vector<uint8_t> last[256], mapData;
static bool gone = false;
static int me = -1, team[32], hp = 100;
static bool alive[32];
static V3 pos[32];
static int failures = 0;

static float rf(const uint8_t* p) { float f; memcpy(&f, p, 4); return f; }
static V3 rv(const uint8_t* p) { return {rf(p), rf(p + 4), rf(p + 8)}; }
static void send(std::vector<uint8_t> d) { enet_peer_send(peer, 0, enet_packet_create(d.data(), d.size(), 1)); }
static void f(std::vector<uint8_t>& d, float v) { uint8_t b[4]; memcpy(b, &v, 4); d.insert(d.end(), b, b + 4); }
static void i(std::vector<uint8_t>& d, int v) { for (int k = 0; k < 4; k++) d.push_back(v >> (8 * k)); }
static bool classic = getenv("KLASSZIKUS") != nullptr; // act like the original client: no handshake
static bool wait(float sec, std::function<bool()> done = [] { return false; }) {
	auto t0 = std::chrono::steady_clock::now();
	while (!gone && std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count() < sec) {
		ENetEvent e;
		while (enet_host_service(host, &e, 5) > 0) {
			if (e.type == ENET_EVENT_TYPE_DISCONNECT) gone = true;
			if (e.type != ENET_EVENT_TYPE_RECEIVE) continue;
			const uint8_t* d = e.packet->data;
			size_t n = e.packet->dataLength;
			int t = d[0];
			count[t]++;
			last[t].assign(d, d + n);
			if (t == 18) mapData.clear();
			if (t == 19) mapData.insert(mapData.end(), d + 1, d + n);
			if (t == 15) me = d[1];
			if (t == 31 && !classic) enet_peer_send(peer, 0, enet_packet_create("\x20\x2a\0\0\0", 5, ENET_PACKET_FLAG_RELIABLE));
			if (t == 2) for (int k = 0; k < 32; k++) pos[k] = rv(d + 1 + 24 * k);
			if (t == 9) team[d[1]] = d[2], alive[d[1]] = true;
			if (t == 12) { team[d[1]] = d[3], alive[d[1]] = true; pos[d[1]] = rv(d + 4); if (d[1] == me) hp = 100; }
			if (t == 16) { alive[d[1]] = false; if (d[1] == me) hp = 0; }
			if (t == 5) hp = d[1];
			if (t == 20) alive[d[1]] = false;
			enet_packet_destroy(e.packet);
		}
		if (done()) return true;
	}
	return done();
}
static void check(const char* what, bool ok) {
	printf("%s  %s\n", ok ? "OK  " : "HIBA", what);
	failures += !ok;
}

int main(int argc, char** argv) {
	enet_initialize();
	host = enet_host_create(nullptr, 1, 1, 0, 0);
	enet_host_compress_with_range_coder(host);
	ENetAddress a;
	enet_address_set_host(&a, "127.0.0.1");
	a.port = argc > 1 ? atoi(argv[1]) : 32887;
	peer = enet_host_connect(host, &a, 1, 3);
	check("palya es allapot megerkezik", wait(10, [] { return me >= 0; }));
	std::vector<uint8_t> raw(16 << 20);
	uLongf n = raw.size();
	check("palya kicsomagolhato", uncompress(raw.data(), &n, mapData.data(), mapData.size()) == Z_OK && n > 512 * 512 * 4);
	if (argc > 3) { FILE* o = fopen(argv[3], "wb"); fwrite(raw.data(), 1, n, o); fclose(o); }
	auto join = std::vector<uint8_t>{9, 0, 0, 0, 2, 0, 0, 0, 0, 1, 2, 3, 'T', 'e', 's', 't', 0};
	send(join);
	check("belepes utan megszuletek", wait(3, [] { return me >= 0 && alive[me]; }));
	wait(.5f);
	int c[2] = {0, 0};
	for (int k = 0; k < 32; k++) if (alive[k]) c[team[k] & 1]++;
	printf("      elok: %d kek, %d zold\n", c[0], c[1]);
	uint8_t m = me;
	if (getenv("ARENA")) { // run the server with --pontlimit=2
		auto gate = [](int type) { return last[type].size() > 1 && last[type][1] == 32; };
		std::vector<uint8_t> b{13, m, 0};
		i(b, (int)pos[me].x + 2), i(b, (int)pos[me].y), i(b, (int)(pos[me].z + 2.25f) - 1);
		for (int round = 0; round < 2; round++) {
			last[13].clear(), last[14].clear(), last[26].clear();
			if (!round) {
				send(b);
				check("arenaban nem lehet epiteni", !wait(.7f, [] { return !last[13].empty(); }));
			}
			check("kinyilik a kapu", wait(16, [&] { return gate(13); }));
			check("feltoltes a kor elejen", wait(1, [] { return !last[26].empty(); }));
			int foe = -1;
			for (int k = 0; k < 32; k++) if (alive[k] && team[k] != team[me]) foe = k;
			for (int n = 0; n < 3 && alive[foe]; n++) send({5, (uint8_t)foe, 1}), wait(.4f, [&] { return !alive[foe]; });
			check("fejloves ol", !alive[foe]);
			send({30, m, 1}); // the new weapon comes with the next round
			check("kor kozben nincs feleledes", !wait(6, [&] { return alive[foe]; }));
			last[27].clear(), last[23].clear();
			bool won = false;
			for (int n = 0; n < 60 && !won; n++) {
				for (int k = 0; k < 32; k++) if (alive[me] && alive[k] && team[k] != team[me]) { send({5, (uint8_t)k, 1}); break; }
				won = wait(alive[me] ? .5f : 1, [] { return !last[23].empty(); });
			}
			check("a kornek vege, pontot kap a gyoztes", won);
			check("kod a gyoztes szineben", wait(1, [] { return !last[27].empty(); }));
			if (last[23].size() > 2 && last[23][2]) break;
			last[12].clear(), last[14].clear();
			check("uj kor: ujra elek, az uj fegyverrel", wait(8, [] { return alive[me] && last[12].size(); }) && !wait(.5f, [] { return !alive[me]; }));
			check("a kapu ujra zarva", wait(1, [&] { return gate(14); }));
		}
		count[15] = 0;
		if (last[23].size() > 2 && last[23][2]) check("uj palya a meccs vegen", wait(15, [] { return count[15] > 0; }));
	}
	if (argc <= 4 && !getenv("ARENA")) { // a 4th argument skips straight to the combat part
	for (int k = 0; k < 3; k++) { send({4, m, 1}); wait(.1f); send({4, m, 0}); wait(.5f); }
	send({28, m, 0, 0});
	count[28] = 0;
	wait(4, [] { return count[28] && last[28][1] == me; });
	check("ujratoltes: 10 a tarban, 47 tartalek", last[28].size() == 4 && last[28][1] == me && last[28][2] == 10 && last[28][3] == 47);
	// place a block next to the feet and remove it
	V3 p = pos[me];
	int bx = (int)p.x + 2, by = (int)p.y, bz = (int)(p.z + 2.25f) - 1;
	std::vector<uint8_t> b{13, m, 0};
	i(b, bx), i(b, by), i(b, bz);
	count[13] = 0;
	send(b);
	check("epites visszajon a szervertol", wait(1, [&] { return last[13].size() && last[13][1] == me && last[13][2] == 0; }));
	b[2] = 1;
	send(b);
	check("bontas visszajon", wait(1, [&] { return last[13][1] == me && last[13][2] == 1; }));
	// hits: the server applies the damage
	int foe = -1;
	for (int k = 0; k < 32; k++) if (alive[k] && team[k] == 1) foe = k;
	int kills = count[16];
	if (foe >= 0) send({5, (uint8_t)foe, 1});
	check("fejloves ol", wait(1, [&] { return count[16] > kills && !alive[foe] && last[16][2] == me; }) || !alive[foe]);
	int mate = -1;
	for (int k = 0; k < 32; k++) if (alive[k] && team[k] == 0 && k != me) mate = k;
	if (mate >= 0) send({5, (uint8_t)mate, 1});
	wait(.3f);
	check("csapattarsat nem sebez", mate < 0 || alive[mate] || last[16][2] != me);
	std::vector<uint8_t> g{6, m};
	f(g, 1), f(g, p.x), f(g, p.y), f(g, p.z), f(g, .7f), f(g, 0), f(g, -.6f);
	send(g);
	check("granat robban", wait(3, [&] { return last[13].size() && last[13][1] == me && last[13][2] == 3; }));
	send({29, m, 1});
	check("csapatvaltas", wait(5, [] { return alive[me] && team[me] == 1; }));
	send({30, m, 1});
	check("fegyvervaltas", wait(5, [] { return last[12].size() && last[12][1] == me && last[12][2] == 1; }));
	// garbage must not hurt the server
	for (int k = 0; k < 4000; k++) {
		std::vector<uint8_t> z(rndi(1, 40));
		for (auto& v : z) v = rndi(0, 255);
		z[0] = rndi(0, 40);
		if (z[0] == 9) z[0] = 3;
		if (z[0] == 17 && z.size() > 3) z[3] = 'x';
		if (z[0] != 32 || !classic) send(z);
		if (k % 100 == 0) wait(.02f);
	}
	wait(1);
	count[2] = 0;
	wait(1);
	check("hibas csomagok utan is el a szerver", !gone && count[2] > 10);
	send({17, m, 0, '/', 'p', 'a', 'l', 'y', 'a', 0});
	count[15] = 0;
	check("uj palya betoltodik", wait(12, [] { return count[15] > 0; }));
	if (classic) {
		alive[me] = false;
		check("uj palyan megvarja a csapatvalasztast", !wait(1.5f, [] { return alive[me]; }));
		send(join);
	}
	check("uj palyan is megszuletek", wait(5, [] { return alive[me]; }));
	}
	printf("      csapatom a hibas csomagok utan: %d\n", team[me]);
	if (team[me] != 0) send({29, m, 0});
	check("ujra kek jatekos vagyok", wait(5, [] { return alive[me] && team[me] == 0; }));
	// walk straight at the nearest enemy without shooting back
	float total = argc > 2 ? atof(argv[2]) : 1, near = 0;
	int got = count[5], deaths = 0;
	bool was = true;
	for (float t = 0; t < total && !gone; t += .2f) {
		int e = -1;
		for (int k = 0; k < 32; k++)
			if (alive[k] && team[k] < 2 && team[k] != team[me] && (e < 0 || (pos[k] - pos[me]).len() < (pos[e] - pos[me]).len())) e = k;
		if (alive[me] && e >= 0) {
			V3 d = (pos[e] - pos[me]).norm();
			if ((pos[e] - pos[me]).len() < 60) near += .2f;
			std::vector<uint8_t> o{1};
			f(o, d.x), f(o, d.y), f(o, std::min(d.z, .3f));
			send(o);
			send({3, m, (uint8_t)(1 | ((int)(t * 5) % 4 == 0 ? 16 : 0))});
		}
		if (was && !alive[me]) deaths++;
		was = alive[me];
		wait(.2f);
	}
	printf("      %.0f mp ellenseg kozeleben: %d talalat, %d halal\n", near, count[5] - got, deaths);
	enet_peer_disconnect(peer, 0);
	wait(1);
	printf(failures ? "%d hiba\n" : "Minden rendben\n", failures);
	return failures != 0;
}
