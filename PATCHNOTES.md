<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Přehled změn</strong><br>
  <strong>Čeština</strong> · <a href="PATCHNOTES.en.md">English</a>
</p>

<p align="center">
  <a href="README.md">Zpět na README</a> ·
  <a href="INSTALLATION.md">Instalační návod</a>
</p>

**25. října – 14. prosince 2026 · Klient do verze GRAFIKA 4.12 · Server .NET**

Klient pro Windows přešel výhradně na **64 bitů**. Volitelný grafický režim přináší dynamické stíny, odrazy na vodě a pohyb vegetace. Běžné teleporty už neopakují úvodní scénu. Na dvou testovaných trasách se samotné načtení cílové mapy zkrátilo z 625–1 125 ms na 93–110 ms.

[GRAFIKA 4.12](#grafika-412) · [GRAFIKA 4.8.2](#grafika-482) · [Pro hráče](#pro-hrace) · [Přidáno](#novinky) · [Opraveno](#opravy) · [Výkon](#mereni) · [Odebráno](#odebrane-funkce) · [Server a nástroje](#provoz) · [Omezení](#limity) · [Historie](#zmeny)

<a name="grafika-412"></a>

## GRAFIKA 4.12 · Postavy, výstroj a stíny

V moderním režimu DirectX 12 dopadá na blízké postavy venku jemné světlo od oblohy. Reaguje na natočení povrchu při animaci a se vzdáleností plynule slábne. Připojené části výstroje získaly široký odlesk. Zbroj, která je součástí modelu těla, používá stejné osvětlení jako postava.

Blízké stíny lépe zachovávají úzké detaily. V záhybech oděvu se zmírnilo ztmavení způsobené okolním zastíněním (SSAO). Rozlišení stínových map i počet vzorků zůstaly stejné.

### 4.11.1 · Oprava pádu při změně rozlišení

Klient dokončí snímek před změnou rozlišení a nové rozměry kamery a rozhraní použije až po úspěšném přepnutí. Zachová směr pohledu i přiblížení. Opravili jsme také chybu v DirectX 12, při které mohla prázdná pozice pro texturu stále odkazovat na dříve použitou texturu.

Ve hře prošla čtyři přepnutí mezi 3440 × 1440 a 1920 × 1080 s FXAA a SMAA. Ve verzi 4.12 zvládl samostatný test dalších 24 přepnutí na GPU a 24 na WARP bez validačních chyb. Při ztrátě grafického zařízení je stále nutný restart klienta.

### 4.11 · Vyhlazování a přechody detailů

V záložce **Grafika** můžeš vyhlazování vypnout nebo zvolit **FXAA** či **SMAA 1x**. Nízký profil ho nechává vypnuté, ostatní předvolby používají FXAA. Jména a rozhraní se vykreslují až po vyhlazení světa. Při pohybu kamery kolem hranice mezi dvěma úrovněmi detailů se modely méně často přepínají tam a zpět.

Na profilu Ultra s limitem 144 FPS jsme pro každou metodu a rozlišení měřili tři minutové průchody po stejné trase kamery. Tabulka uvádí medián časů GPU na 99. percentilu (P99). Nižší hodnota je lepší.

| Rozlišení | FXAA | SMAA 1x |
|---|---:|---:|
| 3440 × 1440 | 4,058 ms | 4,245 ms |
| 1920 × 1080 | 2,767 ms | 2,584 ms |

Při 3440 × 1440 přidalo SMAA na testovaném počítači 0,187 ms. Ve Full HD se výsledky mezi průchody překrývaly a dvě ze tří dvojic vyšly lépe pro FXAA. Z nižšího mediánu SMAA proto nelze vyvodit stálou výhodu.

### 4.10 · Stíny při otáčení kamery

Blízký stín stromu nebo jiného načteného statického objektu může zůstat na zemi i po otočení kamery mimo objekt. Opravili jsme také posun okrajů stínů a sjednotili stínování postav a připojených částí výstroje.

### 4.9 · Terén a voda

Terén se na slunci méně leskne. U opakujících se detailů povrchu se upravilo filtrování textur. Tam, kde ve vodě chybí odraz scény, se barva u obzoru řídí mlhou dané mapy.

### Bezpečnost klienta a dokumentace

- Z balíčku pro Windows jsme odstranili knihovnu DLL vydávající se za soubor `MON113.TAC`. Kontrola před nasazením ověřuje spustitelné soubory, importovaná data a všech 18 původních animací MON113 v archivu Gameforge.
- Klient už nespouští příkazy z `Event.loc`, nestahuje vzdálené obrázky plášťů a nepoužívá globální zachytávání kláves. Omezili jsme cíle webových odkazů a odstranili nepoužívané součásti pro identifikaci hardwaru a odesílání pošty.
- [Přehled projektu](README.md), [instalační návod](INSTALLATION.md) a poznámky k vydání jsou dostupné česky i anglicky. README upřesňuje komunitní cíl projektu.

<a name="grafika-482"></a>

## GRAFIKA 4.8.2 · Nastavení grafiky a rozhraní

Od verze 4.8 najdeš vedle záložek **Hra** a **Systém** také **Grafiku**. Verze 4.8.2 přidává **Rozhraní**. Kvůli běžným změnám už nemusíš ručně upravovat `config.ini`.

### Grafika

- **Zařízení a DirectX.** Vyber GPU nebo softwarové vykreslování na procesoru přes Microsoft WARP a DirectX 11 nebo 12. WARP je pomalejší a hodí se hlavně k diagnostice. Aktivní zařízení vidíš dole v okně.
- **Režim a kvalita.** Na DirectX 12 můžeš za běhu přepínat klasickou a moderní grafiku. DirectX 11 používá klasický režim. K dispozici jsou profily Nízký, Střední, Vysoký, Ultra a Vlastní. Přepnutí předvolby zachová vlastní hodnoty, expozici i limit FPS.
- **Efekty.** Samostatně nastavíš kvalitu a dosah dynamických stínů CSM, stínování SSAO, vodu, vítr v listí, FXAA, záři a expozici. Jednoduchý stín pod postavami má vlastní přepínač vedle FXAA.
- **Plynulost.** Vedle limitu FPS je nově VSync. Limit platí i v nabídkách. Vybrat můžeš některou z hodnot od 30 do 360 FPS nebo hraní bez limitu.

### Rozhraní

- **Jména příšer.** Seskupování stejných jmen můžeš vypnout nebo upravit jeho sílu a vzdálenost, od které se popisky slučují. Změny se projeví hned.
- **Písmo.** Náhled s českými znaky ukáže vybraný typ, velikost od 90 do 120 % a vyhlazování. Tlačítko **Výchozí písmo** vrátí do náhledu původní hodnoty. Volbu potvrď přes **Uložit písmo**.
- **Obnova rozložení.** **Obnovit chat** vrátí výchozí okna, karty a filtry chatu. **Obnovit panely** vrátí na původní místa lišty, ukazatele, minimapu, úkoly a inventáře. Každá akce má vlastní potvrzení a druhé rozložení zachová.

**Po restartu klienta** se projeví změny zařízení, verze DirectX, VSync a uloženého písma.

### Opravy a ověření

- Při změně profilu nebo režimu klient znovu využije vytvořené mapy stínů a textury odrazů. V testu se po této úpravě podařilo dvakrát zopakovat přechod z Vlastního na Nízký profil bez dřívější chyby DirectX 12.
- Opraveno ukončení klienta během načítání, vyhlazování textu a zalamování tlačítka pro přihlášení při větším písmu. Opakované načtení rozložení už nevytváří další kopie odpojených oken chatu.
- Na kopii konfigurace jsme ověřili uložení a načtení voleb po restartu, zrušení i potvrzení obou resetů a obnovu výchozího chatu ze tří samostatných oken.

### Měření ve hře

Na GPU s DirectX 12 při rozlišení 3 440 × 1 440 a limitu 144 FPS dosáhl klient v prvním souvislém úseku v popředí po vstupu do světa průměru **142,9 FPS**. Za 56,25 s vykreslil 8 036 snímků. U 99 % snímků nepřesáhl čas 8,09 ms. Dva snímky trvaly déle než 100 ms (114,4 a 129,1 ms). První snímek při vstupu trval 525,9 ms a do průměru se nezapočítal.

## GRAFIKA 4.7.6 · Plynulejší vykreslování

Klient seskupuje grafické průchody a před opětovným použitím obrazové paměti kontroluje, které příkazy už grafická karta dokončila. V měření verze 4.7.4 čekal procesor až 26krát během jediného snímku. Po úpravě ve verzi 4.7.5 a v kontrolním průchodu 4.7.6 stačilo nejvýše jedno čekání na snímek.

### Porovnání přímo ve hře

Test proběhl ve Windows x64 při rozlišení 3 440 × 1 440 s moderní grafikou a Direct3D 12. Po osmi sekundách zahřátí se osmkrát po 15 sekundách vystřídalo vykreslování bez limitu a s cílem 240 FPS. Tabulka zahrnuje šest celých úseků, kdy hra zůstala 90 sekund v popředí. Každý režim běžel 45 sekund.

| Režim | Snímků | Průměr FPS | P99 času snímku | Nejdelší snímek | Nejdelší čekání CPU na GPU |
|---|---:|---:|---:|---:|---:|
| Bez limitu | 23 600 | 524,4 | 4,13 ms | 12,52 ms | 0,473 ms |
| Cíl 240 FPS | 10 284 | 228,5 | 5,44 ms | 29,37 ms | 0,000 ms |

Během těchto 90 sekund nečekal procesor na GPU ani jednou déle než 16,67 ms. V nejdelším snímku se uplatnila mimo jiné příprava grafických bufferů. Počet objektů v záběru se mezi úseky lišil. Běžné spuštění zachovává dosavadní nastavení FPS.

Měřicí režim nově odděluje čas vykreslování na GPU, čekání procesoru a zobrazení snímku. Výpis uvádí i podíl snímků, kdy byla hra v popředí. [Návod k měření](Client/BUILD-CMAKE.md) popisuje volitelné porovnání tempa snímků.

<a name="pro-hrace"></a>

## Co se mění pro hráče

- **Spouštění hry.** Spouštěč pro Windows vyhledá `Game/x64/TClient.exe` a ověří, že jde o 64bitového klienta. Data a nastavení zůstávají ve složce `Game`.
- **Volba grafiky.** Klasické vykreslování zůstává dostupné. Moderní efekty jsou volitelné a vyžadují Windows x64 a Direct3D 12. Přihlašovací obrazovka, text a herní rozhraní zůstávají mimo obrazové efekty světa.
- **Postup hrou.** Nová postava začíná na 1. úrovni jako neutrální. Horní hranice je 140 úrovní pro hráče a 20 pro společníky.
- **Přihlašování.** U účtů se zapnutým dvoufázovým ověřením lze zadat šestimístný kód z e-mailu. Při platném návratu ze hry na výběr postavy není nutné znovu opisovat kód.

<a name="novinky"></a>

## Přidáno

### Grafika a prostředí

- Dvě kaskády dynamických slunečních stínů (CSM) s plynulým přechodem mezi blízkou a vzdálenou oblastí. Postavy a vegetace se účastní vykreslování stínů.
- Kontaktní stíny pod postavami a jemné ztmavení míst, kde se povrchy stýkají (SSAO).
- Výpočet osvětlení v lineárním barevném prostoru, záře jasných ploch (bloom), vyhlazování hran FXAA a převod vysokého rozsahu jasů do SDR. Monitor zůstává v režimu SDR.
- Odrazy a lom světla na vodě podle viditelné části scény. U okrajů obrazovky se odraz postupně vytrácí.
- Pohyb vybraných druhů vegetace ve větru, včetně jejich stínů. Venkovní mlha se mění se vzdáleností.

### Úkoly, svět a české rozhraní

- Doplněné mapy, objekty, herní tabulky, navigační data, české texty a slovníky pro další překlady.
- Náhled až devíti odměn u úkolu, doplněné dialogy NPC a regionální doručovací úkoly.
- V oblasti Gor se vrátilo šest událostních misí, **Trojstranný pakt**, úkol spojený s probuzením a úvodní výcvik. Dalších pět misí má funkční rekonstrukci.
- Obnovená registrace výcviku v Gripanu a doplněné počáteční dovednosti podle dostupných podkladů.
- Možnost nastavit uvítací poštu pro nově vytvořené postavy. Ve výchozím stavu je vypnutá a nevztahuje se zpětně na stávající postavy.

### Účet, společná hra a správa

- Volitelné ověření přihlášení e-mailem a možnost zopakovat zadání kódu v klientovi.
- Trvalé uložení bezpečnostního kódu účtu a blokace po opakovaných chybných pokusech. Odemčení platí pouze pro aktuální relaci.
- Pronájem soukromých místností, kontrola pozvánek a uvolnění místnosti při odchodu, vypršení pronájmu nebo restartu.
- Správa vlastních plášťů, registrace cechovních plášťů a výměna balíčků medailí.
- Cestování mezi kanály obsluhovanými mapovým serverem.

<a name="opravy"></a>

## Opraveno

### Vykreslování postav, výbavy a budov

- **Průsvitná kovárna a chybějící stěny.** Objekty scény opět správně zapisují hloubku. Stěny a střecha zakrývají interiér a po vykreslení se obnoví předchozí nastavení.
- **Problikávání povrchů a stínů.** Upraveno vzorkování stínových map a návaznost stínů na povrch. Na stojící postavě se při herní kontrole problikávání přestalo projevovat.
- **Vlasy, obrysy a výbava.** Jednotlivé části modelu používají vlastní správnou sadu transformací kostry. Pevné části výbavy přebírají osvětlení postavy. Úprava odlesků omezuje viditelné trojúhelníky na modelu.
- **Jízda.** Jezdce vykresluje jízdní zvíře v poloze sedla. Samostatný průchod už nemá kreslit tutéž postavu podruhé.
- **Vítr.** Výběr materiálů omezuje pohyb na ověřenou vegetaci. Při kontrole v táboře se listí pohybovalo a zdi i plot zůstaly pevné.
- **Voda a mlha.** Zmírněné pruhy na vzdálené hladině, deformace siluet u vody, tmavé plochy a přehnané obrysy. Vzdálené hřebeny a venkovní mlha se vykreslují odděleně od blízkých objektů.

### Teleporty a pohyb

- Běžné přesuny už nespouštějí dříve přehrané úvodní scény. Příslušné scény zůstaly zachované při opuštění tutoriálu a při platném přechodu mezi národy.
- Zamítnutá změna národa neovlivní další portál. Přesun společníka nebo přivolané bytosti nespotřebuje čekající scénu hráče.
- Po teleportu, změně kanálu nebo průchodu mírovou oblastí se zahodí neplatné hlášení o předchozím pádu.
- Pohybové dovednosti po úspěšném zásahu provedou návrat, teleport nebo nucený přesun podle pravidel cíle a mapy.
- Opraveny časovače přesunu společníků a cíle dvou portálů v oblasti Gor, které vedou na druhé strážní stanoviště a do úkrytu postavy Marka.

### Úkoly, výroba a navigace

- Opraveny odkazy na NPC, u kterých se úkoly přijímají a odevzdávají. V oblasti Gor prošlo kontrolou **244 definic** a oprava se dotkla **80 značek u 40 úkolů**.
- Tři mise v Tebekutu opět zadává i přijímá Houba. U úkolu Diannina přeměna je cílem odevzdání Karl.
- Výroba používá suroviny z inventáře. Úkolové předměty lze získat nezávisle na sortimentu obchodníka. Neznámé číslo úkolu už neumožňuje obejít platbu.
- Opraveny zastaralé volby v dialozích, obsluha vyskakovacích oken a kontrola příslušnosti NPC k mapě a národu.
- Upraveno umístění vybraných NPC a místo, kde se objevuje Marka. U Moraye se změnily bojové parametry pro výcvik, bez plošné změny poškození ve hře.

### Souboje, kořist a postup

- Opraveny požadavky na vlastnictví dovednosti, potřebnou výbavu, munici a aktivní efekty. Dovednost 201 opět kontroluje požadovaný efekt na cíli.
- Opraveno opotřebení výbavy při útoku i obraně, přenos výsledků vysávání života a odraženého poškození mezi servery.
- Opraveno přičítání zásluh za poškození nestvůry a rozlišení barev podle pozorujícího hráče.
- Jednotlivé sebrání předmětu i volba „Sebrat vše“ respektují stejná pravidla přístupu ke kořisti a rozdělení peněz ve skupině.
- Opraveny hranice zkušeností při přihlášení a opětovném připojení. Výpočet zkušeností a ukazatele duší ošetřuje chybějící údaje a číselné přetečení.
- Podle dostupných podkladů byly opraveny úrovně a životy nestvůr, sortiment obchodů, omezení předmětů podle národa a počáteční profily postav.
- 64bitový klient posílá u nákupu a obnovy cechovní dovednosti správný počet identifikátorů.

### Ukládání, pošta a inventář

- Server ukládá změny postav do trvalé fronty v SQL. Doplněna obnova stavu postav, rozpracovaných úkolů a obsazených území.
- Doručování herní pošty a odměn používá trvalé záznamy o zpracování. Při opakování požadavku lze rozpoznat již vydanou odměnu.
- Připravena databázová oprava předmětů, které starší server uložil mimo viditelné pozice kontejneru. Oprava zachovává předměty.
- Platby za pláště, změny vlastnictví a výměny medailí probíhají v jedné transakci.

<a name="mereni"></a>

## Výkon a načítání

- Kolizní data terénu se načítají jedním čtením souboru. V jednom z měřených úseků původní klient provedl **778 832 čtení**. Nový index umožňuje vyhledat buňku přímo v načtených datech.
- Navigace rozbalí až zvolenou trasu. V jedné oblasti tak při vstupu odpadá vytváření více než 310 tisíc jednotlivých tras. Připravená data se mezi vlákny předávají bez opětovného sestavování celé tabulky.
- Čtečka podporuje také osm starších souborů kolizí bez identifikátoru oblasti v záhlaví.
- Direct3D 12 opakovaně využívá paměť pro přenos textur a geometrie. Klient rychleji uvolňuje dokončené přenosy a při kopírování malého výřezu terénu zpracuje pouze potřebnou oblast.
- Klient znovu využívá výpočty společné pro objekty ve stejné kameře. Část textů a obrázků panelu postavy připravuje postupně po jednotlivých snímcích.

### GRAFIKA 4.7.3 · Měření načítání map

Windows x64, Direct3D 12, moderní grafika. Porovnání verzí 4.7.2 a 4.7.3 na stejném počítači. Hráč projel pět portálů. Dvě cílové oblasti se shodují s minulým měřením. Časy mapy jsou od uvolnění předchozí oblasti po dokončení načtení cíle.

| Co se měřilo | 4.7.2 | 4.7.3 |
|---|---:|---:|
| Načtení mapy u cíle X 2 851, Z 5 005 | 625 ms | 110, 94 a 93 ms |
| Načtení mapy u cíle X 1 541, Z 4 360 | 1 109 a 1 125 ms | 109 ms |
| První interval při vstupu do světa | 961,39 ms | 537,22 ms |
| Nejdelší snímek s přestavbou terénu mimo vstupy | 77,27 ms ze 44 snímků | 23,35 ms z 91 snímků |

Na třetí trase trvalo načtení mapy **78 ms**. Celý první interval po teleportu včetně dalších prací klienta trval 128–266 ms. Samotné načtení mapy tvoří jen část tohoto intervalu.

**Původní zásek 524 ms** pocházel z verze 4.7.1. V novém průchodu se po návratu do světa neopakoval. V původním snímku připadlo na přímo měřené kroky terénu 3,64 ms. Starý záznam neměřil zvlášť čekání na načítací vlákno, proto z něj nelze určit přesný podíl jednotlivých příčin.

- **V prvních 115 sekundách záznamu** před souběžným sestavováním klienta proběhlo 31 241 herních snímků mimo vstupy. Průměr byl 335,8 FPS a 99 % snímků trvalo nejvýše 6,75 ms.
- **Za celý test** proběhlo 97 508 snímků ve světě mimo vstupy. Průměr byl 335,3 FPS a 99 % snímků trvalo nejvýše 12,62 ms. Část testu ovlivnilo souběžné sestavení klienta.
- Záznam nehlásil chyby nahrávání textur ani vynechaná vykreslení. Nezaznamenal ani dvojí vykreslení hráče v hlavním barevném průchodu. Klient se ukončil s kódem 0.
- Po testu byla doplněna kompatibilita se staršími soubory kolizí. Samostatná kontrola porovnala všech 145 souborů TMH a 104 souborů PND, celkem 9 551 984 buněk a 4 702 801 tras. Finální sestavení prošlo kontrolou x64 a bylo nasazeno lokálně. Herní měření předcházelo této poslední úpravě.

<a name="odebrane-funkce"></a>

## Odebráno

- Podpora 32bitového klienta pro Windows, projekty Win32 a možnost spustit starý 32bitový program přes aktualizované spouštěče.
- Vykreslování přes Direct3D 9, jeho původní shadery, závislosti klienta na knihovnách D3D9 a D3DX9 a pokus SDL o načtení Direct3D 9 při zjišťování grafického adaptéru.
- Z herní složky zmizely starý spustitelný soubor `4Story.exe`, zastaralý zástupce a lokální 32bitové kopie `GdiPlus.dll` a `dbghelp.dll`.
- Ze staré procedury ukládání postavy byla odstraněna výjimka, která udělovala soukromý dárek podle jména postavy.

<a name="provoz"></a>

## Server, nástroje a provoz

- **Docker.** Lokální sestava zahrnuje služby Login, World, Map, Control a Patch, databázi SQL Server a Mailpit pro testovací poštu. Doplněny opakovaně použitelné certifikáty TLS, postup obnovy a dokumentace nasazování.
- **Správa služeb.** Operátorská konzole Happy v Rustu komunikuje se službou Control. Správa procesů podporuje řízené zastavení, obnovení po restartu a kontrolu oprávnění operátorů.
- **Přihlašování.** Mapový server ověřuje vlastnictví postavy. Interní řídicí spojení ověřují obě strany pomocí TLS. Aktualizována kryptografická závislost databázových projektů.
- **Síť a databáze.** Server odesílá zprávy po dávkách, omezuje fronty pomalých připojení a používá nové indexy pro přihlášení. Vzhled postav načítá hromadně. Změny doprovázejí migrace 023–061.
- **Sestavení a diagnostika.** Opraveno sestavení klienta v lokalizovaném prostředí Windows, načítání prostředků a ukládání adres v 64bitových výpisech pádů. Sestavení kontroluje architekturu i nepřítomnost závislostí na Direct3D 9.
- **Nastavení klienta.** Aktualizovány texty značky, místní připojení, volba vykreslování a rozložení chatu a inventáře. Úpravy zahrnují i širokoúhlé rozlišení 3 440 × 1 440.
- **Kontrola dat.** Přibyly nástroje pro porovnávání klientských souborů, export zvuků, překlady, evidenci původu obnovených dat a kontrolu rozdílů proti referenčnímu klientovi. Doplněno sledování importovaného balíku objektů ve Windows.
- **Měření.** Nástroje pro porovnání grafických režimů zaznamenávají časy snímků, nahrávání textur, přípravu rozhraní, vykreslování postav a nově také čekání na načítání objektů mapy.

<a name="limity"></a>

## Známá omezení

- Při přepínání oken mohou ve verzi 4.7.6 přetrvávat krátké záseky. V prvním a posledním úseku dvouminutového porovnání jsme po změnách aktivního okna naměřili tři čekání nad 16,67 ms, nejdéle 39,02 ms. Při dalším přepínání po skončení porovnání dosáhlo jedno čekání 71,73 ms.
- Průchod ve verzi 4.7.3 nezahrnoval jízdu. Diagnostika zaznamenala i modely bez platné animace nebo vazby na kostru. Počítadlo zahrnuje také objekty prostředí a samo neurčuje, zda byla na obrazovce vidět chyba.
- Odrazy vody využívají obraz dostupný v záběru. Mimo záběr se do výpočtu stínů přidávají jen načtené statické objekty a pouze v blízké stínové mapě.
- Část obsahu Goru, včetně vybraných misí a obrany Moraye, je rekonstruovaná. Úplná shoda s referenční verzí a všechny průchody po restartu serveru zůstávají neověřené.

<a name="zmeny"></a>

## Historie změn

| Období | Hlavní oblast | Commity |
|---|---|---|
| 25. 10. | Herní služby, přístup k účtu, sestavení, Happy a Docker | `683e693` `b7c7fe4` `615043f` `f2f16c7` `5df304a` `6d4b4ef` `a240057` |
| 28. 10. | Referenční data, nástroje a obnovený obsah | `c68249f` `308c693` `2e68277` |
| 28. 10. | Postavy, úkoly, pohyb, české rozhraní a nastavení obrazu | `61006ef` `84018c5` `070673a` `706a8ad` `19feb56` `e2c69c2` |
| 28. 10. | Pravidla hry, kanály, dovednost 201 a ověření nasazení | `949d26c` `7ec3c81` `4eb9a14` |
| 2.–3. 11. | Ukládání, pošta, Gor, klientská data a obnova serveru | `9f57407` `f469317` `2f4783c` `fa7ef82` `5bac62a` |
| 13. 12. | SDL3 a bgfx, grafika 4.6 až 4.7.2, přechod na x64 a teleporty | `80e32ed` `4139660` |
| 13. 12. | GRAFIKA 4.7.3, načítání mapy a navigace | `00a7c92` |
| 13. 12. | GRAFIKA 4.7.4 až 4.7.6, synchronizace GPU a měření tempa snímků | `e60d7de` |
| 13. 12. | GRAFIKA 4.8 až 4.8.2, grafické profily a nastavení rozhraní | `1106335` |
| 13. 12. | České a anglické návody, přehled změn 4.8.2 a komunitní cíl | `e319855` `f8e4633` |
| 14. 12. | Odstranění rizikových součástí klienta a kontrola balíčku pro Windows | `8fa6819` |
| 14. 12. | GRAFIKA 4.9 až 4.12, terén, voda, stíny, SMAA, změna rozlišení a osvětlení postav | `fc78981` |

Podklady k ověření zahrnují [audit klienta x64](Client/X64-AUDIT.md), [postup měření grafiky](Client/BUILD-CMAKE.md), [audit úkolů Goru](Gameforge/gor-full-audit.json), [stav obnovy herního obsahu](Gameforge/baseline-readiness.json) a [návod k nasazení](INSTALLATION.md).
