#pragma once
#include "game.h"

struct ServerEntry {
	std::string name, mode, map;
	std::vector<std::string> rotation; // starts with the map shown
	int theme = -1;                    // for generated maps
};
std::vector<ServerEntry> makeServers(const std::string& mapDir);
void saveOption(const std::string& key, const std::string& value, const char* file = "botok.ini");
// Shows the window until a server is picked; -1 when it is closed.
int pickServer(const std::vector<ServerEntry>& servers, Config& cfg, int selected);
