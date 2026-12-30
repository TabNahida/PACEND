# Install PACEND or PACED

[简体中文](install.zh.md) · [Documentation](README.md)

Every release has two programs. Choose by the configuration you want to write, then download one archive. Each archive contains a ready-to-run executable and sample configurations, and there is no installer.

## Choose an archive

| Archive | Program | Choose it when |
|---|---|---|
| `pacend-…-integrated` | `pacend` | You have an `nginx.conf`, need Lua handlers, or want Nginx-style service commands. It also reads TOML. |
| `paced-…-full` | `paced` | You want a TOML gateway with HTTPS, HTTP/2, HTTP/3 or origins addressed by name. |
| `paced-…-minimal` | `paced` | You want the smallest TOML gateway. It speaks cleartext HTTP/1.1 only, and origins need numeric addresses. |

If you are unsure between `full` and `minimal`, take `full`. Both read the same TOML files, so you can switch later without editing them.

## Check your platform

| System | Architectures | Archives | Requirement |
|---|---|---|---|
| Linux | x86_64, arm64 | All three | glibc 2.17 or later. Systems with only musl, such as Alpine, cannot run these binaries. |
| macOS | x86_64, arm64 | All three | macOS 12 for `integrated` and `full`, macOS 11 for `minimal` |
| FreeBSD | x86_64 | All three | Built and tested on 14.5 |
| Windows | x86_64 | `full` and `minimal` | PACEND is unavailable because it relies on POSIX processes and file operations. |

The macOS versions are build targets. They state which system interfaces the program needs, and not every older release has been tested.

## Download and verify

Get the archive and the `.sha256` file with the same name from the [v0.1.0-alpha.3 release](https://github.com/TabNahida/PACEND/releases/tag/v0.1.0-alpha.3). Verify before extracting, replacing `NAME` with your file name.

**Linux and FreeBSD**

```sh
sha256sum -c NAME.tar.gz.sha256
tar xzf NAME.tar.gz
```

**macOS**

```sh
shasum -a 256 -c NAME.tar.gz.sha256
tar xzf NAME.tar.gz
```

**Windows PowerShell**

```powershell
(Get-FileHash NAME.zip -Algorithm SHA256).Hash
Get-Content NAME.zip.sha256
Expand-Archive NAME.zip -DestinationPath .
```

On Windows, compare the two hashes yourself. Letter case does not matter. On the other systems the first command must print `OK`.

## Run the sample

Enter the extracted directory and start the sample for your program. Both listen on `127.0.0.1:8080`, so run one at a time.

**PACEND**

```sh
./pacend -t -c conf/nginx.conf
./pacend -c conf/nginx.conf
```

**PACED**

```sh
./paced check -c static.toml
./paced run -c static.toml
```

On Windows, write `.\paced.exe` instead of `./paced`. Open `http://127.0.0.1:8080/` in a browser, and press Ctrl+C in the terminal when you are done.

The first lesson explains what you just started. Continue with [PACEND](tutorial/01-first-site.md) or [PACED](tutorial/03-gateway.md).

## Versions and the Windows worker limit

Alpha 3 enables multiple TCP workers in PACED for Windows.

| | PACE version | TCP workers on Windows |
|---|---|---|
| v0.1.0-alpha.2 archives | 1.4.1 | Only `workers = 1`, which is the default |
| v0.1.0-alpha.3 archives | 1.5.0-alpha.1 | Several workers. The first accepts connections and can hand each one to a less loaded worker before any data is read. |

In both versions, HTTP/3 on Windows is handled by the first worker. Progress is tracked in [PACE #154](https://github.com/TabNahida/PACE/issues/154). The `workers = 1` limit applies to Windows only.

To see what a binary contains, run `./pacend -v` or `./paced --features`. The latter prints the PACE version as `pace_version`.

**Upgrading PACEND from Alpha 2?** Recheck your Nginx configuration with `./nginx -t` before switching. Review the new [compatibility levels](reference/nginx.md#compatibility-levels). TOML configurations are unaffected.
