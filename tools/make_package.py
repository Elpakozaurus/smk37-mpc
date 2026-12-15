#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
"""Builds the SMK37 MPC download: installers, profile, firmware page, docs, source.

    python3 tools/make_package.py FLASHER.html OUT_DIR [--version 1.0] [--site-url URL]

Writes OUT_DIR/SMK37-MPC-<version>/ and its zip, and OUT_DIR/site/ (the same
documents as a small website, with the firmware page). Run it from a clean
checkout: the source archive is `git archive HEAD`.
"""
import argparse
import html
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

CSS = """
body{font:16px/1.6 -apple-system,Segoe UI,Roboto,sans-serif;max-width:820px;margin:0 auto;padding:24px 16px 64px;color:#1d1f24;background:#fff}
@media (prefers-color-scheme:dark){body{color:#e6e6e6;background:#14151a}a{color:#6cb6ff}th{background:#23252d}td,th{border-color:#3a3d47}code,pre{background:#23252d}}
h1{font-size:30px}h2{margin-top:36px;border-bottom:1px solid #8884;padding-bottom:4px}h3{margin-top:28px}
table{border-collapse:collapse;margin:14px 0;width:100%}td,th{border:1px solid #bbb;padding:6px 10px;text-align:left;vertical-align:top}th{background:#f0f1f4}
code{background:#eef0f3;padding:1px 5px;border-radius:4px;font-size:90%}pre{background:#eef0f3;padding:12px;border-radius:8px;overflow:auto}pre code{background:none;padding:0}
nav{display:flex;gap:18px;flex-wrap:wrap;margin-bottom:24px;font-weight:600}
.big{display:inline-block;margin:6px 8px 6px 0;padding:12px 20px;border-radius:10px;background:#1f6feb;color:#fff;text-decoration:none;font-weight:600}
.big.alt{background:#555}
"""


