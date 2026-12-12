#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
"""Make a one-file flashing page: make_flasher.py <CI artifact dir> <out.html>."""
import base64, hashlib, json, pathlib, re, sys

root = pathlib.Path(__file__).resolve().parent.parent
artifact, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
sha = lambda data: hashlib.sha256(data).hexdigest()

def package(data, **fields):
    return dict(schema=1, model="pro", family=8, sha256=sha(data), bytes=len(data),
                data=base64.b64encode(data).decode(), **fields)

version = (root / "app/version.h").read_text()
product = re.search(r'FM1_UPDATE_PRODUCT_PRO "([^"]+)"', version)[1]
build = json.loads(next(artifact.rglob("build-identity.json")).read_text("utf-8-sig"))
ours = next(artifact.rglob("SMK37_PRO_OPEN.fwsc")).read_bytes()
stock = (root / "sdk/firmware/SMK37-Pro-V16.fwsc").read_bytes()
if sha(stock) != "2d98ce72530e71d617384963423820536f094501299e2cfec0a8d3c3fb6bcfb0":
    sys.exit("The stock V16 file differs from the vendor download.")
packages = {
    "open": package(ours, product=product, build_id=build["build_id"],
                    loader_sha256=sha((root / "sdk/tools/pack/ota.bin").read_bytes())),
    "stock": package(stock, kind="stock", product="SMK-37 Pro_016", build_id=sha(stock),
                     loader_sha256="ef1f2db89b011fa53e71df363f0122de0ea896618c53fb53e8da676322004541"),
}
page = (root / "tools/flasher.html").read_text("utf-8")
page = page.replace("/*WEBUPDATE*/", (root / "sdk/WebUpdate.js").read_text("utf-8"))
page = page.replace("/*PACKAGES*/", json.dumps(packages))
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(page, "utf-8")
print(out.name, out.stat().st_size, "bytes,", "open", packages["open"]["sha256"][:12])
