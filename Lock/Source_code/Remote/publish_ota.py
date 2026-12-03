"""Prepare a signed Xinyu LOCK update for relay.py --ota-dir."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--key", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--openssl", default="openssl")
    args = parser.parse_args()

    image = args.image.read_bytes()
    if len(image) < 288 or len(image) > 0x400000 or image[0] != 0xe9:
        parser.error("Expected a LOCK ESP32 application image of at most 4 MiB.")
    desc = image[32:288]
    if struct.unpack_from("<I", desc)[0] != 0xabcd5432 or desc[48:80].split(b"\0", 1)[0] != b"LOCK":
        parser.error("Image does not belong to the LOCK firmware project.")
    version = desc[16:48].split(b"\0", 1)[0].decode("ascii")
    if not re.fullmatch(r"[0-9]{1,5}(\.[0-9]{1,5}){2}", version):
        parser.error("Image project version must be numeric, e.g. 1.2.1.")

    args.output.mkdir(parents=True, exist_ok=True)
    signed = f"{version} {hashlib.sha256(image).hexdigest()}\n".encode("ascii")
    with tempfile.TemporaryDirectory(dir=args.output) as directory:
        stage = Path(directory)
        digest_file = stage / "signed.txt"
        digest_file.write_bytes(signed)
        signature = subprocess.check_output(
            [args.openssl, "dgst", "-sha256", "-sign", str(args.key), str(digest_file)])
        if not 8 <= len(signature) <= 80 or signature[0] != 0x30:
            parser.error("Expected a DER ECDSA signature from a P-256 key.")
        (stage / "LOCK.bin").write_bytes(image)
        (stage / "manifest.txt").write_bytes(signed.rstrip(b"\n") + b" " + signature.hex().encode("ascii") + b"\n")
        (stage / "LOCK.bin").replace(args.output / "LOCK.bin")
        (stage / "manifest.txt").replace(args.output / "manifest.txt")
    print(f"Signed LOCK firmware {version}: {args.output}")


if __name__ == "__main__":
    main()
