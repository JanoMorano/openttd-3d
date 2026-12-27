# Katalog všech základních objektů OpenTTD-3D

**6.11., 46 autorských položek — všechny domy 0–45:** nákupní centrum (house40–43) hotové jako jeden 2×2 objekt, WebGL 40–43 ověřené. Řetězec Dalšímodel 39→40→…→43→44. [Předání, dodatek 3](../../docs/development/houses-30-45-2026-11-04.md).

**4.11., 42 autorských položek:** stadion 2 (house32–35) hotový jako jeden 2×2 objekt, WebGL house-32 ověřený. Dříve: house30/31 aktivované, nové house36–39 a 44–45.
Začít http://127.0.0.1:4173/house-30-study.html, pak Dalšímodel (→36→…→45).
WebGL ověřené všechny nové 30–39 a 44–45. Stadion2 32–35 a
mall40–43 jsou od 6.11. hotové (viz výše). [Předání](../../docs/development/houses-30-45-2026-11-04.md).

**4.11., pokračování: house10–29 připravené k posouzení**, celkem30autorských
položek v hlavním katalogu. Začít http://127.0.0.1:4173/house-10-study.html,
pak Dalšímodel. Stadion20–23je jediný celý2×2objekt. Skutečné sourceUV,
nativní stavy a obecný editor8dílů/16panelů. [Nejnovější předání](../../docs/development/catalog-continuation-2026-11-04.md).
House30/31jsou zatímneaktivní rozpracované listy, nikoli hotové modely.

**4.11.: Domy3–10 jsou nové autorské modely** (`house-2` až `house-9`),
s původními texturami/UV,4nativními a5návrhovými fázemi a4pohledy.
Jsou přímo v hlavním katalogu místo starých. Začít
http://127.0.0.1:4173/house-2-study.html a pokračovat „Další model“.
Hotel7/8 je jedna společná dvoudlaždicová budova. [Předání a ověření](../../docs/development/houses-3-10-2026-11-04.md).

**Skládání je dostupné pro všechny položky:** v katalogu otevřít „Skládat8dílů
a dělené fasády“.4kostkydole+4nahoře, navíc16fasádníchpanelů; rotace a zrcadlení
se skutečnou geometrií/UV. Pojmenované varianty se ukládají do projektu
včetně historie a použijí vmainpo refreshi. Obecné trojúhelníkové řezy mohou
zůstat otevřené; chybějící modely a proxy jsou označené.
[Použití a hranice](../../docs/development/all-model-assembly-2026-11-04.md).

**3.11.: House0 — oprava velkých barevných pásů sloupů.** Konstrukční textura
se opakuje ve stejné hustotě40texelů/unit místo natažení malého výřezu přes
celou výšku. Obnovit editor/katalog/studii; uložené páry zachované. House1 a
ostatní modely beze změny. [Důkazy](../../docs/development/house-0-frame-uv-2026-11-03.md).

**3.11.: Celé boční fasády až nahoru** — v editoru zvolit **Celé boční fasády**.
Párují se celé hrany1–2/2–3/3–4/4–1: textura, okna a římsy podle cílové výšky,
červené svislé obrysy. Tvar/střecha cíle zachované; staré čtvrtiny dále dostupné.
[Použití a ověření](../../docs/development/full-facades-2026-11-03.md).

**3.11.: Editor segmentů1–4 pro první dva domy** —
http://127.0.0.1:4173/segment-editor.html?id=house-0 (nebo`house-1`).
Vyber dva směrované páry (výchozí1→4 a2→3), každý s vlastním zdrojovým
domem. Přenáší se celý tvar i UV od podkladu po střechu; druhý pár lze vypnout.
Porovnej0°/180° a ulož přiřazení pro konkrétní
stav do prohlížeče. V opačném pohledu je4vpředu místo2. Uložená volba se
použije i v hlavním katalogu po refreshi. SloženéPNG je pod náhledy.
[Dva páry a ověření](../../docs/development/segment-pairs-2026-11-03.md).

**Dopracované modely jsou rovnou na hlavní stránce místo starých.** Nyní
house-0 až house-29, s texturami/UV, čtyřmi pohledy a výchozí dokončenou stavbou.
Každý další export označený authored se načte stejně podle svého manifestu.
Stačí obnovit http://127.0.0.1:4173/. [Popis a ověření](../../docs/development/catalog-authored-default-2026-11-01.md).
Nový house-1 atlas je nyní ověřený také ve skutečném WebGL hlavního přehledu.

