#!/usr/bin/env python3
"""Prépare une caméra MyCam à offrir : identité + Wi-Fi du foyer écrits dans sa NVS, étiquette avec QR codes.

Le firmware est le même pour toutes les caméras ; ce script écrit ce qui est propre à UNE caméra dans
sa partition NVS (0x9000) :
  - espace « mycam »    : device_id, device_secret, ap_password, api_host, api_port
  - espace « wifi_cfg » : ssid, pass (facultatif : sans Wi-Fi, la caméra ouvrira son portail de configuration)

Usage (caméra branchée en mode programmation, firmware déjà flashé) :
    pip install -r tools/requirements.txt
    python3 tools/prepare_camera.py --identity camera-3.json --port /dev/ttyUSB0 \\
        --wifi-ssid "Livebox-1234" [--app-url https://app.mycam.cleanascode.fr] [--assigned]

    --identity : fichier JSON produit par `npm run -s device:provision` (dépôt mycam-api)
    --wifi-ssid : Wi-Fi du proche ; le mot de passe est demandé de façon masquée
    --assigned : la caméra a été associée au compte du proche (`device:assign`) : pas de QR d'appairage
    --dry-run  : génère nvs.bin et l'étiquette sans rien flasher (nécessite --mac)

Sorties : label-camera-<n>.png (à imprimer). Les fichiers intermédiaires contenant des secrets sont effacés.
"""
from __future__ import annotations

import argparse
import csv
import getpass
import json
import re
import subprocess
import sys
import tempfile
import dataclasses
from dataclasses import dataclass
from pathlib import Path

NVS_OFFSET = "0x9000"
NVS_SIZE = "0x5000"  # partition « nvs » de min_spiffs.csv
DEFAULT_APP_URL = "https://app.mycam.cleanascode.fr"


@dataclass(frozen=True)
class Identity:
    camera_id: int
    device_id: str
    device_secret: str
    pairing_code: str
    ap_password: str
    api_host: str
    api_port: int

    @staticmethod
    def load(path: Path) -> "Identity":
        data = json.loads(path.read_text(encoding="utf-8"))
        return Identity(
            camera_id=int(data["cameraId"]),
            device_id=data["deviceId"],
            device_secret=data["deviceSecret"],
            pairing_code=data["pairingCode"],
            ap_password=data["apPassword"],
            api_host=data["apiHost"],
            api_port=int(data["apiPort"]),
        )


# --- Caméra -----------------------------------------------------------------------------------------


def esptool(port: str, *args: str) -> str:
    command = [sys.executable, "-m", "esptool", "--port", port, *args]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        sys.exit(f"esptool a échoué ({' '.join(args)}) :\n{result.stdout}\n{result.stderr}")
    return result.stdout


def read_mac(port: str) -> str:
    match = re.search(r"MAC:\s*([0-9a-fA-F:]{17})", esptool(port, "read-mac"))
    if not match:
        sys.exit("Adresse MAC introuvable dans la réponse d'esptool.")
    return match.group(1).upper()


def config_ap_name(mac: str) -> str:
    """Même calcul que configApName() dans le firmware."""
    return "ESP32-CAM-" + mac.replace(":", "")[-6:]


# --- NVS --------------------------------------------------------------------------------------------


def nvs_rows(identity: Identity, wifi_ssid: str | None, wifi_password: str) -> list[list[str]]:
    rows = [
        ["key", "type", "encoding", "value"],
        ["mycam", "namespace", "", ""],
        ["device_id", "data", "string", identity.device_id],
        ["device_secret", "data", "string", identity.device_secret],
        ["ap_password", "data", "string", identity.ap_password],
        ["api_host", "data", "string", identity.api_host],
        ["api_port", "data", "u16", str(identity.api_port)],
    ]
    if wifi_ssid:
        rows += [
            ["wifi_cfg", "namespace", "", ""],
            ["ssid", "data", "string", wifi_ssid],
            ["pass", "data", "string", wifi_password],
        ]
    return rows


def build_nvs_image(rows: list[list[str]], workdir: Path) -> Path:
    csv_path, bin_path = workdir / "nvs.csv", workdir / "nvs.bin"
    with csv_path.open("w", newline="", encoding="utf-8") as handle:
        csv.writer(handle).writerows(rows)
    command = [sys.executable, "-m", "esp_idf_nvs_partition_gen", "generate", str(csv_path), str(bin_path), NVS_SIZE]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode != 0 or not bin_path.exists():
        sys.exit(f"Génération de la NVS impossible :\n{result.stdout}\n{result.stderr}")
    return bin_path


# --- Étiquette --------------------------------------------------------------------------------------


def wifi_qr_payload(ssid: str, password: str) -> str:
    """Format reconnu nativement par l'appareil photo d'iOS et d'Android."""

    def escape(value: str) -> str:
        return re.sub(r'([\\;,:"])', r"\\\1", value)

    return f"WIFI:T:WPA;S:{escape(ssid)};P:{escape(password)};;"


