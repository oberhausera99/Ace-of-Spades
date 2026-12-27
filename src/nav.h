#pragma once
#include "map.h"
#include <atomic>
#include <mutex>
#include <thread>

// Flow fields over every standable spot of the map, rebuilt continuously on a
// worker thread so that bots react to destroyed bridges, new walls, etc.
struct NavData {
	static constexpr int GOALS = 4, LANES = 3; // goals: flag0, flag1, base0, base1
	static constexpr uint16_t FAR_ = 65535;
	std::vector<uint64_t> solid, stand;
	std::vector<uint32_t> start;
	std::vector<uint16_t> dist[GOALS][LANES];

	// Feet level: z of the block stood on, or 64 on the bottom of the water.
	static int levelOf(int bit) { return bit == 63 ? 64 : bit; }
	int nodeAt(int x, int y, int level, int tol = 0) const; // -1 when none
	int levelNear(int x, int y, int level, int tol) const;  // -1 when none
	bool canStep(int x, int y, int L, int dx, int dy, int L2) const;
	bool clearBetween(int x, int y, int zTop, int zBottom) const; // inclusive
	struct Step { int x, y, level; };
	// Follows the field downhill; returns the number of steps written.
	int follow(int goal, int lane, int x, int y, int level, Step* out, int maxSteps) const;
	uint16_t distance(int goal, int lane, int x, int y, int level) const;
	void build(const std::vector<uint64_t>& bits);
	void solve(int goal, int lane, V3 target, uint32_t seed);
};

class NavWorker {
	std::thread th;
	std::mutex m;
	std::atomic<bool> quit{false};
	std::vector<uint64_t> inBits;
	V3 goals[4];
	uint32_t seed = 0;
	bool hasInput = false;
	std::shared_ptr<const NavData> cur;
	void run();

public:
	~NavWorker() { stop(); }
	void begin();
	void stop();
	bool wantsInput();
	void submit(const std::vector<uint64_t>& bits, const V3 g[4], uint32_t seed);
	void reset(); // forget the old map
	std::shared_ptr<const NavData> get();
};