House-1 má nyní větší skutečné materiálové výřezy a jednotnou hustotu UV,
aby sloupy/fasády nestály jen na natažených2×2pixelech. Obnovit stránku a nechat
zapnuté Zobrazit UV texturu. [Nové textury a přesné ověření](../../docs/development/house-1-textures-2026-11-01.md):
data/HTTP/CPUrenderPASS. Tehdy chybělo spojení pro WebGL; následné ověření
nového atlasu v hlavním přehledu je popsané výše.

Ruční tvorba byla výslovně obnovena: další individuální návrh je **house-1 /
OFFICE BLOCK 1**, na http://127.0.0.1:4173/house-1-study.html a přes Návrh u řádku.
House-0 má také odkaz Další model. Oba autorské návrhy se znovu vygenerují při
stejném dávkovém příkazu níže; ostatní tvary zůstávají automatické materiálové
studie. Čtyři nativní stavy jsou oddělené od pěti prezentačních fází. Vzhled
house-1 čeká na hodnocení. Podrobnosti: docs/development/house-1-manual-2026-11-01.md.

**Dávkové návrhy všech položek:**

```sh
node web/object-catalog/compile-proposals.mjs
```

Spouštět z kořene projektu. Každý běh vytvoří novou dávku a po dokončení přepne
web na ni; pokud server běží, stačí obnovit http://127.0.0.1:4173/. Každá položka
má odkaz Návrh. Hotovo1176položek:2individuální,885automatickýchUV,256proxy,
28bezmodelu,4prázdné,1čekánaUV. Automatika zachovává původní3D tvary a neřeší
jejich shodu s GFX; jde o materiálové návrhy k dopracování. Přesné použití,
volitelné cesty, stavy a důkazy: `docs/development/catalog-proposals-2026-11-01.md`.
Node/offline, žádný game build. Starší jednotlivé exporty níže zůstávají zachované.

Aktuální house-0 návrh: **zjednodušený modulový 3D styl podle uživatelovy
reference**, data `house-0-uv-3`, stejné house-0-study.html. Původní příkaz serveru
níže nyní automaticky otevírá tuto trojku. Čtyři native stavy a pět návrhových,
UV textura/bílá geometrie a4pohledy ověřené v prohlížeči. Hotový model3144tri;
vzhled čeká na uživatelovo posouzení. Detailní zdroje/testy/opakování:
`docs/development/house-0-style-2026-11-01.md`. Předchozíuv-1/2 zachované.

Aktuální pořadí z 1. 11.: nejprve hromadný export, potom uživatel vybírá ID objektu
a zadává úpravy. Export je připravený; žádný model tímto krokem nebyl dopracován
nebo vizuálně schválen. Žádný build/package herní aplikace, commit/push/úklid.

Kanonická data: `models/v2/OBJECT-CATALOG-20261101/all-export-10`.
1176 řádků: 888 s geometrií, 4 bez vlastního prostorového dílu, 256 se současným
diagnostickým vehicle proxy a 28 bez implementovaného 3D modelu (12 efektů,
15 zvláštních/disaster částí a akvadukt). 1225 mesh souborů, 35520 PNG nativní cache
ve čtyřech podnebích. Tři prázdné/rezervované source stavy nemají vlastní sprite.
Žádný nerozlišený chybějící export, neznámé přiřazení originálu ani nedostupný odkaz.

| Kategorie | Řádků | Rozsah |
| --- | ---: | --- |
| Města | 110 | Nativní house ID včetně dílů; u vícedlaždicových objektů se ukazuje celek |
| Továrny | 212 | 37 celých typů/všechny zkopírované layouty a 175 tile gfx |
| Pozemní komunikace | 383 | Silnice, tramvaje, koleje, mosty, tunely, stanice, depa, vodní zařízení, návěstidla a přejezdy |
| Vlaky | 116 | Nativní engine ID |
| Auta | 88 | Nativní engine ID |
| Lodě | 11 | Nativní engine ID |
| Letadla | 41 | Nativní engine ID, u vrtulníků i zdrojové rotorové frames |
| Stromy | 41 | Všechny základní tree typy; 3D dospělý strom/LOD 0 |
| Objekty na mapě | 174 | Objekty/HQ, celá letiště i díly, terén/voda/svahy, krajina a neimplementované efekty/disasters/akvadukt |

