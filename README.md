# Ace of Spades botokkal

Offline botszerver a klasszikus Ace of Spades 0.75-höz. A ZeroSpades (vagy OpenSpades) kliens
hozzá csatlakozik, a csapatokat pedig botok töltik fel.

## Indítás (Windows)

1. Csomagold ki az egész zipet egy mappába.
2. Indítsd el a `JatekBotokkal.exe` fájlt. Ez elindítja a szervert és a játékot is.
3. Válassz csapatot és fegyvert. A fekete ablakot hagyd nyitva; a játékkal együtt bezárul.

Név, felbontás és egyéb játékbeállítások: indítsd a sima `ZeroSpades.exe`-t.

## Beállítások

A `botok.ini` fájlban: nehézség, csapatlétszám, pontlimit, táj, saját `.vxl` pálya, helyi hálózat.
Játék közben a chatbe (T) írva:

| Parancs | Hatás |
|---|---|
| `/szint 1-4` | könnyű, normál, nehéz, brutális |
| `/botok 1-12` | játékosok száma csapatonként |
| `/palya` | új pálya |
| `/kill` | újraéledés |

## Fordítás

Linuxon: `cmake -B build && cmake --build build`
Windowsra, Linuxról (`mingw-w64`, `libz-mingw-w64-dev`): add hozzá a
`-DCMAKE_TOOLCHAIN_FILE=cmake-mingw.cmake` kapcsolót.

Teszt: `JatekBotokkal --szimulacio=900` gyorsított, csak botos meccset játszik le;
a `client_test` egy futó szerverhez csatlakozva ellenőrzi a játékmenetet.

## Licenc

GPLv3. A mozgásfizika a ZeroSpades/OpenSpades kódján alapul. A `third_party/enet` MIT licencű.
