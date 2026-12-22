"""Block common privacy mistakes without echoing matched data into logs."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

IDENTITY = b"GigiRadar Firmware <firmware@gigiradar.invalid>"
FONT = "29160a80ff49ddcab2c97711247e08b1fab27a484a329ce8b813d820dc559031"
FILES = re.compile(
    r"(?:\.github/workflows/release\.yml|\.githooks/pre-(?:commit|push)|\.gitignore|"
    r"AGENTS\.md|README\.md|Makefile|platformio\.ini|GigiRadar-Aero\.svg|"
    r"fonts/Nunito-OFL\.txt|lib/stb/stb_image\.h|fonts/Inter(?:-OFL\.txt|\.ttf)|lib/lodepng/lodepng\.(?:cpp|h)|"
    r"(?:src|scripts|tests|simulator)/[A-Za-z0-9_-]+\.(?:cpp|h|sh|py|cjs|html))"
)
PATTERNS = {
    "private key": rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----",
    "local path": rb"/home[/][^/\s]+/|/(?:Users|private/(?:tmp|var)|Volumes)/[^/\s]+/|[A-Z]:[\\/]Users[\\/]|/dev/(?:cu\.|tty(?:USB|ACM))",
    "hardware address": rb"(?<![a-f0-9])(?:[a-f0-9]{2}:){5}[a-f0-9]{2}(?![a-f0-9])",
    "access token": rb"(?:gh[pousr]_|github_pat_|AKIA|xox[baprs]-|sk-proj-)[a-zA-Z0-9_-]{16,}",
    "embedded credential": rb"(?:ssid|api[_-]?key|token|password|passphrase|secret)\s*[:=]\s*['\"][^'\"\n]{3,}['\"]",
    "URL credentials": rb"https?://[^/\s]+:[^/\s]+@",
    "personal email": rb"[\w.+-]+@[a-z0-9-]+(?:\.[a-z]{2,})+",
    "private address": rb"(?<![\d.])(?:10|192\.168|172\.(?:1[6-9]|2[0-9]|3[01]))\.(?:[0-9]{1,3}\.){1,2}[0-9]{1,3}(?![\d.])",
}
PATTERNS = {name: re.compile(value, re.I) for name, value in PATTERNS.items()}


def git(*args):
    return subprocess.check_output(["git", *args])


def require(ok, reason):
    if not ok:
        raise SystemExit("Privacy check blocked publication. Review " + reason + ".")


def scan(data, label):
    data = data.replace(IDENTITY.split(b"<")[1][:-1], b"")
    if label == "release image":
        require(str(Path.home()).encode() + b"/" not in data, "build host home path")
        # Newlib ships precompiled with the upstream Espressif CI paths in its
        # assertion messages. These are identical across all downstream builds.
        data = re.sub(rb"/Users[/][^/]+/\.gitlab-runner/builds/[A-Za-z0-9]+/1/idf/crosstool-NG/\.build/xtensa-esp32s3-elf/src/newlib/", b"newlib/", data)
        # Public certificate authority contact in the fixed ESP-IDF root bundle.
        data = data.replace(b"info" + b"@e-szigno.hu", b"")
        # mbedTLS includes NUL-terminated PEM boundary strings in the parser.
        # A boundary followed by key data must still fail the check.
        data = re.sub(rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----\x00", b"", data)
    if label == "tests/ota_config.cpp":
        data = data.replace(b"https://a:" + b"b@host/file", b"")
        # Only the synthetic, reviewed validation fixtures are exempt.
        for group in (b"192.168."+b"1.2", b"192.168."+b"0.1", b"10."+b"1.2.3", b"172.31."+b"0.4",
                      b"10."+b"256.0.1", b"10."+b"00.0.1", b"10."+b"0.1", b"10."+b"1.1.2"):
            data = data.replace(group, b"")
    for kind, pattern in PATTERNS.items():
        require(not pattern.search(data), kind + " in " + label)


def image(path):
    data = path.read_bytes()
    if path.suffix == ".ota":
        require(data.startswith(b"GigiRadar-S3-v1\0"), "OTA target")
        require(data[24:56] == hashlib.sha256(data[128:]).digest(), "OTA digest")
        data = data[128:]
    require(1024 <= len(data) <= 0x640000 and data[0] == 0xe9 and data[12:14] == b"\x09\x00", "image target or size")
    version = re.search(rb"#define GIGI_BUILD ([1-9][0-9]*)", Path("src/version.h").read_bytes())[1]
    require(b"GigiRadar-S3:" + version + b"\0" in data, "image build number")
    scan(data, "release image")


def tree(rev):
    if rev:
        meta = git("show", "-s", "--format=%an <%ae>%n%cn <%ce>%n%B", rev)
        lines = meta.splitlines()
        require(lines[:2] == [IDENTITY, IDENTITY], "author and committer identity")
        scan(meta, "commit message")
        records = git("ls-tree", "-r", "-z", rev)
    else:
        for field in ("GIT_AUTHOR_IDENT", "GIT_COMMITTER_IDENT"):
            require(git("var", field).rsplit(b" ", 2)[0] == IDENTITY, "local Git identity")
        records = git("ls-files", "-s", "-z")
    for record in records.split(b"\0"):
        if not record:
            continue
        entry, raw = record.split(b"\t", 1)
        mode, role, sha = entry.split()
        name = raw.decode("utf8")
        require(mode in (b"100644", b"100755") and FILES.fullmatch(name), "file list or file type")
        blob = git("cat-file", "blob", (sha if rev else role).decode())
        if name == "fonts/Inter.ttf":
            require(hashlib.sha256(blob).hexdigest() == FONT, "font provenance")
        else:
            if name=="lib/stb/stb_image.h":
                require(hashlib.sha256(blob).hexdigest()=="dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020", "JPEG decoder provenance")
            require(b"\x00" not in blob, "binary content")
            scan(blob, name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--commit")
    group.add_argument("--ref")
    group.add_argument("--image", type=Path)
    args = parser.parse_args()
    if args.image:
        image(args.image)
    elif args.ref:
        require(re.fullmatch(r"refs/(?:heads/[\w./-]+|tags/v[1-9][0-9]*)", args.ref), "outgoing ref name")
        scan(args.ref.encode(), "outgoing ref name")
    else:
        tree(args.commit)
    print("Privacy checks passed")