Spuštění z kořene projektu, Node bez npm závislostí:

```sh
node web/object-catalog/server.mjs models/v2/OBJECT-CATALOG-20261101/all-export-10
```

Otevřít http://127.0.0.1:4173. Existující server není nutné spouštět znovu.
Funguje offline: internet ani npm install nejsou potřeba, pouze Node.js a místní
export. Terminál ponechat běžet, ukončení Ctrl+C.
Vybrat kategorii, hledat název/ID (např. `house-0`, `airport-7`, `signal-0-0`),
případně přepnout variantu. Čtyři pohledy i originály lze zvětšit. Hledání a filtr
se vztahují na vybranou kategorii; stránka obsahuje nejvýše osm řádků.
Server zpřístupní pouze UI složku a vybraný export, poslouchá jen na loopback.
Žádná cloud publikace. Cesta mimo vybraný export je odmítnutá i po realpath.

V [přehledu objektů](http://127.0.0.1:4173/index.html) zaškrtni **Schválen hotový vzhled**
a klikni na **Uložit**. Hodnocení domu se týká hotového vzhledu. Uložení
uzamkne data objektu i úpravy jeho variant. Odškrtnutí a uložení ho vrátí ke kontrole.
Server ukládá značky `<id>.approved` do adresáře `catalog-approvals/` vedle
vstupního exportu a složky `assembly-reviews/`. Schválení přežije obnovení
stránky, restart serveru i výměnu dávky v témže katalogu.

Pod **Původ a rozsah → Postup a historie schválení** je evidence konkrétního
objektu. Obsahuje odkazy na zdrojové sprity, dostupný postup, předpoklady,
ověření modelu a SHA-256 souborů výsledku. Po schválení katalog přidá záznam
do `catalog-history/<id>/` vedle `catalog-approvals/`. Zaznamená přesný export,
vybranou variantu a aktivní skládanky uložené na serveru. Starší schválení mají zpětně pořízený
záznam podle dostupné uzamčené dávky. Pro vznik a přenos katalogu zachovej
vedle exportu složky `catalog-history/`, `catalog-approvals/` a `assembly-reviews/`.

Před novým návrhem projdi postup nejbližšího schváleného objektu. V novém
záznamu uveď nativní vrstvy a jejich polohu, důvod tvaru a orientace,
způsob přiřazení UV a výklad zakrytých ploch. Ověř čelní soulad s předlohou,
čtyři úhly, dosednutí a původ atlasu. Zaznamenej připomínku uživatele a změnu,
která ji vyřešila. Při dalším dokončeném návrhu zachovej předchozí záznam.

Před ruční úpravou nebo výměnou aktivní dávky ověř seznam
[schválených objektů](http://127.0.0.1:4173/catalog-approvals.json).
Cílený export schválený objekt odmítne. Hromadný přepis katalogu se
zastaví, pokud obsahuje schválené objekty. Skládanky schváleného objektu
lze prohlížet. Pro jejich uložení objekt nejprve odemkni v přehledu.

U domu jsou v přehledu čtyři tlačítka **Začátek**, **První konstrukce**,
**Rozestavěno** a **Hotovo**. Výchozí je hotový stav. Menu **Herní stav**
ukazuje původní pořadí OpenGFX, včetně opakovaných stavů. Doplněné mezikroky
jsou v náhledu popsané a používají geometrii a UV dokončeného modelu.

Návrh stavebních fází0–4 prvního objektu house-0 je na
http://127.0.0.1:4173/house-0-study.html a odkazovaný z jeho řádku.
Je to samostatná studie k posouzení; původní herní model zůstává v katalogu.
Pět kroků nemění čtyři nativní stavy. Skutečné pixely1423, interpretované zadní
fasády a mezifáze jsou popsané v `docs/development/house-0-construction-study-2026-11-01.md`.

## Reprodukce hromadného exportu

Pro aktuální samostatný **UV/voxel export house-0** viz
`docs/development/house-0-style-2026-11-01.md` a skript
`web/object-catalog/compile-house-0.mjs`. Připravená data jsou v sourozenci
`house-0-uv-3` vedle kanonického exportu (historická samostatná studie); aktuální
batch vystaví vlastní kopii podadresáře house-0 na
`/study-data/`. Jiný výstup lze zadat jako třetí argument serveru. Studie má
původní4stavy i návrhových5fází, skutečný8× atlas, UV a OBJ/MTL export. Datové
testy PASS, nový WebGL náhled nyní ověřený v prohlížeči, vzhled čeká na uživatele.
Původní modely hry se nemění. Následující příkazy se týkají hromadného exportu.

Skrytý read-only případ `[.object-catalog]` v již sestaveném `openttd_test` používá
native loader v null video režimu a produkční presentery. Pouze pokud se změní
C++ exportér, sestavuje se samostatný target `openttd_test`; game target/balík se
nesestavuje. Výstup musí být nový adresář. Nativní raw export používá skutečný
GetMaxSpriteID, nemá pevný ořez na 6000 ID.

```sh
TMPDIR="$PWD/models/v2/OBJECT-CATALOG-20261101/tmp" \
WORLD3D_INSPECTION_SAVE="$PWD/build/W10-010/inspection.sav" \
WORLD3D_INSPECTION_BINARY_DIR="$PWD/build/v2/W44-010/finish-no-trees-20261031/OpenTTD-3D-NoTrees-r13.app/Contents/Resources" \
WORLD3D_CATALOG_OUTPUT="$PWD/models/v2/OBJECT-CATALOG-20261101/all-export-N" \
build/w03-gate-on-release/openttd_test '[.object-catalog]'

node web/object-catalog/prepare-all.mjs \
  models/v2/OBJECT-CATALOG-20261101/all-export-N \
  build/v2/W44-010/finish-no-trees-20261031/OpenTTD-3D-NoTrees-r13.app/Contents/Resources

node web/object-catalog/audit.mjs models/v2/OBJECT-CATALOG-20261101/all-export-N
```

Nahradit N novým číslem; nepřepisovat staré důkazy. Native export10 prošel
183982 assertions/1 case, včetně nezměněné mapy/RNG. Příprava ověřuje skutečné
GRF soubory proti `tools/world3d/opengfx-8.0.lock.json`. Audit kontroluje native ID,
veškeré odkazy, PNG alpha/rozměry, indexy, finite streamy a instance. Nepřijme
prázdnou geometrii kromě čtyř výslovně doložených stavů. Důkazy jsou v nadřazené
scratch složce: `all-export-10.log`, `prepare-all-10.log`, `audit-10.log`,
`browser-qa-10.json`, `http-qa-10.json`, `catalog-house0-full.jpg`.

## Hranice zobrazení

Základem je OpenGFX 8.0, nikoli OpenGFX2 Classic 0.8.1. Řádky katalogu používají
skutečné OpenGFX zdrojové pixely. Úplný raw archiv nativní cache obsahuje navíc
také nepřiřazené technické/GUI sprites z OPENTTD.GRF; jejich origin je zachovaný.
Statické PNG neanimují paletu. Originální části mohou mít oddělené stěny, sklo,
remapy nebo animační frames: jsou zobrazené jako zdrojové díly, ne jako složený
Classic screenshot. Statická budova nemá čtyři původní kamerové úhly.

3D náhledy vycházejí z reálných produkčních meshů/instancí ve známém stavu.
Celé továrny/letiště skládají tyto díly podle nativního layoutu. Jde o geometrii
a barvy; web zatím nepoužívá runtime indexed texturové bindingy. Vlastní světlo,
ortografická kamera po 90°, společný WebGL2 kontext, linear→sRGB. Nejde o OGRE
screenshot, kompletní scene capture ani důkaz FPS/hratelnosti či vizuální přijetí.
Výchozí stav může být hotová stavba, frame 0, dospělý strom nebo rovný terén;
nejde o kartézský součin všech nákladů, počasí, animací a herních stavů.

Rozsah je základní sada a nativní typy projektu. NewGRF a samostatný GUI katalog
nejsou zahrnuté. `prepare-house.mjs`/`app.js` zůstávají historickými podklady
prvního samostatného náhledu; aktuální web načítá `catalog.js`/`renderer.js`.
Hodnocení a zadání úprav se dávají v chatu podle ID; web si schválení nevymýšlí.
