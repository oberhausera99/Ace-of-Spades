#include "map.h"
#include <unordered_set>

bool Map::isSurface(int x, int y, int z) const {
	if (!solid(x, y, z)) return false;
	if (z == 0) return true;
	if (x > 0 && !solid(x - 1, y, z)) return true;
	if (x < N - 1 && !solid(x + 1, y, z)) return true;
	if (y > 0 && !solid(x, y - 1, z)) return true;
	if (y < N - 1 && !solid(x, y + 1, z)) return true;
	return !solid(x, y, z - 1) || (z < D - 1 && !solid(x, y, z + 1));
}

bool Map::raycast(V3 o, V3 d, float maxDist, I3* hit, float* dist) const {
	int c[3] = {(int)std::floor(o.x), (int)std::floor(o.y), (int)std::floor(o.z)};
	float op[3] = {o.x, o.y, o.z}, dp[3] = {d.x, d.y, d.z}, tmax[3], tdelta[3];
	int step[3];
	for (int i = 0; i < 3; i++) {
		if (std::fabs(dp[i]) < 1e-9f) {
			step[i] = 0;
			tmax[i] = tdelta[i] = 1e30f;
		} else {
			step[i] = dp[i] > 0 ? 1 : -1;
			tdelta[i] = std::fabs(1 / dp[i]);
			tmax[i] = ((dp[i] > 0 ? c[i] + 1 : c[i]) - op[i]) / dp[i];
		}
	}
	float t = 0;
	while (t <= maxDist) {
		if (solid(c[0], c[1], c[2])) {
			if (hit) *hit = {c[0], c[1], c[2]};
			if (dist) *dist = t;
			return true;
		}
		if ((c[2] < 0 && step[2] <= 0) || c[0] < -2 || c[1] < -2 || c[0] > N + 1 || c[1] > N + 1) return false;
		int a = tmax[0] < tmax[1] ? (tmax[0] < tmax[2] ? 0 : 2) : (tmax[1] < tmax[2] ? 1 : 2);
		t = tmax[a];
		tmax[a] += tdelta[a];
		c[a] += step[a];
	}
	return false;
}

void Map::collapseAround(const std::vector<I3>& removed) {
	static const int off[6][3] = {{0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}};
	auto key = [](int x, int y, int z) { return (y * N + x) * D + z; };
	std::unordered_set<int> grounded;
	for (const I3& r : removed)
		for (auto& f : off) {
			int sx = r.x + f[0], sy = r.y + f[1], sz = r.z + f[2];
			if (!inXY(sx, sy) || !solid(sx, sy, sz) || sz >= 62 || grounded.count(key(sx, sy, sz))) continue;
			std::vector<int> stack{key(sx, sy, sz)};
			std::unordered_set<int> seen{stack[0]};
			bool ground = false;
			while (!stack.empty() && !ground) {
				int k = stack.back();
				stack.pop_back();
				int z = k % D, x = (k / D) % N, y = k / D / N;
				for (auto& g : off) { // the downward neighbour is pushed last, so it is explored first
					int nx = x + g[0], ny = y + g[1], nz = z + g[2];
					if (nz < 0 || !inXY(nx, ny) || !solid(nx, ny, nz)) continue;
					int nk = key(nx, ny, nz);
					if (nz >= 62 || grounded.count(nk)) {
						ground = true;
						break;
					}
					if (seen.insert(nk).second) stack.push_back(nk);
				}
			}
			if (ground) grounded.insert(seen.begin(), seen.end());
			else
				for (int k : seen) clear((k / D) % N, k / D / N, k % D);
		}
}

std::vector<uint8_t> Map::toVxl() const {
	std::vector<uint8_t> out;
	out.reserve(8 << 20);
	auto put = [&](int x, int y, int z) {
		uint32_t c = color[(y * N + x) * D + z];
		out.push_back(c & 255);
		out.push_back((c >> 8) & 255);
		out.push_back((c >> 16) & 255);
		out.push_back(0x80);
	};
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			int z = 0;
			while (z < D) {
				int air = z;
				while (z < D && !solid(x, y, z)) z++;
				int topS = z;
				while (z < D && isSurface(x, y, z)) z++;
				int topE = z;
				while (z < D && solid(x, y, z) && !isSurface(x, y, z)) z++;
				int botS = z, j = z;
				while (j < D && isSurface(x, y, j)) j++;
				if (j != D)
					while (isSurface(x, y, z)) z++;
				int botE = z;
				int nTop = topE - topS, nBot = botE - botS;
				out.push_back(z == D ? 0 : nTop + nBot + 1);
				out.push_back(topS);
				out.push_back(topE - 1);
				out.push_back(air);
				for (int i = topS; i < topE; i++) put(x, y, i);
				for (int i = botS; i < botE; i++) put(x, y, i);
			}
		}
	return out;
}

