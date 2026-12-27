#pragma once
#include "map.h"
#include <atomic>
#include <mutex>
#include <thread>

// Flow fields over every standable spot of the map, rebuilt continuously on a
// worker thread so that bots react to destroyed bridges, new walls, etc.
struct NavData {
	// Capture the flag: target = goal * LANES + lane with the goals flag0, flag1, base0, base1.
	// Arena: 0 and 1 are the prey of each team, the rest are places worth visiting.
	static constexpr int TARGETS = 12, LANES = 3;
	static constexpr int MAX_DROP = 11; // hurts only a little
	static constexpr uint16_t FAR_ = 65535;
	std::vector<uint64_t> solid, stand;
	std::vector<uint32_t> start;
	std::vector<uint16_t> dist[TARGETS];

	// Feet level: z of the block stood on, or 64 on the bottom of the water.
	static int levelOf(int bit) { return bit == 63 ? 64 : bit; }
	int nodeAt(int x, int y, int level, int tol = 0) const; // -1 when none
	int levelNear(int x, int y, int level, int tol) const;  // -1 when none
	bool canStep(int x, int y, int L, int dx, int dy, int L2) const;
	bool clearBetween(int x, int y, int zTop, int zBottom) const; // inclusive
	struct Step { int x, y, level; };
	// Follows the field downhill; returns the number of steps written.
	int follow(int target, int x, int y, int level, Step* out, int maxSteps) const;
	uint16_t distance(int target, int x, int y, int level) const;
	void build(const std::vector<uint64_t>& bits);
	void solve(int target, const struct NavInput& in);
};
struct NavInput {
	std::vector<uint64_t> bits;
	V3 targets[NavData::TARGETS];
	uint32_t seed = 0;
	bool lanes = true;             // spread over a northern, middle and southern route
	bool dry = false;              // deadly water
	int left = -1, right = 512, top = -1, bottom = 512;
};

class NavWorker {
	std::thread th;
	std::mutex m;
	std::atomic<bool> quit{false};
	NavInput input;
	bool hasInput = false;
	std::shared_ptr<const NavData> cur;
	void run();

public:
	~NavWorker() { stop(); }
	void begin();
	void stop();
	bool wantsInput();
	void submit(NavInput in);
	void reset(); // forget the old map
	std::shared_ptr<const NavData> get();
};
