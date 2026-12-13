<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Herní klient a servery pro 4Story</strong><br>
  <strong>Čeština</strong> · <a href="README.en.md">English</a>
</p>

<p align="center">
  <a href="INSTALLATION.md">Instalační návod</a> ·
  <a href="Client/BUILD-CMAKE.md">Sestavení klienta (EN)</a> ·
  <a href="PATCHNOTES.md">Přehled změn</a>
</p>

4Dev umožňuje provozovat 4Story na vlastním počítači s modernizovaným klientem a pěti servery v .NET.
[Cílem projektu](Gameforge/target.json) je obnovit obsah Gameforge CZ od verze 5.0. Na obnově se stále pracuje.
Podrobnosti najdete v [přehledu obnovy](Gameforge/baseline-readiness.json), [seznamu chybějícího obsahu](Gameforge/content-gaps/report.html) a [původních výsledcích importu a testů](https://github.com/t-vanek/4Dev/blob/1106335b45ba26b0d9ff79e56254e52e2e1fef19/README.md).

## Rychlé spuštění ve Windows

Na jednom počítači spustíte databázi a pět herních serverů v Dockeru. Klienta sestavíte přímo ve Windows.
Při první instalaci si projděte [požadavky a nastavení nástrojů](INSTALLATION.md).

### 1. Spusťte databázi a servery

V kořenové složce projektu otevřete **PowerShell 7.4 nebo novější**.
Místo `C:\Backups\4Story` zadejte cestu ke složce se soubory `TGLOBAL_RAGEZONE.bak` a `TGAME_RAGEZONE.bak`.

> [!IMPORTANT]
> Pokud už máte databázi v Dockeru, před spuštěním skriptu ověřte, že `SA_PASSWORD` v souboru `.env` obsahuje původní heslo.

```powershell
git lfs pull
.\scripts\configure-local-server.ps1 -BackupDirectory 'C:\Backups\4Story'
docker compose up -d --build
```

Skript připraví přihlašovací údaje a certifikáty TLS. Při prvním spuštění může obnova databází trvat několik minut.

### 2. Sestavte a spusťte klienta

```powershell
.\Client\build.ps1 -Deploy
Set-Location Game
.\x64\TClient.exe 127.0.0.1 4816
```

K místnímu serveru se přihlaste jako **`test`** s heslem **`test123`**.

Klient pro Windows podporuje pouze x64. O okno a vstup se stará SDL3, grafiku vykresluje bgfx bez Direct3D 9.
Podrobnosti najdete v [návodu k sestavení](Client/BUILD-CMAKE.md) a [auditu přechodu na x64](Client/X64-AUDIT.md).

Grafické profily, limity FPS a nastavení rozhraní popisuje [GRAFIKA 4.8.2](PATCHNOTES.md#grafika-482).

## Struktura projektu

| Složka | Obsah |
|---|---|
| [`Client/`](Client/) | Zdrojový kód herního klienta v C++ |
| [`Game/`](Game/) | Spustitelný klient, herní data a [konfigurace](Game/config.ini) |
| [`Servers/`](Servers/) | Aktivní servery v adresářích `*.Net` a původní servery v C++ pro srovnání |
| [`Database/`](Database/) | Inicializace databází a automatické migrace v Dockeru. Převzatá herní data jsou zatím provizorní. |
| [`Lib/`](Lib/) | Herní engine, knihovny pro uživatelské rozhraní a síťovou komunikaci i knihovny třetích stran |
| [`Tools/`](Tools/) | Spouštěč, editor rozhraní, nástroje pro import dat a [správcovská konzole Happy v Rustu](Tools/Happy.Rust/README.md) |

## Sestavení a testování serverů .NET

[Servers.Net.slnx](Servers/Servers.Net.slnx) sdružuje 31 projektů pro pět serverů a sdílenou e-mailovou knihovnu.
Pro sestavení a testy otevřete PowerShell v **kořenové složce projektu**.

```powershell
dotnet build Servers/Servers.Net.slnx -c Release
dotnet test Servers/Servers.Net.slnx -c Release
```

Pro testy s SQL nastavte připojení podle dokumentace příslušného serveru.

[Login](Servers/TLoginSvr.Net/README.md) · [World](Servers/TWorldSvr.Net/README.md) · [Map](Servers/TMapSvr.Net/README.md) · [Patch](Servers/TPatchSvr.Net/README.md) · [Control](Servers/TControlSvr.Net/README.md)

V řešení zatím chybí podpora zápasů BoW/BR v .NET a původní služba pro příjem logů přes UDP.
[Přehled přechodu na .NET](Gameforge/dotnet-port.json) sleduje také obnovu po výpadku v distribuovaném prostředí a ověření s herním klientem.

---

Díky, Zemi a Araz! ❤️