bool Map::fromVxl(const std::vector<uint8_t>& d) {
	size_t p = 0;
	auto rd = [&](size_t o) -> uint32_t {
		return o + 3 < d.size() ? d[o] | d[o + 1] << 8 | d[o + 2] << 16 : 0;
	};
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			bits[y * N + x] = ~0ull;
			int z = 0;
			for (;;) {
				if (p + 4 > d.size()) return false;
				int n = d[p], ts = d[p + 1], te = d[p + 2];
				if (ts > 64 || te > 63) return false;
				for (int i = z; i < ts && i < 63; i++) bits[y * N + x] &= ~(1ull << i);
				size_t c = p + 4;
				for (z = ts; z <= te; z++, c += 4) set(x, y, z, rd(c));
				int lenB = te - ts + 1;
				if (n == 0) {
					p += 4 * (lenB + 1);
					break;
				}
				int lenT = n - 1 - lenB;
				p += n * 4;
				if (p + 4 > d.size() || lenT < 0) return false;
				int be = d[p + 3];
				if (be > 64 || be < lenT) return false;
				for (z = be - lenT; z < be; z++, c += 4) set(x, y, z, rd(c));
			}
		}
	return true;
}

// ---------------------------------------------------------------- generator
namespace {
struct Noise {
	uint32_t s;
	float h(int x, int y) const {
		uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + s * 2246822519u;
		n = (n ^ (n >> 13)) * 1274126177u;
		n ^= n >> 16;
		return (n & 0xffffff) / (float)0xffffff;
	}
	float at(float x, float y) const {
		int ix = (int)std::floor(x), iy = (int)std::floor(y);
		float fx = x - ix, fy = y - iy;
		fx = fx * fx * (3 - 2 * fx);
		fy = fy * fy * (3 - 2 * fy);
		float a = h(ix, iy) * (1 - fx) + h(ix + 1, iy) * fx;
		float b = h(ix, iy + 1) * (1 - fx) + h(ix + 1, iy + 1) * fx;
		return a * (1 - fy) + b * fy;
	}
	float fbm(float x, float y, int oct) const {
		float v = 0, a = .5f, t = 0;
		for (int i = 0; i < oct; i++, a *= .5f, x *= 2.03f, y *= 2.03f) v += at(x + i * 37, y - i * 91) * a, t += a;
		return v / t;
	}
};
uint32_t mix(uint32_t a, uint32_t b, float t) {
	t = clampf(t, 0, 1);
	auto c = [&](int s) { return (uint32_t)(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t) << s; };
	return c(0) | c(8) | c(16);
}
uint32_t shade(uint32_t a, float f) {
	auto c = [&](int s) { return (uint32_t)clampf(((a >> s) & 255) * f, 0, 255) << s; };
	return c(0) | c(8) | c(16);
}
struct Theme {
	const char* name;
	uint32_t fog, low, mid, high, sand, water, leaf, trunk, brick;
	int trees;
	float hills;
};
const Theme themes[] = {
  {"Zöld dombok", 0x80C8F0, 0x4C8A2E, 0x5F9A38, 0x8A8B62, 0xB9A56C, 0x2F6FA5, 0x3B7A26, 0x5B3F26, 0x9A5A44, 420, 30},
  {"Sivatag", 0xE6CFA0, 0xC9A867, 0xD2B377, 0xA9764C, 0xD9C08A, 0x3B8C9A, 0x5F8A3A, 0x6B4A2C, 0xC7A070, 110, 25},
  {"Téli hegyek", 0xC4D4E2, 0xDDE6EE, 0xEEF3F8, 0x9AA3AD, 0xB8C2C8, 0x4F86AD, 0x2F5A44, 0x4A3526, 0x7A6A66, 380, 38},
};
}

