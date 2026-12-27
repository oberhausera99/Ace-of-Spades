#pragma once
#include "common.h"

// What the classic servers kept in the .txt file next to a .vxl map.
struct MapInfo {
	std::string file, name, author;      // file: path of the .vxl or .ngmap, empty for a generated map
	std::vector<V3> spawns[2];
	std::vector<I3> gates;               // one block of every gate
	V3 flag[2], base[2];                 // capture the flag; x = 0 when the map does not say
	uint32_t fog = 0x80E8FF;
	int waterDamage = 0, boundDamage = 0;
	int left = 0, right = 511, top = 0, bottom = 511;
	bool arena() const { return !spawns[0].empty() && !spawns[1].empty(); }
	bool inside(float x, float y) const { return !boundDamage || (x > left && x < right && y > top && y < bottom); }
};
std::vector<uint8_t> readMapFile(const std::string& file); // the .vxl bytes of a .vxl or .ngmap; empty when unusable
MapInfo readMapInfo(const std::string& vxl);
std::vector<MapInfo> listMaps(const std::string& dir); // sorted by name
