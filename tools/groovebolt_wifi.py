"""Send the controller's Wi-Fi setup command over USB without putting a password in shell history."""

import argparse
import getpass
import time

from tab5serial import open_port


def main():
    parser = argparse.ArgumentParser(description="Set home Wi-Fi on Groovebolt's Home screen")
    parser.add_argument("--port", required=True)
    args = parser.parse_args()
    ssid = input("Home Wi-Fi name (2.4 GHz): ")
    password = getpass.getpass("Password: ")
    if not ssid or len(ssid.encode()) > 32 or "|" in ssid or len(password.encode()) > 64:
        parser.error("Use a 1–32 byte SSID without | and a password up to 64 bytes.")
    with open_port(args.port) as port:
        port.reset_input_buffer()
        port.write(f"W {ssid}|{password}\n".encode())
        port.flush()
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            line = port.readline()
            if line.startswith(b"[wifi] OK"):
                print("Connected. Wait for Home Wi-Fi saved on the tablet.")
                return
            if line.startswith(b"[wifi] ERR"):
                break
    raise SystemExit("Not confirmed. Check the tablet is on Home, network details and the USB port.")


if __name__ == "__main__":
    main()