void Map::generate(uint32_t seed, int theme) {
	const Theme& T = themes[(unsigned)theme % 3];
	fog = T.fog;
	name = T.name;
	Noise n1{seed}, n2{seed + 1}, n3{seed + 2}, n4{seed + 3};
	std::mt19937 r(seed);
	auto ri = [&](int a, int b) { return a + (int)(r() % (unsigned)(b - a + 1)); };
	std::vector<float> H(N * N);
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			float f = n1.fbm(x / 95.f, y / 95.f, 5);
			float ridge = 1 - std::fabs(2 * n2.fbm(x / 130.f, y / 130.f, 4) - 1);
			float h = 5 + T.hills * std::pow(f, 1.6f) + 10 * ridge * ridge * f;
			// a river winding between the two teams
			float rx = 256 + 60 * (n3.at(y / 90.f, 7) - .5f) * 2 + 14 * std::sin(y / 37.f);
			float rd = std::fabs(x - rx) - 7;
			h = rd < 0 ? -1 : h * clampf(rd / 34, 0, 1) + 1.2f * clampf(rd / 4, 0, 1);
			// flatter ground around the bases
			for (int b = 0; b < 2; b++) {
				float dx = x - (b ? 402.f : 110.f), dy = y - 256.f, d = std::sqrt(dx * dx + dy * dy);
				float k = clampf((d - 14) / 34, 0, 1);
				k = k * k * (3 - 2 * k);
				h = h * k + 12 * (1 - k);
			}
			H[y * N + x] = h;
		}
	auto h = [&](int x, int y) { return H[std::min(std::max(y, 0), N - 1) * N + std::min(std::max(x, 0), N - 1)]; };
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++) {
			int top = 63 - (int)std::floor(clampf(h(x, y), 0, 55));
			float grain = n4.h(x, y);
			bits[y * N + x] = ~0ull << top;
			if (top >= 63) {
				color[(y * N + x) * D + 63] = shade(T.water, .92f + .16f * n4.at(x / 5.f, y / 5.f));
				continue;
			}
			float sx = h(x + 1, y) - h(x - 1, y), sy = h(x, y + 1) - h(x, y - 1);
			float light = clampf(.98f + .16f * sx + .10f * sy, .6f, 1.25f) * (.94f + .12f * grain);
			float alt = clampf((63 - top) / 34.f, 0, 1), patch = n4.at(x / 11.f, y / 11.f);
			uint32_t c = mix(mix(T.low, T.mid, patch), T.high, clampf((alt - .45f) * 2.2f, 0, 1));
			if (top >= 61) c = mix(T.sand, c, .15f);
			for (int z = top; z < 63; z++) {
				float dep = clampf((z - top - 1) / 6.f, 0, 1);
				uint32_t cc = z == top ? c : mix(mix(c, 0x7A5A3C, .65f), 0x77726C, dep);
				color[(y * N + x) * D + z] = shade(cc, light * (z == top ? 1 : .88f));
			}
			color[(y * N + x) * D + 63] = shade(0x6A625A, light);
		}
	auto nearBase = [&](int x, int y, int rad) {
		for (int bx : {110, 402})
			if ((x - bx) * (x - bx) + (y - 256) * (y - 256) < rad * rad) return true;
		return false;
	};
	// Bridges, so there are dry ways across the river
	for (int by : {ri(60, 110), ri(235, 275), ri(400, 450)}) {
		int a = 256, b = 256;
		for (int x = 150; x < 360; x++)
			if (top(x, by) >= 63) {
				a = x;
				break;
			}
		for (int x = 360; x > 150; x--)
			if (top(x, by) >= 63) {
				b = x;
				break;
			}
		if (b <= a) continue;
		for (int x = a - 3; x <= b + 3; x++)
			for (int y = by - 2; y <= by + 2; y++) {
				uint32_t c = shade(0x8A6238, (x % 2 ? .9f : 1.05f) * (.95f + .1f * n4.h(x, y)));
				if (top(x, y) > 61) set(x, y, 61, c);
				if ((y == by - 2 || y == by + 2) && x % 4 == 0 && top(x, y) >= 61)
					for (int z = 60; z < 63; z++) set(x, y, z, shade(0x6B4A2C, .9f));
			}
	}
	// Ruined brick houses, giving cover and rooftops
	for (int i = 0; i < 26; i++) {
		int w = ri(7, 11), d = ri(7, 11), x0 = ri(20, N - 40), y0 = ri(20, N - 40), ht = ri(5, 7);
		int lo = 0, hi = 63;
		for (int y = y0; y < y0 + d; y++)
			for (int x = x0; x < x0 + w; x++) lo = std::max(lo, top(x, y)), hi = std::min(hi, top(x, y));
		if (lo >= 62 || lo - hi > 5 || nearBase(x0, y0, 26)) continue;
		int fl = (lo + hi) / 2;
		bool roof = ri(0, 2) == 0;
		int doorA = ri(2, w - 4), doorB = ri(2, w - 4), doorC = ri(2, d - 4);
		for (int y = y0; y < y0 + d; y++)
			for (int x = x0; x < x0 + w; x++) {
				for (int z = 0; z < fl; z++) clear(x, y, z);
				for (int z = fl; z < 63; z++)
					if (z == fl || !solid(x, y, z)) set(x, y, z, shade(0x8C8880, .9f + .15f * n4.h(x, y)));
				int lx = x - x0, ly = y - y0;
				bool wall = lx == 0 || ly == 0 || lx == w - 1 || ly == d - 1;
				bool door = (ly == 0 && lx >= doorA && lx < doorA + 2) || (ly == d - 1 && lx >= doorB && lx < doorB + 2) ||
				            (lx == 0 && ly >= doorC && ly < doorC + 2);
				int hh = roof ? ht : std::max(1, ht - (int)(n4.at(x / 2.5f, y / 2.5f) * 4));
				if (wall)
					for (int k = 1; k <= hh; k++) {
						if (door && k <= 4) continue;
						if (k == 2 && (lx + ly) % 3 == 1) continue; // windows
						set(x, y, fl - k, shade(T.brick, ((k + lx + ly) % 2 ? .9f : 1.05f) * (.93f + .14f * n4.h(x + k * 7, y))));
					}
				if (roof) set(x, y, fl - ht - 1, shade(0x6F6259, .9f + .2f * n4.h(x, y)));
			}
	}
	// Low walls / sandbags in no man's land
	for (int i = 0; i < 70; i++) {
		int x = ri(110, 400), y = ri(20, N - 20), len = ri(4, 8);
		bool along = ri(0, 1);
		for (int k = 0; k < len; k++) {
			int cx = x + (along ? k : 0), cy = y + (along ? 0 : k), t = top(cx, cy);
			if (t >= 62) continue;
			for (int q = 1; q <= 2; q++) set(cx, cy, t - q, shade(0xA79A74, (k + q) % 2 ? .9f : 1.04f));
		}
	}
	for (int i = 0; i < T.trees; i++) {
		int x = ri(6, N - 7), y = ri(6, N - 7), t = top(x, y), ht = ri(5, 8);
		if (t >= 61 || t < 14 || nearBase(x, y, 18)) continue;
		uint32_t g = color[(y * N + x) * D + t];
		if (((g >> 16) & 255) == ((g >> 8) & 255)) continue; // not on concrete
		if (n2.at(x / 40.f, y / 40.f) < .38f) continue;       // clearings
		for (int k = 1; k <= ht; k++) set(x, y, t - k, shade(T.trunk, .9f + .2f * n4.h(x + k, y)));
		int rad = ri(2, 3);
		for (int dz = -rad; dz <= rad; dz++)
			for (int dy = -rad; dy <= rad; dy++)
				for (int dx = -rad; dx <= rad; dx++) {
					float q = dx * dx + dy * dy + dz * dz * 1.3f;
					int cz = t - ht - 1 + dz;
					if (q > rad * rad + .6f || cz < 1 || solid(x + dx, y + dy, cz)) continue;
					if (q > rad * rad - 2 && n4.h(x + dx * 3 + dz, y + dy * 5) < .3f) continue;
					set(x + dx, y + dy, cz, shade(T.leaf, .85f + .08f * -dz + .25f * n4.h(x + dx + dz * 9, y + dy)));
				}
	}
	// A few sheared-off leaves may float: drop whatever is not attached.
	for (int y = 0; y < N; y++)
		for (int x = 0; x < N; x++)
			for (int z = 1; z < 62; z++)
				if (solid(x, y, z) && !hasNeighbour(x, y, z)) clear(x, y, z);
}

