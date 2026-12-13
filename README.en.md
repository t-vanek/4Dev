<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Game client and servers for 4Story</strong><br>
  <a href="README.md">Čeština</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="INSTALLATION.en.md">Installation guide</a> ·
  <a href="Client/BUILD-CMAKE.md">Client build guide</a> ·
  <a href="PATCHNOTES.en.md">Release notes</a>
</p>

4Dev is a self-hosted 4Story project with a modernized client and five .NET servers.
The [content target](Gameforge/target.json) is Gameforge CZ 5.0 and later. Work is still in progress.
See the [restoration status](Gameforge/baseline-readiness.json), [known gaps](Gameforge/content-gaps/report.html) and [earlier import and test results](https://github.com/t-vanek/4Dev/blob/1106335b45ba26b0d9ff79e56254e52e2e1fef19/README.md).

## Quick start on Windows

Run the database and five game servers in Docker and build the client on the same Windows PC.
If this is your first setup, start with the [installation guide](INSTALLATION.en.md) to install the tools and download the game files.

### 1. Start the database and servers

Open **PowerShell 7.4 or later** in the repository root.
Replace `C:\Backups\4Story` with the folder containing `TGLOBAL_RAGEZONE.bak` and `TGAME_RAGEZONE.bak`.

> [!IMPORTANT]
> If you already have a Docker database volume, check that `SA_PASSWORD` in `.env` matches the original password before running the script.

```powershell
git lfs pull
.\scripts\configure-local-server.ps1 -BackupDirectory 'C:\Backups\4Story'
docker compose up -d --build
```

The script prepares credentials and TLS certificates. Restoring the databases can take a few minutes on first startup.

### 2. Build and launch the client

```powershell
.\Client\build.ps1 -Deploy
Set-Location Game
.\x64\TClient.exe 127.0.0.1 4816
```

Sign in to the local server as **`test`** with the password **`test123`**.

The Windows client supports x64 only. It uses SDL3 for windowing and input and bgfx for rendering without Direct3D 9.
See the [build guide](Client/BUILD-CMAKE.md) and [x64 migration audit](Client/X64-AUDIT.md).

See [GRAFIKA 4.8.2](PATCHNOTES.en.md#grafika-482) for graphics profiles, frame rate limits and interface settings.

## Repository layout

| Folder | Contents |
|---|---|
| [`Client/`](Client/) | C++ game client source |
| [`Game/`](Game/) | Client executable, game assets and [configuration](Game/config.ini) |
| [`Servers/`](Servers/) | Active servers in the `*.Net` directories and original C++ servers for reference |
| [`Database/`](Database/) | Database setup and automatic migrations in Docker. Inherited gameplay data is provisional. |
| [`Lib/`](Lib/) | Game engine, UI and networking libraries, and bundled third-party code |
| [`Tools/`](Tools/) | Launcher, UI editor, asset import tools and the [Happy operator console in Rust](Tools/Happy.Rust/README.md) |

## Build and test the .NET servers

[Servers.Net.slnx](Servers/Servers.Net.slnx) contains 31 projects covering five servers and a shared email library.
To build and test them, open PowerShell in the **repository root**.

```powershell
dotnet build Servers/Servers.Net.slnx -c Release
dotnet test Servers/Servers.Net.slnx -c Release
```

For SQL-backed tests, configure the connection as described in the relevant server guide.

[Login](Servers/TLoginSvr.Net/README.md) · [World](Servers/TWorldSvr.Net/README.md) · [Map](Servers/TMapSvr.Net/README.md) · [Patch](Servers/TPatchSvr.Net/README.md) · [Control](Servers/TControlSvr.Net/README.md)

The .NET port does not yet include the BoW/BR match runtime or the legacy UDP log receiver.
The [.NET port inventory](Gameforge/dotnet-port.json) also tracks distributed recovery and client verification.

---

Thanks, Zemi and Araz! ❤️
