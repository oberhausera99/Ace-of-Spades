#include "mapinfo.h"
#include "ngmap.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
namespace fs = std::filesystem;

// The files are Python source, but the interesting parts are plain literals.
static size_t findKey(const std::string& s, const std::string& key) {
	for (char q : {'\'', '"'}) {
		size_t p = s.find(q + key + q);
		if (p != std::string::npos) return p + key.size() + 2;
	}
	return std::string::npos;
}
static std::vector<int> numbers(const std::string& s, size_t p) { // of the bracketed literal or single number at p
	std::vector<int> r;
	int depth = 0;
	for (; p < s.size(); p++) {
		char c = s[p];
		if (c == '(' || c == '[' || c == '{') depth++;
		else if (c == ')' || c == ']' || c == '}') { if (--depth <= 0) break; }
		else if (isdigit((unsigned char)c)) {
			bool neg = p && s[p - 1] == '-';
			int v = 0;
			while (p < s.size() && isdigit((unsigned char)s[p])) v = std::min(v * 10 + (s[p++] - '0'), 100000);
			if (p < s.size() && s[p] == '.') while (p + 1 < s.size() && isdigit((unsigned char)s[p + 1])) p++;
			else p--;
			r.push_back(neg ? -v : v);
			if (!depth) break;
		} else if (c == ',' && !depth) break;
	}
	return r;
}
static size_t variable(const std::string& s, const std::string& name) { // position after "name =" at a line start
	for (size_t p = 0; (p = s.find(name, p)) != std::string::npos; p++) {
		if (p && s[p - 1] != '\n') continue;
		size_t q = s.find_first_not_of(" \t", p + name.size());
		if (q != std::string::npos && s[q] == '=') return q + 1;
	}
	return std::string::npos;
}
static std::string text(const std::string& s, const std::string& name) {
	size_t p = variable(s, name);
	if (p == std::string::npos) return "";
	p = s.find_first_of("'\"\n", p);
	if (p == std::string::npos || s[p] == '\n') return "";
	size_t e = s.find_first_of(std::string(1, s[p]) + "\n", p + 1);
	return e == std::string::npos ? "" : s.substr(p + 1, e - p - 1);
}

std::vector<uint8_t> readMapFile(const std::string& file) {
	std::ifstream f(fs::u8path(file), std::ios::binary);
	std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
	if (!ngmap_version(d.data(), d.size()) || fs::u8path(file).extension() != ".ngmap") return d;
	uint8_t* vxl = nullptr;
	size_t size = 0;
	int w = 0, h = 0, z = 0;
	int err = ngmap_decode(d.data(), d.size(), &vxl, &size, &w, &h, &z);
	d.clear();
	if (!err && w == 512 && h == 512 && z == 64) d.assign(vxl, vxl + size);
	if (!err) free(vxl);
	return d;
}

MapInfo readMapInfo(const std::string& vxl) {
	MapInfo m;
	m.file = vxl;
	fs::path path = fs::u8path(vxl);
	m.name = path.stem().u8string();
	std::ifstream f(path.replace_extension(".txt"), std::ios::binary);
	std::string raw((std::istreambuf_iterator<char>(f)), {}), s;
	bool comment = false;
	for (char c : raw) {
		if (c == '#') comment = true;
		if (c == '\n') comment = false;
		if (!comment && c != '\r') s += c;
	}
	std::string n = text(s, "name");
	if (!n.empty()) m.name = n;
	m.author = text(s, "author");
	size_t p = variable(s, "fog");
	if (p != std::string::npos) {
		auto v = numbers(s, p);
		if (v.size() >= 3) m.fog = (v[0] << 16 | v[1] << 8 | v[2]) & 0xFFFFFF;
	}
	auto triples = [&](const std::string& key) {
		std::vector<I3> r;
		size_t q = findKey(s, key);
		if (q == std::string::npos) return r;
		auto v = numbers(s, q);
		for (size_t i = 0; i + 2 < v.size(); i += 3)
			if ((unsigned)v[i] < 512 && (unsigned)v[i + 1] < 512 && (unsigned)v[i + 2] < 64) r.push_back({v[i], v[i + 1], v[i + 2]});
		return r;
	};
	const char* team[2] = {"arena_blue_spawn", "arena_green_spawn"};
	for (int t = 0; t < 2; t++)
		for (const char* plural : {"s", ""})
			if (m.spawns[t].empty())
				for (auto& c : triples(std::string(team[t]) + plural)) m.spawns[t].push_back(V3((float)c.x, (float)c.y, (float)c.z));
	m.gates = triples("arena_gates");
	const char* spots[4] = {"BLUE_FLAG", "GREEN_FLAG", "BLUE_BASE", "GREEN_BASE"};
	for (int i = 0; i < 4; i++) { // if entity_id == BLUE_FLAG: return (x, y, z)
		size_t q = s.find(std::string("== ") + spots[i]), r = q == std::string::npos ? q : s.find("return", q);
		if (r == std::string::npos || r - q > 80) continue;
		size_t o = s.find_first_not_of(" ", r + 6);
		auto v = o != std::string::npos && s[o] == '(' ? numbers(s, o) : std::vector<int>();
		if (v.size() == 3 && v[0] > 0 && v[0] < 511 && v[1] > 0 && v[1] < 511 && v[2] < 64)
			(i < 2 ? m.flag[i] : m.base[i - 2]) = V3(v[0] + .5f, v[1] + .5f, (float)std::max(v[2], 1));
	}
	auto one = [&](const char* key, int def, size_t from = 0) {
		size_t q = findKey(from ? s.substr(from) : s, key);
		if (q == std::string::npos) return def;
		auto v = numbers(s, q + from);
		return v.empty() ? def : v[0];
	};
	m.waterDamage = std::max(0, one("water_damage", 0));
	size_t b = findKey(s, "boundary_damage");
	if (b != std::string::npos) {
		m.left = one("left", 0, b), m.right = one("right", 511, b), m.top = one("top", 0, b), m.bottom = one("bottom", 511, b);
		m.boundDamage = std::max(0, one("damage", 0, b));
	}
	return m;
}
std::vector<MapInfo> listMaps(const std::string& dir) {
	std::vector<MapInfo> r;
	std::error_code ec;
	for (auto& e : fs::directory_iterator(fs::u8path(dir), ec)) {
		std::string ext = e.path().extension().u8string();
		for (char& c : ext) c = (char)tolower((unsigned char)c);
		if (ext == ".vxl" || ext == ".ngmap") r.push_back(readMapInfo(e.path().u8string()));
	}
	std::sort(r.begin(), r.end(), [](const MapInfo& a, const MapInfo& b) { return a.name < b.name; });
	return r;
}
