# Ace of Spades botokkal

Offline botszerver a klasszikus Ace of Spades 0.75-höz. Az eredeti, 2012-es kliens
(`client.exe`) csatlakozik hozzá, a csapatokat pedig botok töltik fel. ZeroSpadesszel és OpenSpadesszel is megy.

## Indítás (Windows)

1. Csomagold ki az egész zipet egy mappába.
2. Indítsd el a `JatekBotokkal.exe` fájlt. Ez elindítja a szervert és a játékot is.
3. Írd be a neved, Enter, majd válassz csapatot és fegyvert az 1-2-3 gombokkal.
   A fekete ablakot hagyd nyitva; a játékkal együtt bezárul. Kilépés: Esc, majd Y.

Felbontás, teljes képernyő (`windowed = 0`), egérérzékenység: `config.ini`. Gombok: `controls.ini`.

Meglévő telepítéshez elég a `JatekBotokkal.exe`-t és a `botok.ini`-t a `client.exe` mellé másolni.
Maga a játék nincs ebben a tárolóban; az eredeti 0.75-öst a buildandshoot.com listázza.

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
a `client_test` egy futó szerverhez csatlakozva ellenőrzi a játékmenetet
(`KLASSZIKUS=1` környezeti változóval az eredeti kliens viselkedését utánozza).

## Licenc

GPLv3. A mozgásfizika a ZeroSpades/OpenSpades kódján alapul. A `third_party/enet` MIT licencű.
