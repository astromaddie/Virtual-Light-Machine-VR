"""Read only the inputs we need from a checksum-verified source archive."""
from hashlib import sha256
from pathlib import Path
import shutil
import tarfile
import urllib.request


def collection(build, name, revision, digest, paths):
    build.mkdir(parents=True, exist_ok=True)
    archive = build / (name + ".tar.gz")
    if not archive.exists():
        url = f"https://codeload.github.com/jedeyesniv-art/{name}-Collection/tar.gz/{revision}"
        temp = archive.with_suffix(".part")
        with urllib.request.urlopen(url, timeout=120) as response, temp.open("wb") as dest:
            shutil.copyfileobj(response, dest)
        temp.replace(archive)
    if sha256(archive.read_bytes()).hexdigest() != digest:
        raise SystemExit(f"SHA-256 mismatch. Remove {archive} and retry.")
    with tarfile.open(archive) as source:
        for member in source:
            path = member.name.partition("/")[2]
            if member.isfile() and path in paths:
                yield path, source.extractfile(member).read()


def write(path, data):
    if isinstance(data, str):
        data = data.encode()
    if not path.exists() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
