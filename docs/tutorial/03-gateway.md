# PACED 1 · Serve a page and match a host

[简体中文](03-gateway.zh.md) · [PACED](../paced/README.md)

In this lesson you run the bundled TOML site and find out why two requests to the same address can return 200 and 404. The answer is the host name, which decides the site that handles a request.

You need two terminals, curl and an [extracted PACED archive](../install.md), either `full` or `minimal`. The bundled PACEND archive works too if you write `./pacend` instead of `./paced`.

## 1. Read the configuration

Open [static.toml](../../gateway/static.toml) in the extracted directory.

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"
```

- `listen` is the address and port. `workers` is the number of threads. Both apply to the whole gateway, so they come before the first table.
- `[[site]]` starts a site, and `hosts` lists the names it answers to.
- `[[site.files]]` serves the `public` directory, which sits next to the TOML file.

## 2. Check and start

Use terminal A.

**Linux, macOS and FreeBSD**

```sh
./paced check -c static.toml
./paced run -c static.toml
```

**Windows PowerShell**

```powershell
.\paced.exe check -c static.toml
.\paced.exe run -c static.toml
```

`check` should print `configuration OK`. `run` then prints the address and stays in the foreground.

> Did you [build from source](../reference/build.md)? Write `xmake run pacend` instead of `./paced`, and give the full path of the configuration, such as `"$PWD/gateway/static.toml"`.

## 3. Change only the host name

Send two requests from terminal B. In PowerShell, type `curl.exe` to avoid the built-in alias.

```sh
curl -i http://127.0.0.1:8080/
curl -i -H "Host: other.invalid" http://127.0.0.1:8080/
```

The first returns 200 and the HTML page. The second returns 404, although it reaches the same address and asks for the same path. It claims to look for `other.invalid`, and no site lists that name.

Browsers fill in the `Host` header from the address bar. With curl you can set it yourself, which lets you test a site before its domain name exists.

## 4. Add the name

Press Ctrl+C in terminal A. Copy `static.toml` to `local.toml` in the same directory and add the new name.

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1", "other.invalid"]

[[site.files]]
prefix = "/"
directory = "public"
```

Check and start the gateway again, this time with `local.toml`, and repeat the second request. It now returns 200.

## 5. Break it on purpose

Stop the gateway. In `local.toml`, change `directory` to `directori` and run `check` again. The message shows the position of the unknown name. Restore it, then change `"public"` to `"missing"`. This time `check` reports the directory, because it also verifies that the files your configuration refers to exist.

**Next** · [Proxy requests and diagnose a 502](../../gateway/tutorial.md)
