# Ace of Spades botokkal

Offline botszerver a klasszikus Ace of Spades 0.75-höz. Az eredeti, 2012-es kliens
(`client.exe`) csatlakozik hozzá, a csapatokat pedig botok töltik fel. ZeroSpadesszel és OpenSpadesszel is megy.

## Indítás (Windows)

1. Csomagold ki az egész zipet egy mappába.
2. Indítsd el a `JatekBotokkal.exe` fájlt: megnyílik a szerverlista.
3. Kattints egy szerverre. Elindul a játék; írd be a neved, Enter, majd válassz csapatot és fegyvert az 1-2-3 gombokkal.
4. Kilépés: Esc, majd Y. Ilyenkor a szerverlista jön vissza.

A lista tetején szűrhetsz módra, és állíthatod a botok erejét meg a csapatlétszámot.

Teljes képernyő: a szerverlista tetején kapcsolható. Felbontás, egérérzékenység: `config.ini`. Gombok: `controls.ini`.

Meglévő telepítéshez elég a `JatekBotokkal.exe`-t és a `botok.ini`-t a `client.exe` mellé másolni.
Maga a játék nincs ebben a tárolóban; az eredeti 0.75-öst a buildandshoot.com listázza.

## Frissítés

Induláskor a program összeveti magát a tároló `frissites/lista.txt` fájljával, és csak a megváltozott fájlokat tölti le
(ellenőrző összeggel), majd újraindul. A `botok.ini` és a `config.ini` megmarad. Internet nélkül is elindul.
Kikapcsolás: `frissites = nem` a `botok.ini`-ben. Új változat kiadása: `VERSION` növelése, fordítás,
`./kiadas.sh <JatekBotokkal.exe>`, commit, push.

## Játékmódok

**Aréna**: mindkét csapat zárt kapu mögött kezd. A visszaszámlálás után a kapuk egyszerre nyílnak, a kör végéig
nincs újraéledés, és az a csapat kap pontot, amelyiknek marad élő játékosa. Egy kör legfeljebb 3 perc (ha már elestél,
legfeljebb 45 másodperc van hátra). Építeni és ásni nem lehet. A fegyvercsere a következő körben lép életbe.

**CTF**: a szokásos aktatáska-lopás, régi pályákon vagy mindig újonnan generált tájon.

## Pályák

A lista a `palyak` mappából készül: minden `.vxl` egy szerver, a mellé tett azonos nevű `.txt` a pálya
pyspades-féle leírása. Ha abban `'arena': True` és a két csapat kezdőhelye szerepel, a pálya aréna lesz, különben CTF.
Az `.ngmap` (tömörített pályaformátum) is jó. Bármikor tehetsz be újakat. A pályák a saját készítőik munkái, ezért ebben a tárolóban nincsenek benne.

Az **aloha.pk arena (top10)** szerver a régi aloha.pk szerver 2012-ben leírt 13 pályáját forgatja. A hiányzó tízet a frissítő
tölti le közvetlenül a [pályaarchívumból](https://github.com/Shoot-and-Destroy/maps) (`archivum.txt`). Készítőik: AVuKY (avstorage, avseafort,
avsmallfortress), Dany0 (indiaarena), Kaprekar (facingworldsarena), Serious_Sim (generator2), MoJo és miniholk (prisonbreak),
LinktersHD és AVuKY (Nuketown), Serious_Sim, BuffetOfLies, Dany0 és komerad123 (rigReloaded), EssigGurkenFred (abandoned stronghold).

## Beállítások

A `botok.ini` fájlban: nehézség, csapatlétszám, pontlimit, táj, saját `.vxl` pálya, helyi hálózat.
Játék közben a chatbe (T) írva:

| Parancs | Hatás |
|---|---|
| `/szint 1-4` | könnyű, normál, nehéz, brutális |
| `/botok 1-16` | játékosok száma csapatonként |
| `/palya` | következő pálya |
| `/palya név` | a megadott nevű pálya, ugyanabból a módból |
| `/kill` | újraéledés |

## Fordítás

Linuxon: `cmake -B build && cmake --build build`
Windowsra, Linuxról (`mingw-w64`, `libz-mingw-w64-dev`): add hozzá a
`-DCMAKE_TOOLCHAIN_FILE=cmake-mingw.cmake` kapcsolót.

Teszt: `JatekBotokkal --szimulacio=900` gyorsított, csak botos meccset játszik le;
(`--palya=palyak\valami.vxl` egy adott pályán);
a `client_test` egy futó szerverhez csatlakozva ellenőrzi a játékmenetet
(`KLASSZIKUS=1` környezeti változóval az eredeti kliens viselkedését utánozza, `ARENA=1`: aréna szabályai `--pontlimit=2` mellett).

## Licenc

GPLv3. A mozgásfizika a ZeroSpades/OpenSpades kódján alapul. A `third_party/enet` és a `third_party/ngmap` MIT, a `third_party/zstd` BSD licencű.
