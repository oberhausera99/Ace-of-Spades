#pragma once
#include "common.h"

// 512x512x64 voxel map. z grows downwards; z=63 is the indestructible water bed.
struct Map {
	static constexpr int N = 512, D = 64;
	std::vector<uint64_t> bits;   // per column, bit z = solid
	std::vector<uint32_t> color;  // 0xRRGGBB
	uint32_t fog = 0x80E8FF;
	std::string name;

	Map() : bits(N * N, 1ull << 63), color(N * N * D, 0x674028) {}
	static bool inXY(int x, int y) { return (unsigned)x < N && (unsigned)y < N; }
	uint64_t col(int x, int y) const { return bits[y * N + x]; }
	bool solid(int x, int y, int z) const {
		if (!inXY(x, y) || z < 0) return false;
		if (z >= D) return true;
		return (col(x, y) >> z) & 1;
	}
	void set(int x, int y, int z, uint32_t c) {
		if (!inXY(x, y) || (unsigned)z >= D) return;
		bits[y * N + x] |= 1ull << z;
		color[(y * N + x) * D + z] = c;
	}
	void clear(int x, int y, int z) {
		if (inXY(x, y) && z >= 0 && z < 63) bits[y * N + x] &= ~(1ull << z);
	}
	// Collision test used by player movement (same rules as the client).
	bool clipBox(float fx, float fy, float fz) const {
		int x = (int)std::floor(fx), y = (int)std::floor(fy), z = (int)std::floor(fz);
		if (!inXY(x, y)) return true;
		if (z < 0) return false;
		if (z == D - 1) z = D - 2;
		else if (z >= D) return true;
		return solid(x, y, z);
	}
	bool clipWorld(int x, int y, int z) const {
		if (!inXY(x, y) || z < 0) return false;
		if (z == D - 1) z = D - 2;
		else if (z >= D - 1) return true;
		return solid(x, y, z);
	}
	int top(int x, int y) const { // z of the topmost solid block
		uint64_t b = inXY(x, y) ? col(x, y) : 1ull << 63;
		return b ? __builtin_ctzll(b) : 63;
	}
	bool isSurface(int x, int y, int z) const;
	bool hasNeighbour(int x, int y, int z) const {
		return solid(x + 1, y, z) || solid(x - 1, y, z) || solid(x, y + 1, z) || solid(x, y - 1, z) ||
		       solid(x, y, z + 1) || solid(x, y, z - 1);
	}
	// Returns true when a block is hit within maxDist.
	bool raycast(V3 o, V3 dir, float maxDist, I3* hit = nullptr, float* dist = nullptr) const;
	bool canSee(V3 a, V3 b) const {
		V3 d = b - a;
		float l = d.len();
		return l < 0.01f || !raycast(a, d * (1 / l), l);
	}
	// Removes everything no longer connected to the ground around the given cells.
	void collapseAround(const std::vector<I3>& removed);
	std::vector<uint8_t> toVxl() const;
	bool fromVxl(const std::vector<uint8_t>& data);
	void generate(uint32_t seed, int theme);
	bool isWater(int x, int y) const { return top(x, y) >= 63; }
};

std::vector<I3> cubeLine(I3 a, I3 b, int maxLen);
