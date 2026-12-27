#include "nav.h"
#include <chrono>

static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};

bool NavData::clearBetween(int x, int y, int a, int b) const {
	if (!Map::inXY(x, y)) return false;
	a = std::max(a, 0);
	b = std::min(b, 62);
	if (b < a) return true;
	uint64_t m = (~0ull >> (63 - b)) & (~0ull << a);
	return !(solid[y * Map::N + x] & m);
}
int NavData::levelNear(int x, int y, int level, int tol) const {
	if (!Map::inXY(x, y)) return -1;
	uint64_t s = stand[y * Map::N + x];
	for (int d = 0; d <= tol; d++)
		for (int sg : {-1, 1}) {
			int L = level + d * sg, bit = L == 64 ? 63 : L;
			if (L == 63 || bit < 0 || bit > 63) continue;
			if ((s >> bit) & 1) return L;
		}
	return -1;
}
int NavData::nodeAt(int x, int y, int level, int tol) const {
	int L = levelNear(x, y, level, tol);
	if (L < 0) return -1;
	int bit = L == 64 ? 63 : L;
	return start[y * Map::N + x] + __builtin_popcountll(stand[y * Map::N + x] & ((1ull << bit) - 1));
}
bool NavData::canStep(int x, int y, int L, int dx, int dy, int L2) const {
	int up = L - L2;
	if (up > 2 || up < -5) return false;
	int hi = std::min(L, L2);
	if (up > 0 && !clearBetween(x, y, hi - 3, hi - 1)) return false;
	if (up < 0 && !clearBetween(x + dx, y + dy, hi - 3, hi - 1)) return false;
	if (dx && dy) // no cutting through corners
		return clearBetween(x + dx, y, hi - 3, hi - 1) && clearBetween(x, y + dy, hi - 3, hi - 1);
	return true;
}
static int stepCost(int up, bool diag, bool water) {
	int c = diag ? 14 : 10;
	if (up == 1) c += 4;
	else if (up == 2) c += 22;
	else if (up < 0) c += -up * 2;
	if (water) c += 14;
	return c;
}
void NavData::build(const std::vector<uint64_t>& b) {
	const int NN = Map::N * Map::N;
	solid = b;
	stand.resize(NN);
	start.resize(NN + 1);
	uint32_t n = 0;
	for (int i = 0; i < NN; i++) {
		uint64_t s = b[i], st = s & ~(s << 1) & ~(s << 2) & ~(s << 3);
		st &= ~(1ull << 63);
		if (!((s >> 60) & 7)) st |= 1ull << 63; // wading
		stand[i] = st;
		start[i] = n;
		n += __builtin_popcountll(st);
	}
	start[NN] = n;
}
static float laneNoise(uint32_t seed, int x, int y) { // smooth 0..1
	auto h = [&](int a, int b) {
		uint32_t n = a * 73856093u ^ b * 19349663u ^ seed * 83492791u;
		n = (n ^ (n >> 13)) * 1274126177u;
		return ((n ^ (n >> 16)) & 1023) / 1023.f;
	};
	int ix = x >> 5, iy = y >> 5;
	float fx = (x & 31) / 32.f, fy = (y & 31) / 32.f;
	return (h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx) * (1 - fy) + (h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx) * fy;
}
void NavData::solve(int goal, int lane, V3 t, uint32_t seed) {
	auto& d = dist[goal][lane];
	d.assign(start.back(), FAR_);
	struct Q { int x, y, L; };
	constexpr int B = 128; // larger than any edge cost
	std::vector<Q> bucket[B];
	size_t pending = 0;
	int gx = (int)t.x, gy = (int)t.y, gz = (int)std::floor(t.z);
	for (int r = 0; r <= 6 && !pending; r++)
		for (int y = gy - r; y <= gy + r; y++)
			for (int x = gx - r; x <= gx + r; x++) {
				int L = levelNear(x, y, gz, 6);
				if (L < 0) continue;
				d[nodeAt(x, y, L)] = 0;
				bucket[0].push_back({x, y, L});
				pending++;
			}
	for (int cur = 0; pending; cur++) {
		auto& bk = bucket[cur % B];
		for (size_t i = 0; i < bk.size(); i++) {
			Q q = bk[i];
			pending--;
			if (d[nodeAt(q.x, q.y, q.L)] != cur || cur > 65000) continue;
			int extra = (int)(10 * laneNoise(seed + lane * 977, q.x, q.y));
			if (q.x > 150 && q.x < 362) extra += std::abs(q.y - (106 + 150 * lane)) / 12; // north, middle and south routes
			if (q.L != 64 && !clearBetween(q.x, q.y, q.L - 4, q.L - 4)) extra += 25; // low ceiling, easy to bump into
			for (int k = 0; k < 8; k++) {
				int x = q.x + DX[k], y = q.y + DY[k];
				if (!Map::inXY(x, y)) continue;
				uint64_t s = stand[y * Map::N + x];
				int idx = start[y * Map::N + x];
				for (; s; s &= s - 1, idx++) { // predecessor (x,y,L) walking onto q
					int L = levelOf(__builtin_ctzll(s));
					if (L - q.L > 2 || q.L - L > 5 || !canStep(x, y, L, -DX[k], -DY[k], q.L)) continue;
					int nd = cur + stepCost(L - q.L, k >= 4, q.L == 64) + extra;
					if (nd < d[idx]) {
						d[idx] = nd;
						bucket[nd % B].push_back({x, y, L});
						pending++;
					}
				}
			}
		}
		bk.clear();
	}
}
uint16_t NavData::distance(int g, int lane, int x, int y, int L) const {
	int n = nodeAt(x, y, L, 2);
	return n < 0 || dist[g][lane].empty() ? (uint16_t)FAR_ : dist[g][lane][n];
}
int NavData::follow(int g, int lane, int x, int y, int level, Step* out, int maxSteps) const {
	const auto& d = dist[g][lane];
	int L = levelNear(x, y, level, 2), n = 0;
	if (L < 0 || d.empty() || d[nodeAt(x, y, L)] == FAR_) return 0;
	while (n < maxSteps) {
		int here = d[nodeAt(x, y, L)], best = here;
		Step s{x, y, L};
		for (int k = 0; k < 8; k++) {
			int nx = x + DX[k], ny = y + DY[k];
			if (!Map::inXY(nx, ny)) continue;
			for (uint64_t m = stand[ny * Map::N + nx]; m; m &= m - 1) {
				int L2 = levelOf(__builtin_ctzll(m));
				if (!canStep(x, y, L, DX[k], DY[k], L2)) continue;
				int c = d[nodeAt(nx, ny, L2)];
				if (c < best) best = c, s = {nx, ny, L2};
			}
		}
		if (best >= here) break;
		out[n++] = s;
		x = s.x, y = s.y, L = s.level;
	}
	return n;
}

