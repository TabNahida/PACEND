"""Use the same Markdown in source checkouts, gateway archives and MkDocs."""
from pathlib import Path
import posixpath
import re

from mkdocs.structure.files import File


def on_files(files, config):
    # Keep a single source of truth for the standalone package's manuals.
    for src in sorted(Path("gateway").glob("*.md")):
        if files.get_file_from_path(src.as_posix()) is None:
            files.append(File(src.as_posix(), config.docs_dir, config.site_dir, config.use_directory_urls))
    return files


def on_page_read_source(page, config):
    if page.file.src_uri.startswith("gateway/"):
        return Path(page.file.src_uri).read_text(encoding="utf-8")


def on_page_markdown(markdown, page, config, files):
    # MkDocs derives the page title from the first element. The translation
    # stamp belongs in the source only, before the first heading.
    markdown = re.sub(r"\A<!-- source-hash: [0-9a-f]{12} -->\s*", "", markdown)
    source = page.file.src_uri
    base = posixpath.dirname(source)
    if base != "gateway":
        base = posixpath.join("docs", base)

    def link(match):
        target = match[1]
        if re.match(r"^(?:\w+:|/|#)", target):
            return match[0]
        path = posixpath.normpath(posixpath.join(base, target))
        if path.startswith("docs/"):
            return match[0]
        if path.startswith("gateway/") and path.endswith(".md"):
            local = posixpath.relpath(path, posixpath.dirname(source))
            return f"]({local})"
        kind = "tree" if target.endswith("/") else "blob"
        return f"]({config.repo_url}/{kind}/main/{path})"

    # Material provides a language selector for each page.
    markdown = re.sub(r"^\[(?:English|简体中文)\]\([^)]+\)(?: · )?", "", markdown, count=1, flags=re.M)
    parts = markdown.split("```")
    for i in range(0, len(parts), 2):
        parts[i] = re.sub(r"\]\(([^)\s]+)\)", link, parts[i])
    return "```".join(parts)
