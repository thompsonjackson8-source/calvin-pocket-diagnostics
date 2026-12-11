"""Build Calvin's offline OBD-II database without modifying the application."""
import argparse
from pathlib import Path
import re
import sqlite3
import textwrap
import unicodedata
import urllib.request
import shutil

BASE = "https://raw.githubusercontent.com/Wal33D/dtc-database/"
def download(url, path):
    with urllib.request.urlopen(url, timeout=90) as response, path.open("wb") as out:
        shutil.copyfileobj(response, out)

def clean(s):
    return " ".join(unicodedata.normalize("NFKD", s).encode("ascii", "replace").decode().split())

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=Path("CalvinData"))
    parser.add_argument("--ref", default="main", help="Upstream branch, tag or commit")
    args = parser.parse_args()
    folder = args.output
    folder.mkdir(parents=True, exist_ok=True)
    base = BASE + args.ref + "/"
    db = folder / "dtc_codes.db"
    download(base + "LICENSE", folder / "LICENSE-upstream.txt")
    download(base + "data/dtc_codes.db", db)
    (folder / "SOURCE.txt").write_text(base + "data/dtc_codes.db\n", encoding="utf-8")
    with sqlite3.connect(db.resolve().as_uri() + "?mode=ro", uri=True) as con:
        rows = con.execute("SELECT code, manufacturer, description FROM dtc_definitions WHERE locale='en' ORDER BY code, CASE WHEN manufacturer='GENERIC' THEN 0 ELSE 1 END, manufacturer").fetchall()
    valid = [(c,m,d) for c,m,d in rows if c and re.fullmatch(r"[PBCU][0-3][0-9A-F]{3}", c) and m and d]
    if len(valid) < 1000 or not any(c == "P0300" and m == "GENERIC" for c,m,d in valid):
        raise SystemExit("Unexpected database contents; output unchanged.")
    target = folder / "calvin_obd3.bin"
    temp = target.with_suffix(".tmp")
    with temp.open("wb") as out:
        for code, make, description in valid:
            text = "\n".join(textwrap.wrap(clean(make), 19) + textwrap.wrap(clean(description), 19))
            payload = text.encode("ascii")
            if len(payload) >= 762:
                payload = payload[:757] + b" ..."
            out.write(code.encode("ascii") + b"\0" + payload.ljust(762, b"\0"))
    if temp.stat().st_size != len(valid) * 768:
        raise RuntimeError("Invalid output size")
    temp.replace(target)
    print(f"Imported {len(valid):,} definitions to {target}")
    print("Keep LICENSE-upstream.txt and SOURCE.txt with the generated database.")

if __name__ == "__main__":
    main()
