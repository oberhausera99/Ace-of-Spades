// AceBots - offline bot server for Ace of Spades 0.75 clients (GPLv3, see LICENSE)
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

struct V3 {
	float x = 0, y = 0, z = 0;
	V3() {}
	V3(float a, float b, float c) : x(a), y(b), z(c) {}
	V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
	V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
	V3 operator*(float f) const { return {x * f, y * f, z * f}; }
	float dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
	float len2() const { return dot(*this); }
	float len() const { return std::sqrt(len2()); }
	float len2D() const { return std::sqrt(x * x + y * y); }
	V3 norm() const {
		float l = len();
		return l > 1e-6f ? *this * (1 / l) : V3(1, 0, 0);
	}
	bool finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};
struct I3 {
	int x, y, z;
	bool operator==(const I3& o) const { return x == o.x && y == o.y && z == o.z; }
};

inline std::mt19937& rng() {
	static thread_local std::mt19937 r{std::random_device{}()};
	return r;
}
inline float rnd(float a = 0, float b = 1) { return std::uniform_real_distribution<float>(a, b)(rng()); }
inline float gauss() { return std::normal_distribution<float>(0, 1)(rng()); }
inline int rndi(int a, int b) { return std::uniform_int_distribution<int>(a, b)(rng()); } // inclusive
inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float wrapAngle(float a) {
	while (a > (float)M_PI) a -= 2 * (float)M_PI;
	while (a < -(float)M_PI) a += 2 * (float)M_PI;
	return a;
}
