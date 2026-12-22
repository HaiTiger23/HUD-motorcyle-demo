#!/usr/bin/env python3
"""Screenshots of the HUD with sample data. Needs the test build on the board:
    pio run -e ui-test -t upload
    python tools/ui_shots.py OUTPUT_DIR [screen ...]
Writes raw NAME.565 files and NAME.txt (touch map); --png converts them (needs Pillow)."""
import base64, glob, pathlib, sys, time

SCREENS = ("clock classic ride inbox detail delete popup call music maphome listening results preview stop nav dock "
           "ancsnav ai aihold qs info pin lock pairing "
           "menu menu2 weather remind vehicle alarm alarmedit ring find camera youtube").split()


def capture(folder, names):
    import serial
    port = serial.Serial(glob.glob("/dev/cu.usbmodem*")[0], 115200, timeout=0.2)
    waiting, tries = list(names), {}
    while waiting:
        name = waiting.pop(0)
        port.reset_input_buffer()
        # slideN130: the panel's own memory, 130 px into the slide to the next page
        slide = name.startswith("slide")
        port.write((f"SLIDE {name[5]} {name[6:]}\n" if slide else f"SHOT {name}\n").encode())
        rows, notes, until = {}, [], time.time() + 8
        while time.time() < until:
            line = port.readline().decode(errors="replace").strip()
            if line.startswith("PX "):
                try:
                    _, y, data = line.split(" ", 2)
                    rows[int(y)] = base64.b64decode(data)
                except ValueError:
                    pass                    # USB dropped part of the line; the shot is retried
            elif line.startswith(("HIT ", "TARGET ")):
                notes.append(line)
            elif line == "SHOT END":
                break
        complete = len(rows) == 240 and all(len(row) == 640 for row in rows.values())
        print(name, "ok" if complete else f"INCOMPLETE ({len(rows)} rows)", flush=True)
        if not complete:
            tries[name] = tries.get(name, 0) + 1
            if tries[name] < 4:
                waiting.append(name)
        else:
            (folder / f"{name}.565").write_bytes(b"".join(rows[y] for y in range(240)))
            (folder / f"{name}.txt").write_text("\n".join(notes))


def convert(folder):
    from PIL import Image
    for raw in sorted(folder.glob("*.565")):
        data = raw.read_bytes()
        rgb = bytearray()
        for i in range(0, len(data), 2):
            value = data[i] << 8 | data[i + 1]
            rgb += bytes(((value >> 11) * 255 // 31, (value >> 5 & 63) * 255 // 63, (value & 31) * 255 // 31))
        Image.frombytes("RGB", (320, 240), bytes(rgb)).resize((640, 480), Image.NEAREST).save(raw.with_suffix(".png"))


if __name__ == "__main__":
    output = pathlib.Path(sys.argv[1])
    output.mkdir(parents=True, exist_ok=True)
    if "--png" in sys.argv:
        convert(output)
    else:
        capture(output, sys.argv[2:] or SCREENS)