def inline(text, link):
    text = html.escape(text, quote=False)
    text = re.sub(r"`([^`]+)`", r"<code>\1</code>", text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", text)

    def anchor(m):
        return '<a href="%s">%s</a>' % (link(m.group(2)), m.group(1))

    return re.sub(r"\[([^\]]+)\]\(([^)]+)\)", anchor, text)


def md_to_html(md, link):
    out, lines, i = [], md.split("\n"), 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            i += 1
            block = []
            while i < len(lines) and not lines[i].startswith("```"):
                block.append(lines[i])
                i += 1
            out.append("<pre><code>%s</code></pre>" % html.escape("\n".join(block)))
            i += 1
        elif re.match(r"#{1,3} ", line):
            level = len(line.split(" ")[0])
            out.append("<h%d>%s</h%d>" % (level, inline(line[level + 1:], link), level))
            i += 1
        elif line.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append([c.strip() for c in lines[i].strip().strip("|").split("|")])
                i += 1
            head, body = rows[0], [r for r in rows[2:]]
            t = "<table><tr>%s</tr>" % "".join("<th>%s</th>" % inline(c, link) for c in head)
            for r in body:
                t += "<tr>%s</tr>" % "".join("<td>%s</td>" % inline(c, link) for c in r)
            out.append(t + "</table>")
        elif re.match(r"(- |\d+\. )", line):
            ordered = line[0].isdigit()
            items = []
            while i < len(lines) and re.match(r"(- |\d+\. )", lines[i]):
                items.append(re.sub(r"^(- |\d+\. )", "", lines[i]))
                i += 1
            tag = "ol" if ordered else "ul"
            out.append("<%s>%s</%s>" % (tag, "".join("<li>%s</li>" % inline(x, link) for x in items), tag))
        elif not line.strip():
            i += 1
        else:
            para = []
            while i < len(lines) and lines[i].strip() and not re.match(r"(#|\||```|- |\d+\. )", lines[i]):
                para.append(lines[i])
                i += 1
            out.append("<p>%s</p>" % inline(" ".join(para), link))
    return "\n".join(out)


def page(title, body, nav):
    return ('<!doctype html><html lang="ru"><head><meta charset="utf-8">'
            '<meta name="viewport" content="width=device-width,initial-scale=1">'
            "<title>%s</title><style>%s</style></head><body><nav>%s</nav>%s</body></html>\n"
            % (html.escape(title), CSS, nav, body))


def write_text(path, text, crlf=False, bom=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    data = text.replace("\r\n", "\n")
    if crlf:
        data = data.replace("\n", "\r\n")
    raw = data.encode("utf-8")
    path.write_bytes((b"\xef\xbb\xbf" if bom else b"") + raw)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("flasher")
    ap.add_argument("out")
    ap.add_argument("--version", default="1.0")
    ap.add_argument("--site-url", default="https://elpakozaurus.github.io/smk37-mpc/")
    a = ap.parse_args()

    out = pathlib.Path(a.out).resolve()
    name = "SMK37-MPC-%s" % a.version
    pkg = out / name
    site = out / "site"
    for d in (pkg, site):
        if d.exists():
            shutil.rmtree(d)
    flasher = pathlib.Path(a.flasher).read_bytes()

    # installers
    mac = ROOT / "installer/mac/Install SMK37 MPC.command"
    write_text(pkg / "Mac" / mac.name, mac.read_text(encoding="utf-8"))
    os.chmod(pkg / "Mac" / mac.name, 0o755)
    for f in ("Install-SMK37-MPC.ps1", "Install SMK37 MPC.cmd"):
        src = (ROOT / "installer/windows" / f).read_text(encoding="utf-8")
        write_text(pkg / "Windows" / f, src, crlf=True, bom=f.endswith(".ps1"))

    # profile and firmware page
    profile = pkg / "Profile" / "SMK37 MPC"
    profile.mkdir(parents=True)
    for f in ("smk37mpc.ini", "smk37mpc.lua"):
        shutil.copy(ROOT / "mpc/SMK37 MPC" / f, profile / f)
    (pkg / "Firmware").mkdir()
    (pkg / "Firmware" / ("SMK37-flasher-%s.html" % a.version)).write_bytes(flasher)

    # documents
    nav_pkg = '<a href="Install.html">Установка</a><a href="Guide.html">Как пользоваться</a>'
    nav_site = ('<a href="index.html">SMK37 MPC</a><a href="install.html">Установка</a>'
                '<a href="guide.html">Как пользоваться</a><a href="flasher.html">Прошивка</a>')
    docs = {"install": "Установка SMK37 MPC", "guide": "Как пользоваться SMK-37 с MPC"}
    for key, title in docs.items():
        md = (ROOT / ("docs/%s.md" % key)).read_text(encoding="utf-8")
        link_pkg = lambda u: {"install.md": "Install.html", "guide.md": "Guide.html"}.get(u, u)
        link_site = lambda u: {"install.md": "install.html", "guide.md": "guide.html"}.get(u, u)
        write_text(pkg / "Docs" / (key.capitalize() + ".html"), page(title, md_to_html(md, link_pkg), nav_pkg))
        write_text(site / (key + ".html"), page(title, md_to_html(md, link_site), nav_site))

    zip_name = "%s-Setup.zip" % name
    index = """
<h1>SMK37 MPC</h1>
<p>Клавиатура <strong>M-VAVE SMK-37 Pro</strong> как контроллер для <strong>Akai MPC</strong>:
на её экране трек, параметры и режимы MPC, пэды светятся цветами клипов, сцен, mute, solo и rec arm,
кнопки управляют транспортом. Работает по USB и по Bluetooth.</p>
<p><a class="big" href="%(zip)s">Скачать установщик, версия %(v)s</a>
<a class="big alt" href="flasher.html">Прошить клавиатуру в браузере</a></p>
<h2>Как поставить</h2>
<ol>
<li>Скачайте и распакуйте архив. В нём установщики для Mac и Windows, профиль MPC, страница прошивки и инструкции.</li>
<li>Запустите установщик: он ставит профиль в MPC на компьютере или на прибор (Live, One, X) по сети.</li>
<li>Прошейте клавиатуру (пункт меню установщика или кнопка выше, нужен Chrome или Edge).</li>
</ol>
<p>Подробно: <a href="install.html">установка</a>, <a href="guide.html">как пользоваться</a>.</p>
<h2>Что проверено</h2>
<p>Работает на MPC Live III по USB и Bluetooth. Остальные приборы и установщик для Windows не проверялись, подробности в
<a href="install.html">инструкции</a>.</p>
<p>Прошивка основана на открытом проекте M-VAVE SMK37 OPEN (GNU GPL v3). Исходный код лежит в архиве.
Это независимая доработка, не продукт M-VAVE или Akai.</p>
""" % {"zip": zip_name, "v": a.version}
    write_text(site / "index.html", page("SMK37 MPC", index, nav_site))
    (site / "flasher.html").write_bytes(flasher)

    # licences and source
    (pkg / "Licenses").mkdir()
    for f in ("LICENSE.md", "THIRD_PARTY.md"):
        shutil.copy(ROOT / f, pkg / "Licenses" / f)
    (pkg / "Source").mkdir()
    subprocess.run(["git", "-C", str(ROOT), "archive", "--format=zip",
                    "--prefix=smk37-mpc-source-%s/" % a.version,
                    "-o", str(pkg / "Source" / ("smk37-mpc-source-%s.zip" % a.version)), "HEAD"], check=True)

    readme = (ROOT / "docs/package-readme.txt").read_text(encoding="utf-8")
    readme = readme.replace("@VERSION@", a.version).replace("@SITE@", a.site_url)
    write_text(pkg / "README.txt", readme, crlf=True, bom=True)

    # the zip, with the executable bit kept
    zip_path = out / zip_name
    if zip_path.exists():
        zip_path.unlink()
    subprocess.run(["zip", "-qr", str(zip_path), name], cwd=str(out), check=True)
    shutil.copy(zip_path, site / zip_name)
    print("package:", zip_path)
    print("site:   ", site)


if __name__ == "__main__":
    sys.exit(main())
