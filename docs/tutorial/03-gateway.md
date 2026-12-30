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
- `[[site]]` starts a site, and `hosts` lists the names it answers to. The word `site` is fixed, so do not replace it with a name of your own.
- `[[site.files]]` adds a route to the site above it. This one serves the `public` directory, which sits next to the TOML file.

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

## 5. Give the name its own site

So far both names show the same page. To give `other.invalid` its own content, create a directory `second` next to `public`, with an `index.html` that contains only the word `second`. Then change `local.toml`.

```toml
listen = "127.0.0.1:8080"
workers = 1

[[site]]
hosts = ["localhost", "127.0.0.1"]

[[site.files]]
prefix = "/"
directory = "public"

[[site]]
hosts = ["other.invalid"]

[[site.files]]
prefix = "/"
directory = "second"
```

The second site starts with `[[site]]` again. The double brackets mean "one more of these". Each `[[site.files]]` belongs to the `[[site]]` above it, so the two routes do not conflict even though both use `/`.

Check, restart and send both requests from step 3 again. The first still returns the original page, and the second now returns `second`.

## 6. Break it on purpose

Stop the gateway, make one of these changes at a time and run `check` after each. Undo it before you try the next.

| Change in `local.toml` | What `check` reports |
|---|---|
| The second `[[site]]` to `[[abc]]` | `unknown_key`. Only the [table names in the reference](../../gateway/README.md#how-the-tables-fit-together) exist. |
| `directory` to `directori` | `unknown_key`, with the position of the misspelled name |
| `"public"` to `"missing"` | `No such file or directory` |

The last case shows that `check` does more than read the TOML file. It also verifies that the directories your configuration refers to exist.

## 7. Move the second site to its own file

This step needs `main` after Alpha 3. Create a `sites` directory next to `local.toml`. Move the second `[[site]]` and everything after it to `sites/other.toml`. In that file change `directory = "second"` to `directory = "../second"` because the path now starts in `sites`.

Add `include = ["sites/*.toml"]` just below `workers = 1` in `local.toml`. Check and start with `local.toml` as before. Repeat both requests from step 3. The results should match step 5. See [Split sites across files](../../gateway/README.md#split-sites-across-files) for another example.

**Next** · [Proxy requests and diagnose a 502](../../gateway/tutorial.md)
