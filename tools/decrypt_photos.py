#!/usr/bin/env python3
"""Déchiffre les photos d'une carte SD MyCam (ENCRYPT_SD_PHOTOS=1, audit M4).

Usage :
    pip install cryptography
    python3 decrypt_photos.py <dossier photos de la carte SD> <dossier de sortie>
    (le secret de la caméra, DEVICE_SECRET de son config.h, est demandé de façon masquée)

Format d'un fichier .jpg.enc : b"MCE1" | IV (12 octets) | données | tag GCM (16 octets)
Clé AES-256 : SHA-256(b"mycam-sd-v1" + DEVICE_SECRET)
"""
import getpass
import hashlib
import sys
from pathlib import Path

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

MAGIC = b"MCE1"


def derive_key(device_secret: str) -> bytes:
    return hashlib.sha256(b"mycam-sd-v1" + device_secret.encode()).digest()


def decrypt_file(aes: AESGCM, source: Path) -> bytes:
    data = source.read_bytes()
    if not data.startswith(MAGIC) or len(data) < 4 + 12 + 16:
        raise ValueError("format inconnu")
    iv, payload = data[4:16], data[16:]
    return aes.decrypt(iv, payload, None)  # vérifie aussi l'intégrité (tag GCM)


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 1
    source_dir, output_dir = Path(sys.argv[1]), Path(sys.argv[2])
    output_dir.mkdir(parents=True, exist_ok=True)
    aes = AESGCM(derive_key(getpass.getpass("DEVICE_SECRET : ").strip()))

    ok = failed = 0
    for encrypted in sorted(source_dir.glob("*.jpg.enc")):
        try:
            (output_dir / encrypted.name.removesuffix(".enc")).write_bytes(decrypt_file(aes, encrypted))
            ok += 1
        except (InvalidTag, ValueError) as error:
            print(f"Ignoré {encrypted.name} : {error or 'secret incorrect ou fichier altéré'}")
            failed += 1
    print(f"{ok} photo(s) déchiffrée(s), {failed} en échec.")
    return 0 if failed == 0 else 2


if __name__ == "__main__":
    sys.exit(main())