def render_label(identity: Identity, ap_name: str, app_url: str, assigned: bool, output: Path) -> None:
    import qrcode
    from PIL import Image, ImageDraw, ImageFont

    def qr_image(payload: str) -> Image.Image:
        return qrcode.make(payload, box_size=8, border=2).get_image().convert("RGB").resize((320, 320))

    def font(size: int) -> ImageFont.ImageFont:
        for name in ("DejaVuSans-Bold.ttf", "Arial Bold.ttf", "arialbd.ttf"):
            try:
                return ImageFont.truetype(name, size)
            except OSError:
                continue
        return ImageFont.load_default()

    brown, brick, soft = "#47241d", "#82453c", "#7a5a52"
    width, margin = 640, 24
    qr_size = 200
    sections_height = 330 + qr_size + (qr_size + 120 if not assigned else 0)
    label = Image.new("RGB", (width, sections_height), "white")
    draw = ImageDraw.Draw(label)

    y = 18
    draw.text((margin, y), f"MyCam — caméra n°{identity.camera_id}", fill=brown, font=font(28))
    y += 52

    # Connexion au Wi-Fi : le bouton WPS de la box d'abord, sans téléphone ni mot de passe.
    draw.text((margin, y), "Connecter la caméra au Wi-Fi", fill=brown, font=font(22))
    y += 36
    steps = (
        "1. Branchez la caméra : sa petite LED rouge clignote.",
        "2. Dans les 2 minutes, appuyez sur le bouton WPS",
        "    de votre box (souvent marqué « WPS » ou ⇅).",
        "3. Une minute plus tard, la caméra est « En ligne »",
        "    dans l'application MyCam.",
    )
    for line in steps:
        draw.text((margin, y), line, fill=brown, font=font(18))
        y += 26
    y += 18

    # Secours : box sans bouton WPS → portail de configuration (point d'accès de la caméra).
    draw.text((margin, y), "Box sans bouton WPS ? Après 2 minutes :", fill=brick, font=font(18))
    y += 32
    label.paste(qr_image(wifi_qr_payload(ap_name, identity.ap_password)).resize((qr_size, qr_size)), (margin, y))
    text_x = margin + qr_size + 18
    for offset, line in enumerate(
        (
            "Scannez avec l'appareil",
            "photo du téléphone, puis",
            "choisissez votre box.",
            "",
            f"Wi-Fi : {ap_name}",
            f"Mot de passe : {identity.ap_password}",
        )
    ):
        draw.text((text_x, y + 10 + offset * 26), line, fill=soft if offset < 3 else brick, font=font(16))
    y += qr_size + 24

    if not assigned:
        pairing_url = f"{app_url.rstrip('/')}/add-camera?code={identity.pairing_code}"
        draw.text((margin, y), "Ajouter la caméra dans l'application", fill=brown, font=font(20))
        y += 34
        label.paste(qr_image(pairing_url).resize((qr_size, qr_size)), (margin, y))
        draw.text((text_x, y + 10), "Scannez : le code est", fill=soft, font=font(16))
        draw.text((text_x, y + 36), "rempli tout seul.", fill=soft, font=font(16))
        draw.text((text_x, y + 88), identity.pairing_code, fill=brown, font=font(20))
        y += qr_size + 24

    label = label.crop((0, 0, width, y))

    label.save(output)


# --- Programme --------------------------------------------------------------------------------------


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--identity", type=Path, required=True)
    parser.add_argument("--port", help="port série de la caméra, ex. /dev/ttyUSB0")
    parser.add_argument("--wifi-ssid", help="Wi-Fi du foyer (sinon : bouton WPS de la box, puis portail)")
    parser.add_argument("--app-url", default=DEFAULT_APP_URL)
    parser.add_argument(
        "--api-host",
        help="DEV : remplace l'hôte de l'API (ex. IP du PC sur le réseau local, avec le firmware esp32cam-lan)",
    )
    parser.add_argument("--api-port", type=int, help="DEV : remplace le port de l'API (ex. 3000)")
    parser.add_argument("--assigned", action="store_true", help="caméra déjà associée via device:assign")
    parser.add_argument("--mac", help="adresse MAC (évite de la lire sur la caméra)")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--output-dir", type=Path, default=Path("."))
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    if not args.dry_run and not args.port:
        sys.exit("--port est obligatoire (ou --dry-run).")
    if args.dry_run and not args.mac:
        sys.exit("--dry-run nécessite --mac.")

    identity = Identity.load(args.identity)
    if args.api_host or args.api_port:
        identity = dataclasses.replace(
            identity, api_host=args.api_host or identity.api_host, api_port=args.api_port or identity.api_port
        )
        print(f"⚠️  API remplacée (développement) : {identity.api_host}:{identity.api_port}")
    wifi_password = getpass.getpass(f"Mot de passe du Wi-Fi « {args.wifi_ssid} » : ") if args.wifi_ssid else ""
    if args.wifi_ssid and not (8 <= len(wifi_password) <= 63):
        sys.exit("Mot de passe Wi-Fi invalide (8 à 63 caractères).")

    mac = (args.mac or read_mac(args.port)).upper()
    ap_name = config_ap_name(mac)

    with tempfile.TemporaryDirectory(prefix="mycam-nvs-") as workdir:
        image = build_nvs_image(nvs_rows(identity, args.wifi_ssid, wifi_password), Path(workdir))
        if args.dry_run:
            print(f"[dry-run] NVS générée ({image.stat().st_size} octets), non flashée.")
        else:
            esptool(args.port, "write-flash", NVS_OFFSET, str(image))
            print(f"NVS écrite sur la caméra ({args.port}).")

    args.output_dir.mkdir(parents=True, exist_ok=True)
    label_path = args.output_dir / f"label-camera-{identity.camera_id}.png"
    render_label(identity, ap_name, args.app_url, args.assigned, label_path)

    print(f"Étiquette : {label_path}")
    print(f"Wi-Fi de configuration : {ap_name}")
    if not args.wifi_ssid:
        print("Aucun Wi-Fi écrit : la caméra ouvrira son portail de configuration au premier démarrage.")
    print(f"⚠️  Supprime {args.identity} : il contient le secret de la caméra.")


if __name__ == "__main__":
    main()
