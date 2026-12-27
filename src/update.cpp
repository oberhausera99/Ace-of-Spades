// Self update. lista.txt holds a line for each file: sha256, name in the source folder, path next to us.
// Maps come straight from the public archive they are kept in: there the name is a full address.
#ifdef _WIN32
#include "update.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

namespace {
const char* const SELF = "JatekBotokkal.exe";
const char* const OLD = "JatekBotokkal.regi";

std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

bool fetch(const std::string& url, std::string& out, size_t limit, int timeout) {
	std::wstring u = wide(url);
	wchar_t host[256] = {0}, path[1024] = {0};
	URL_COMPONENTS c{};
	c.dwStructSize = sizeof c;
	c.lpszHostName = host, c.dwHostNameLength = 255, c.lpszUrlPath = path, c.dwUrlPathLength = 1023;
	if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c)) return false;
	HINTERNET s = WinHttpOpen(L"AoS-botok", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0), con = nullptr, r = nullptr;
	bool ok = false;
	if (s) {
		DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
		WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
		WinHttpSetTimeouts(s, timeout, timeout, timeout, timeout);
		con = WinHttpConnect(s, host, c.nPort, 0);
	}
	if (con) r = WinHttpOpenRequest(con, L"GET", path, nullptr, nullptr, nullptr, c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
	if (r && WinHttpSendRequest(r, L"Cache-Control: no-cache\r\n", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
		DWORD code = 0, n = sizeof code;
		WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
		ok = code == 200;
		out.clear();
		std::vector<char> buf(65536);
		while (ok) {
			DWORD got = 0;
			if (!WinHttpReadData(r, buf.data(), (DWORD)buf.size(), &got) || out.size() + got > limit) ok = false;
			else if (!got) break;
			else out.append(buf.data(), got);
		}
	}
	for (HINTERNET h : {r, con, s})
		if (h) WinHttpCloseHandle(h);
	return ok;
}
std::string sha256(const std::string& data) {
	BCRYPT_ALG_HANDLE a = nullptr;
	BCRYPT_HASH_HANDLE h = nullptr;
	unsigned char d[32];
	std::string r;
	if (BCryptOpenAlgorithmProvider(&a, L"SHA256", nullptr, 0) == 0 && BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0) == 0 &&
	    BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 && BCryptFinishHash(h, d, 32, 0) == 0)
		for (unsigned char b : d) r += "0123456789abcdef"[b >> 4], r += "0123456789abcdef"[b & 15];
	if (h) BCryptDestroyHash(h);
	if (a) BCryptCloseAlgorithmProvider(a, 0);
	return r;
}
std::string slurp(const std::string& f) {
	std::ifstream in(f, std::ios::binary);
	return std::string((std::istreambuf_iterator<char>(in)), {});
}
bool plain(const std::string& s) { // letters, digits, . _ - only
	for (char c : s)
		if (!isalnum((unsigned char)c) && c != '.' && c != '_' && c != '-') return false;
	return !s.empty() && s[0] != '.';
}
const std::string ARCHIVE = "https://raw.githubusercontent.com/Shoot-and-Destroy/maps/";
bool fromArchive(const std::string& s, const std::string& path) {
	if (s.rfind(ARCHIVE, 0) != 0 || path.rfind("palyak/", 0) != 0 || s.find("..") != std::string::npos) return false;
	for (char c : s.substr(ARCHIVE.size()))
		if (c != '/' && !plain(std::string("a") + c)) return false;
	return true;
}
bool allowed(const std::string& p) { // only our own files and the maps, never the settings or anything outside
	return p == SELF || p == "OLVASSEL-botok.txt" || (p.rfind("palyak/", 0) == 0 && plain(p.substr(7)));
}
struct Notice { // shown only when there is something to download
	HWND w = nullptr;
	void show() {
		if (w) return;
		int x = GetSystemMetrics(SM_CXSCREEN) / 2 - 180, y = GetSystemMetrics(SM_CYSCREEN) / 2 - 40;
		w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"Ace of Spades: friss\u00edt\u00e9s let\u00f6lt\u00e9se...",
		                    WS_POPUP | WS_BORDER | WS_VISIBLE | SS_CENTER | SS_CENTERIMAGE, x, y, 360, 80, nullptr, nullptr, nullptr, nullptr);
		if (w) UpdateWindow(w);
	}
	~Notice() { if (w) DestroyWindow(w); }
};
} // namespace

bool updateFiles(const std::string& source, bool filesOnly) {
	for (int i = 0; i < 20 && GetFileAttributesA(OLD) != INVALID_FILE_ATTRIBUTES && !DeleteFileA(OLD); i++) Sleep(50);
	std::string list, line;
	if (!fetch(source + "lista.txt", list, 1 << 20, 3000)) return false; // offline: play with what we have
	Notice notice;
	bool restart = false;
	std::istringstream in(list);
	while (std::getline(in, line)) {
		std::istringstream f(line);
		std::string sum, name, path, data;
		if (!(f >> sum >> name >> path) || sum.size() != 64 || !(plain(name) || fromArchive(name, path)) || !allowed(path) || (filesOnly && path == SELF) || sha256(slurp(path)) == sum) continue;
		notice.show();
		// A wrong sum means a damaged or half published file; the next start tries again.
		if (!fetch(plain(name) ? source + name : name, data, 64 << 20, 10000) || sha256(data) != sum) continue;
		std::string tmp = path + ".uj";
		if (path.rfind("palyak/", 0) == 0) CreateDirectoryA("palyak", nullptr);
		{
			std::ofstream o(tmp, std::ios::binary);
			o.write(data.data(), (std::streamsize)data.size());
			o.close();
			if (!o) {
				DeleteFileA(tmp.c_str());
				continue;
			}
		}
		if (path == SELF) { // a running program can be renamed, but not overwritten
			if (MoveFileExA(SELF, OLD, MOVEFILE_REPLACE_EXISTING) && !(restart = MoveFileExA(tmp.c_str(), SELF, 0))) MoveFileExA(OLD, SELF, 0);
		} else MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
		DeleteFileA(tmp.c_str());
	}
	if (!restart) return false;
	std::wstring cmd = std::wstring(GetCommandLineW()) + L" --frissitve=1";
	STARTUPINFOW si{};
	si.cb = sizeof si;
	PROCESS_INFORMATION pi{};
	if (!CreateProcessW(L"JatekBotokkal.exe", &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
		if (MoveFileExA(SELF, "JatekBotokkal.exe.uj", MOVEFILE_REPLACE_EXISTING)) MoveFileExA(OLD, SELF, 0);
		return false;
	}
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return true;
}
#endif