std::vector<I3> cubeLine(I3 v1, I3 v2, int maxLength) { // must match the client's World::CubeLine
	I3 c = v1;
	long dX = std::labs(v2.x - v1.x), dY = std::labs(v2.y - v1.y), dZ = std::labs(v2.z - v1.z);
	long ixi = v2.x < v1.x ? -1 : 1, iyi = v2.y < v1.y ? -1 : 1, izi = v2.z < v1.z ? -1 : 1;
	long dx, dy, dz, dxi, dyi, dzi, f = 0x3FFFFFFF / Map::N;
	std::vector<I3> ret;
	if (dX >= dY && dX >= dZ) {
		dxi = 1024, dx = 512;
		dyi = dY ? dX * 1024 / dY : f, dy = dyi / 2;
		dzi = dZ ? dX * 1024 / dZ : f, dz = dzi / 2;
	} else if (dY >= dZ) {
		dyi = 1024, dy = 512;
		dxi = dX ? dY * 1024 / dX : f, dx = dxi / 2;
		dzi = dZ ? dY * 1024 / dZ : f, dz = dzi / 2;
	} else {
		dzi = 1024, dz = 512;
		dxi = dX ? dZ * 1024 / dX : f, dx = dxi / 2;
		dyi = dY ? dZ * 1024 / dY : f, dy = dyi / 2;
	}
	if (ixi >= 0) dx = dxi - dx;
	if (iyi >= 0) dy = dyi - dy;
	if (izi >= 0) dz = dzi - dz;
	for (;;) {
		ret.push_back(c);
		if ((int)ret.size() == maxLength || c == v2) break;
		if (dz <= dx && dz <= dy) {
			c.z += izi;
			if (c.z < 0 || c.z >= Map::D) break;
			dz += dzi;
		} else if (dx < dy) {
			c.x += ixi;
			if (c.x < 0 || c.x >= Map::N) break;
			dx += dxi;
		} else {
			c.y += iyi;
			if (c.y < 0 || c.y >= Map::N) break;
			dy += dyi;
		}
	}
	return ret;
}
