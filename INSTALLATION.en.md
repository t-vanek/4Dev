<h1 align="center">4Dev</h1>

<p align="center">
  <strong>Installation guide</strong><br>
  <a href="INSTALLATION.md">Čeština</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="README.en.md">Back to README</a> ·
  <a href="#windows">Windows</a> ·
  <a href="#linux">Linux</a> ·
  <a href="#docker">Docker</a> ·
  <a href="#troubleshooting">Troubleshooting</a>
</p>

Set up 4Dev on one PC in four steps. Docker runs the database, five game servers and a local mailbox.
Build the game client directly on [Windows](#windows) or [Linux](#linux).

## 1. Prepare the tools and backups

| Requirement | Purpose |
|---|---|
| Windows 10 or 11 (x64) | Run Docker and the client on one PC |
| [Docker Desktop](https://www.docker.com/products/docker-desktop/) | Run the database, servers and mailbox |
| PowerShell 7.4 or later | Configure the local server |
| [Git](https://git-scm.com/) and [Git LFS](https://git-lfs.com/) | Download the source code and large game files |
| Visual Studio 2022 or later (Community or Build Tools) | Build the Windows client. Select **Desktop development with C++**, including Clang and the CMake tools listed in [`.vsconfig`](.vsconfig). |

Place **both database backups** in one folder, such as `C:\Backups\4Story`.

- `TGLOBAL_RAGEZONE.bak`
- `TGAME_RAGEZONE.bak`

The project includes SDL3, bgfx and zlib. The x64 build does not require the legacy DirectX SDK.

## 2. Download the project

Open PowerShell in the folder where you want to keep the project and run these commands.

```powershell
git lfs install
git clone https://github.com/t-vanek/4Dev.git
Set-Location 4Dev
git lfs pull
```

**Check the game files.** The command below should print about 153 million bytes (146 MiB).
If you see only a few hundred bytes, run `git lfs pull` again. Missing data can cause the game to crash at startup.

```powershell
(Get-Item "Game\Data\Mesh\Character.TMH").Length
```

> [!TIP]
> After downloading the project, you can also install the Visual Studio components with [`.\scripts\install-build-deps.ps1`](scripts/install-build-deps.ps1).
> Run it in a separate PowerShell window as administrator.

## 3. Start the database and servers

### Local configuration

Start Docker Desktop. Open PowerShell 7.4 or later in the repository root.
Replace `C:\Backups\4Story` with the folder containing both `.bak` files.

> [!IMPORTANT]
> If you already have a Docker database volume, check its original password in `.env` before running the script.
> Use the format `SA_PASSWORD='your existing password'`.

```powershell
.\scripts\configure-local-server.ps1 -BackupDirectory 'C:\Backups\4Story'
```

On a fresh installation, the script generates a SQL Server password, creates TLS certificates for World, Map and Control,
and configures encrypted SMTP delivery to Mailpit. Subsequent runs preserve credentials and valid certificates.

The `.env` file and `.runtime/` directory contain private settings and keys. Git ignores both, and the script restricts
access to `.runtime/` on Windows. Back up both securely to retain the same certificates and keys.

### First startup

Docker restores the databases, applies migrations and starts five game servers. After migrations, it reapplies
the local client address without changing migration history. First startup can take a few minutes.

```powershell
docker compose up -d --build
docker compose ps -a
```

The one-time `mssql-importer` service should show **Exited (0)** after a successful import. All other containers should be **Up**.
If a service fails to start, see [troubleshooting](#troubleshooting).

## 4. Build and launch the client

Choose your operating system. Start in the repository root in either case.

### Windows

Deployment requires Python 3.11 or later. The security checks run before copying the client.

```powershell
.\Client\build.ps1 -Deploy
Set-Location Game
.\x64\TClient.exe 127.0.0.1 4816
```

The script verifies the x64 client and copies it to `Game\x64`. Launch it from `Game` with your regular user permissions.
For distribution run `.\scripts\Verify-ClientSecurity.ps1 -PackageDirectory build\client-release` from the repository root. Choose a new destination. The working directory `Game` also contains historical components and local settings.
See the [client build guide](Client/BUILD-CMAKE.md) for more options.

Sign in as **`test`** with the password **`test123`**.

### Linux

This procedure was tested on Ubuntu 24.04 and in WSL. The same steps apply to Debian 13.
On Debian 12, add the [apt.llvm.org](https://apt.llvm.org/) repository first for a newer Clang version.

Run the following commands in a terminal. The `--deps` option uses `sudo` to install Clang 18, CMake, Ninja
and SDL3 dependencies, then builds the client. Copy the configuration next to the executable before launching.

```bash
./Client/build-linux.sh --deps
cp Game/config.ini ~/build/tclient-linux/bin/
cd Game
~/build/tclient-linux/bin/TClient 127.0.0.1 4816
```

Sign in as **`test`** with the password **`test123`**.

For later builds, run `./Client/build-linux.sh` from the repository root.
To select another Clang version, prefix both dependency installation and build commands with a setting such as `LLVM=19`.

In WSL, the game uses your GPU through Windows. Performance may be lower than on native Linux,
and you may have limited control over camera rotation with the mouse.

### Graphics settings

On Windows, open **Nastavení → Grafika** (Settings → Graphics) to choose between GPU and CPU rendering, select DirectX 11 or 12 and set VSync. Restart the client to apply these changes.
With DirectX 12, you can switch between Classic and Modern modes while playing. DirectX 11 uses Classic mode.
See [GRAFIKA 4.8.2](PATCHNOTES.en.md#grafika-482) for profiles, effects and interface options.

#### Manual configuration

Close the client before editing the file.

Set the window dimensions with `ScreenX` and `ScreenY` under `[Settings]` in `config.ini`.
On Windows, edit [`Game/config.ini`](Game/config.ini). On Linux, edit the copy next to the executable.
Use the following setting to select the graphics API automatically.

```ini
BGFXRenderer=Auto
```

| Value | Rendering mode |
|---|---|
| `Auto` | bgfx selects an available API for your system. |
| `D3D11` / `D3D12` | Direct3D 11 or 12 on the GPU (Windows) |
| `WARP11` / `WARP12` | Direct3D 11 or 12 on the CPU via Microsoft WARP (Windows, slower, useful for troubleshooting) |
| `Vulkan` | Vulkan on Windows and Linux |
| `OpenGL` | OpenGL 4.3 or later on Windows and Linux, also used in WSL |

If the selected API is unavailable, the client falls back to `Auto`. To test a setting without editing the file,
set `TCLIENT_RENDERER` to one of the values above. This environment variable overrides `BGFXRenderer` until you unset it.

## Optional two-factor authentication

[Mailpit](http://127.0.0.1:8025) captures verification emails locally. Messages stay out of external mailboxes.
SMTP uses TLS with certificate validation. Only the Login container trusts the generated Mailpit certificate.

To enable email verification for the `test` account, run this entire block in PowerShell after the database import finishes.

```powershell
@'
DECLARE @id int;
SELECT @id=dwUserID FROM dbo.TACCOUNT_PW WHERE szUserID='test';
IF @id IS NULL THROW 50001, 'Test account is missing.', 1;
EXEC dbo.TLoginTwoFactorConfigure @dwUserID=@id, @szEmail=N'test@4dev.local', @bEnabled=1;
'@ | docker exec -i araz-mssql /bin/bash -c '/opt/mssql-tools18/bin/sqlcmd -S localhost -U sa -P "$MSSQL_SA_PASSWORD" -C -b -d TGlobal_gsp'
```

At the next login, enter the six-digit code from [Mailpit](http://127.0.0.1:8025) in the game's verification dialog.
Other accounts are unaffected. For external SMTP, configure Login with your provider's TLS settings
and verify the recipient email addresses.

## Docker

Run these commands from the repository root. Normal shutdowns and rebuilds preserve SQL Server data.

| Task | Command |
|---|---|
| Start the servers | `docker compose up -d` |
| Stop the servers | `docker compose down` |
| Check all containers | `docker compose ps -a` |
| Read Map service logs | `docker compose logs mapsvr` |
| Rebuild after code changes | `docker compose up -d --build` |

> [!WARNING]
> **A full reset deletes characters, items, all other game data and captured Mailpit messages.**
> Run `docker compose down -v` followed by `docker compose up -d` only if you want to restore the original backups.

### Services and ports

By default, published ports are accessible only on `127.0.0.1`.
Connecting from another PC requires more than changing the address in the client launch command.

| Service | Docker name | Port |
|---|---|---|
| SQL Server 2022 database | `mssql` | 11433 |
| Login – first client connection | `loginsvr` | 4816 |
| World – internal communication with mutual TLS | `worldsvr` | 3816 |
| Map – game world | `mapsvr` | 5816 |
| Patch | `patchsvr` | 3716 |
| Control | `controlsvr` | 3615 |
| Mailpit web inbox | `mailpit` | 8025 |
| Mailpit SMTP – internal connection over TLS | `mailpit` | 1025 |

Docker starts and stops the containers. Control connects to World and Map for monitoring and GM commands.
Its local process controller does not manage other containers. Patch downloads are unconfigured in this local installation.

## Troubleshooting

| Problem | What to check |
|---|---|
| The game crashes at startup | Run `git lfs pull` and check the size of `Character.TMH` as described in step 2. |
| The game window closes immediately | On Windows, run `.\x64\TClient.exe 127.0.0.1 4816` from the `Game` folder. |
| The servers are down after a reboot | Start Docker Desktop and run `docker compose up -d`. |
| A service fails to start | Check `docker compose logs mssql-importer` and the affected service's logs. Correct the configuration or migration error and run `docker compose up -d`. Keep the database volume. |
| Login fails | Allow 1–2 minutes for the servers to load game data. Check `docker compose logs loginsvr`. |
| Login succeeds but entering the world hangs | Reapply the local server addresses using the steps below. |

### Cannot enter the world after login

From the repository root, rerun the configuration script, update the server addresses and restart Login and Patch.

```powershell
.\scripts\configure-local-server.ps1
docker compose run --rm mssql-importer
docker compose restart loginsvr patchsvr
```

If the problem persists, check the logs with `docker compose logs mapsvr worldsvr`.

---

Thanks, Zemi and Araz! ❤️