void NavWorker::begin() { th = std::thread([this] { run(); }); }
void NavWorker::stop() {
	quit = true;
	if (th.joinable()) th.join();
}
bool NavWorker::wantsInput() {
	std::lock_guard<std::mutex> l(m);
	return !hasInput;
}
void NavWorker::submit(const std::vector<uint64_t>& bits, const V3 g[4], uint32_t s) {
	std::lock_guard<std::mutex> l(m);
	inBits = bits;
	std::copy(g, g + 4, goals);
	seed = s;
	hasInput = true;
}
void NavWorker::reset() {
	std::lock_guard<std::mutex> l(m);
	hasInput = false;
	cur.reset();
}
std::shared_ptr<const NavData> NavWorker::get() {
	std::lock_guard<std::mutex> l(m);
	return cur;
}
void NavWorker::run() {
	while (!quit) {
		std::vector<uint64_t> bits;
		V3 g[4];
		uint32_t s = 0;
		{
			std::lock_guard<std::mutex> l(m);
			if (hasInput) {
				bits = inBits;
				std::copy(goals, goals + 4, g);
				s = seed;
			}
		}
		if (!bits.empty()) {
			auto nd = std::make_shared<NavData>();
			nd->build(bits);
			for (int i = 0; i < 4 && !quit; i++)
				for (int l = 0; l < NavData::LANES && !quit; l++) nd->solve(i, l, g[i], s + i * 31);
			std::lock_guard<std::mutex> l(m);
			if (hasInput && seed == s) cur = nd; // dropped if the map changed meanwhile
			hasInput = false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(bits.empty() ? 20 : 250));
	}
}
