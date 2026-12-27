#pragma once
#include <string>

static constexpr int VERSION = 5;
static const char* const UPDATE_SOURCE = "https://raw.githubusercontent.com/oberhausera99/ace-of-spades/HEAD/frissites/";

// Fetches what has changed since the last start. True when the program itself was
// replaced and the new one is already running. filesOnly: leave the program alone.
bool updateFiles(const std::string& source, bool filesOnly);
