#!/usr/bin/env python3
"""Get the key datasets. Standard library only.

  python scripts/get_datasets.py --sample          tiny SYNTHETIC titles (pipeline test, NOT for the paper)
  python scripts/get_datasets.py --date 20261201   real enwiki + arwiki titles from a dated Wikimedia dump
"""
import argparse, gzip, hashlib, pathlib, random, shutil, urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[1] / "datasets"
URL = "https://dumps.wikimedia.org/{w}/{d}/{w}-{d}-all-titles-in-ns0.gz"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def write_lines(path, lines):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.writelines(x + "\n" for x in lines)


def sample(count=20000):
    rng = random.Random(1)
    for name, letters in (("en", "abcdefghijklmnopqrstuvwxyz"), ("ar", "ابتثجحخدذرزسشصضطظعغفقكلمنهوي")):
        titles = {}
        while len(titles) < count:
            words = ["".join(rng.choice(letters) for _ in range(rng.randint(2, 9)))
                     for _ in range(rng.randint(1, 4))]
            titles["_".join(words)] = None
        write_lines(ROOT / "sample" / f"{name}_titles.txt", titles)
    print("synthetic sample written to", ROOT / "sample")


def reservoir(gz_path, count, seed):
    """Uniform sample of `count` titles without loading the whole dump."""
    rng, res, seen = random.Random(seed), [], 0
    with gzip.open(gz_path, "rt", encoding="utf-8", errors="strict", newline="\n") as f:
        for line in f:
            t = line.rstrip("\r\n")
            if not t or t == "page_title":
                continue
            seen += 1
            if len(res) < count:
                res.append(t)
            else:
                j = rng.randrange(seen)
                if j < count:
                    res[j] = t
    return res, seen


def download(url, dest):
    if dest.exists():
        print("already downloaded:", dest.name)
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    print("downloading", url)
    req = urllib.request.Request(url, headers={"User-Agent": "Nexora-HashTables-CourseProject/1.0"})
    part = dest.with_name(dest.name + ".part")
    with urllib.request.urlopen(req, timeout=120) as r, open(part, "wb") as f:
        shutil.copyfileobj(r, f)
    part.replace(dest)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sample", action="store_true")
    ap.add_argument("--date", default="20261201", help="dump date YYYYMMDD")
    ap.add_argument("--count", type=int, default=1_200_000)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    if a.sample:
        return sample()
    sums = []
    for wiki, out in (("enwiki", "enwiki_titles.txt"), ("arwiki", "arwiki_titles.txt")):
        url = URL.format(w=wiki, d=a.date)
        raw = ROOT / "raw" / url.rsplit("/", 1)[1]
        download(url, raw)
        titles, seen = reservoir(raw, a.count, a.seed)
        titles = list(dict.fromkeys(titles))
        dest = ROOT / "processed" / out
        write_lines(dest, titles)
        print(f"{wiki}: {seen} titles in dump, kept {len(titles)}")
        sums += [f"{sha256(raw)}  raw/{raw.name}", f"{sha256(dest)}  processed/{out}"]
    write_lines(ROOT / "CHECKSUMS.sha256", sums)
    write_lines(ROOT / "SOURCES.md", [
        "# Datasets",
        f"Wikimedia dumps dated {a.date}: all-titles-in-ns0 (main namespace, includes redirects).",
        URL.format(w="enwiki", d=a.date), URL.format(w="arwiki", d=a.date),
        f"Preprocessing: header removed, reservoir sample of {a.count} titles (seed {a.seed}).",
        "Attribution: Wikipedia contributors, Wikimedia Foundation. License: CC BY-SA.",
    ])


if __name__ == "__main__":
    main()
