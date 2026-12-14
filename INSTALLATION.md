<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Instalační návod</strong><br>
  <strong>Čeština</strong> · <a href="INSTALLATION.en.md">English</a>
</p>

<p align="center">
  <a href="README.md">Zpět na README</a> ·
  <a href="#windows">Windows</a> ·
  <a href="#linux">Linux</a> ·
  <a href="#docker">Docker</a> ·
  <a href="#potize">Řešení potíží</a>
</p>

Ve čtyřech krocích zprovozníte 4Dev na jednom počítači. Docker se postará o databázi, pět herních serverů a místní poštu.
Herního klienta sestavíte přímo ve [Windows](#windows) nebo v [Linuxu](#linux).

## 1. Připravte si nástroje a zálohy

| Co potřebujete | K čemu to slouží |
|---|---|
| Windows 10 nebo 11 (x64) | Spuštění Dockeru a klienta na jednom počítači |
| [Docker Desktop](https://www.docker.com/products/docker-desktop/) | Spuštění databáze, serverů a pošty |
| PowerShell 7.4 nebo novější | Nastavení místního serveru |
| [Git](https://git-scm.com/) a [Git LFS](https://git-lfs.com/) | Stažení zdrojového kódu a velkých herních souborů |
| Visual Studio 2022 nebo novější (Community nebo Build Tools) | Sestavení klienta pro Windows. Vyberte **Vývoj desktopových aplikací pomocí C++** včetně Clangu a nástrojů CMake podle [`.vsconfig`](.vsconfig). |

Uložte **obě databázové zálohy** do jedné složky, například `C:\Backups\4Story`.

- `TGLOBAL_RAGEZONE.bak`
- `TGAME_RAGEZONE.bak`

SDL3, bgfx a zlib jsou součástí projektu. Pro sestavení x64 nepotřebujete starší DirectX SDK.

## 2. Stáhněte projekt

V PowerShellu přejděte do složky, kam chcete projekt uložit, a spusťte následující příkazy.

```powershell
git lfs install
git clone https://github.com/t-vanek/4Dev.git
Set-Location 4Dev
git lfs pull
```

**Ověřte stažení herních dat.** Následující příkaz by měl vypsat přibližně 153 milionů bajtů (146 MiB).
Pokud vypíše jen několik set bajtů, zopakujte `git lfs pull`. Bez kompletních dat může hra při spuštění spadnout.

```powershell
(Get-Item "Game\Data\Mesh\Character.TMH").Length
```

> [!TIP]
> Součásti Visual Studia můžete po stažení projektu nainstalovat také skriptem [`.\scripts\install-build-deps.ps1`](scripts/install-build-deps.ps1).
> Spusťte ho v samostatném okně PowerShellu s oprávněním správce.

## 3. Spusťte databázi a servery

### Místní konfigurace

Spusťte Docker Desktop. V kořenové složce projektu otevřete PowerShell 7.4 nebo novější.
Cestu `C:\Backups\4Story` nahraďte cestou ke složce s oběma soubory `.bak`.

> [!IMPORTANT]
> Pokud už máte databázi v Dockeru, před spuštěním skriptu zkontrolujte původní heslo v souboru `.env`.
> Zápis má tvar `SA_PASSWORD='vaše původní heslo'`.

```powershell
.\scripts\configure-local-server.ps1 -BackupDirectory 'C:\Backups\4Story'
```

Při první instalaci skript vygeneruje heslo pro SQL Server, vytvoří certifikáty TLS pro World, Map a Control
a nastaví šifrované odesílání pošty do Mailpitu. Při dalším spuštění zachová přihlašovací údaje i platné certifikáty.

Soubor `.env` a složka `.runtime/` obsahují soukromé údaje a klíče. Git je ignoruje a skript ve Windows omezí přístup k `.runtime/`.
Pokud chcete zachovat stejné certifikáty a klíče, obě položky bezpečně zálohujte.

### První spuštění

Docker obnoví databáze, provede migrace a spustí pět herních serverů. Po migracích znovu nastaví místní adresu klienta
bez změny historie migrací. První spuštění může trvat několik minut.

```powershell
docker compose up -d --build
docker compose ps -a
```

Jednorázová služba `mssql-importer` má po úspěšném dokončení stav **Exited (0)**. Ostatní kontejnery mají být ve stavu **Up**.
Pokud se některá služba nespustí, podívejte se na [řešení potíží](#potize).

## 4. Sestavte a spusťte klienta

Vyberte svůj systém. V obou případech začněte v kořenové složce projektu.

### Windows

Pro nasazení je potřeba Python 3.11 nebo novější. Před kopírováním klienta se automaticky spustí bezpečnostní kontrola.

```powershell
.\Client\build.ps1 -Deploy
Set-Location Game
.\x64\TClient.exe 127.0.0.1 4816
```

Skript ověří sestavený x64 klient a zkopíruje ho do `Game\x64`. Hru spouštějte ze složky `Game` s běžnými uživatelskými právy.
Pro distribuci vytvořte ze složky repozitáře samostatný balík pomocí `.\scripts\Verify-ClientSecurity.ps1 -PackageDirectory build\client-release`. Zvolte dosud neexistující cílovou složku. Pracovní složka `Game` obsahuje navíc historické komponenty a místní nastavení.
Další možnosti najdete v [návodu k sestavení klienta](Client/BUILD-CMAKE.md).

Přihlaste se jako **`test`** s heslem **`test123`**.

### Linux

Postup byl vyzkoušen na Ubuntu 24.04 i ve WSL. Na Debianu 13 je postup stejný.
Na Debianu 12 nejprve přidejte repozitář [apt.llvm.org](https://apt.llvm.org/) kvůli novější verzi Clangu.

V terminálu spusťte následující příkazy. Skript s parametrem `--deps` přes `sudo` nainstaluje Clang 18, CMake, Ninja
a závislosti SDL3 a poté sestaví klienta. Před spuštěním zkopírujte konfiguraci vedle spustitelného souboru.

```bash
./Client/build-linux.sh --deps
cp Game/config.ini ~/build/tclient-linux/bin/
cd Game
~/build/tclient-linux/bin/TClient 127.0.0.1 4816
```

Přihlaste se jako **`test`** s heslem **`test123`**.

Pro další sestavení stačí v kořenové složce projektu spustit `./Client/build-linux.sh`.
Jinou verzi Clangu zvolíte předponou `LLVM=19` při instalaci závislostí i při sestavení.

Ve WSL hra automaticky využívá grafickou kartu přes Windows. Oproti nativnímu Linuxu může být pomalejší
a otáčení kamery myší je omezené.

### Nastavení grafiky

Ve Windows otevřete **Nastavení → Grafika**. Zde vyberete vykreslování na GPU nebo CPU, verzi DirectX 11 nebo 12 a zapnete či vypnete VSync. Změny se projeví po restartu klienta.
S DirectX 12 můžete za hraní přepínat mezi klasickým a moderním režimem. DirectX 11 používá klasický režim.
Profily, efekty a možnosti rozhraní popisuje [GRAFIKA 4.8.2](PATCHNOTES.md#grafika-482).

#### Ruční nastavení

Před úpravou souboru klienta ukončete.

V souboru `config.ini` v sekci `[Settings]` nastavíte rozměry okna pomocí `ScreenX` a `ScreenY`.
Ve Windows upravte [`Game/config.ini`](Game/config.ini), v Linuxu kopii vedle spustitelného souboru.
Pro automatický výběr grafického rozhraní nastavte následující hodnotu.

```ini
BGFXRenderer=Auto
```

| Hodnota | Způsob vykreslování |
|---|---|
| `Auto` | bgfx vybere dostupné rozhraní podle systému. |
| `D3D11` / `D3D12` | Direct3D 11 nebo 12 na GPU ve Windows |
| `WARP11` / `WARP12` | Direct3D 11 nebo 12 na CPU přes Microsoft WARP ve Windows. Pomalejší režim vhodný pro diagnostiku. |
| `Vulkan` | Vulkan ve Windows a Linuxu |
| `OpenGL` | OpenGL 4.3 nebo novější ve Windows a Linuxu, používá se také ve WSL |

Pokud zvolené rozhraní není k dispozici, klient přejde na `Auto`. Pro jednorázový test můžete místo úpravy souboru
nastavit proměnnou prostředí `TCLIENT_RENDERER` na některou z uvedených hodnot. Dokud ji nezrušíte, má přednost před `BGFXRenderer`.

## Volitelné dvoufázové přihlášení

[Mailpit](http://127.0.0.1:8025) zachytává ověřovací e-maily místně. Zprávy se do externích schránek neodesílají.
SMTP používá TLS s ověřením certifikátu. Vygenerovanému certifikátu Mailpitu důvěřuje pouze kontejner Login.

Chcete-li zapnout ověření e-mailem pro účet `test`, spusťte po dokončení importu v PowerShellu celý následující blok.

```powershell
@'
DECLARE @id int;
SELECT @id=dwUserID FROM dbo.TACCOUNT_PW WHERE szUserID='test';
IF @id IS NULL THROW 50001, 'Test account is missing.', 1;
EXEC dbo.TLoginTwoFactorConfigure @dwUserID=@id, @szEmail=N'test@4dev.local', @bEnabled=1;
'@ | docker exec -i araz-mssql /bin/bash -c '/opt/mssql-tools18/bin/sqlcmd -S localhost -U sa -P "$MSSQL_SA_PASSWORD" -C -b -d TGlobal_gsp'
```

Při dalším přihlášení zadejte do ověřovacího okna hry šestimístný kód z [Mailpitu](http://127.0.0.1:8025).
Ostatních účtů se změna netýká. Pro externí SMTP upravte nastavení TLS na serveru Login podle poskytovatele
a ověřte e-mailové adresy příjemců.

## Docker

Příkazy spouštějte z kořenové složky projektu. Běžné zastavení i nové sestavení zachová data v SQL Serveru.

| Úloha | Příkaz |
|---|---|
| Spuštění serverů | `docker compose up -d` |
| Zastavení serverů | `docker compose down` |
| Kontrola všech kontejnerů | `docker compose ps -a` |
| Výpis logů služby Map | `docker compose logs mapsvr` |
| Nové sestavení po změně kódu | `docker compose up -d --build` |

> [!WARNING]
> **Úplný reset smaže postavy, předměty, ostatní herní data i zprávy v Mailpitu.**
> Pouze pokud chcete začít znovu ze záloh, spusťte `docker compose down -v` a poté `docker compose up -d`.

### Služby a porty

Ve výchozím nastavení jsou zveřejněné porty dostupné pouze na `127.0.0.1`.
Pro připojení z jiného počítače nestačí změnit adresu při spuštění klienta.

| Služba | Název v Dockeru | Port |
|---|---|---|
| Databáze SQL Server 2022 | `mssql` | 11433 |
| Login – první spojení klienta | `loginsvr` | 4816 |
| World – interní komunikace se vzájemným ověřením TLS | `worldsvr` | 3816 |
| Map – herní svět | `mapsvr` | 5816 |
| Patch | `patchsvr` | 3716 |
| Control | `controlsvr` | 3615 |
| Webová schránka Mailpit | `mailpit` | 8025 |
| Mailpit SMTP – interní spojení přes TLS | `mailpit` | 1025 |

Kontejnery spouští a zastavuje Docker. Control se připojuje k World a Map kvůli monitorování a příkazům GM.
Jeho místní správce procesů ostatní kontejnery neřídí. Stahování aktualizací přes Patch není v místní instalaci nastavené.

<a name="potize"></a>

## Řešení potíží

| Problém | Co zkontrolovat |
|---|---|
| Hra při spuštění spadne | Spusťte `git lfs pull` a ověřte velikost souboru `Character.TMH` podle kroku 2. |
| Okno hry se hned zavře | Ve Windows spusťte ze složky `Game` příkaz `.\x64\TClient.exe 127.0.0.1 4816`. |
| Po restartu počítače servery neběží | Spusťte Docker Desktop a poté `docker compose up -d`. |
| Některá služba se nespustí | Zkontrolujte `docker compose logs mssql-importer` a logy dané služby. Opravte chybu konfigurace nebo migrace a spusťte `docker compose up -d`. Databázový svazek zachovejte. |
| Přihlášení se nedaří | Po spuštění počkejte 1–2 minuty, než servery načtou herní data. Zkontrolujte `docker compose logs loginsvr`. |
| Přihlášení funguje, ale vstup do světa se zasekne | Znovu nastavte místní adresy podle postupu níže. |

### Po přihlášení nelze vstoupit do světa

V kořenové složce projektu znovu spusťte konfigurační skript, aktualizujte adresy serverů a restartujte služby Login a Patch.

```powershell
.\scripts\configure-local-server.ps1
docker compose run --rm mssql-importer
docker compose restart loginsvr patchsvr
```

Pokud problém přetrvává, zkontrolujte logy příkazem `docker compose logs mapsvr worldsvr`.

---

Díky, Zemi a Araz! ❤️
