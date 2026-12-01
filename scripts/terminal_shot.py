"""Run a command and render its real output and exit code to a PNG."""

import argparse
import re
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")
# Redacted before saving: email addresses, 64 hex character tokens and URLs.
SECRET = re.compile(r"[\w.+-]+@[\w-]+\.[\w.]+|\b[0-9a-fA-F]{64}\b|https?://\S+")
FONT = Path("C:/Windows/Fonts/consola.ttf")


def render(lines: list[str], output: Path, title: str) -> None:
    font = ImageFont.truetype(str(FONT), 15) if FONT.exists() else ImageFont.load_default()
    width = max([len(title)] + [len(line) for line in lines]) * 9 + 32
    height = (len(lines) + 2) * 19 + 24
    image = Image.new("RGB", (min(width, 2400), height), "#0f1419")
    draw = ImageDraw.Draw(image)
    draw.text((16, 12), title, font=font, fill="#7fb3d5")
    for row, line in enumerate(lines, start=2):
        y = 12 + row * 19
        draw.text((16, y), line, font=font, fill="#e6e6e6")
        for match in SECRET.finditer(line):
            x0 = draw.textlength(line[:match.start()], font=font) + 16
            x1 = draw.textlength(line[:match.end()], font=font) + 16
            draw.rectangle((x0, y, x1, y + 17), fill="#555555")
    image.save(output, optimize=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--tail", type=int, default=40, help="keep only the last N lines")
    parser.add_argument("--grep", help="keep only lines matching this regular expression")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    options = parser.parse_args()
    if not options.command:
        parser.error("give the command after --")
    command = options.command[1:] if options.command[0] == "--" else options.command
    done = subprocess.run(command, capture_output=True, text=True, errors="replace", check=False)
    lines = [ANSI.sub("", line).expandtabs(4).rstrip() for line in (done.stdout + done.stderr).splitlines()]
    if options.grep:
        lines = [line for line in lines if re.search(options.grep, line)]
    lines = lines[-options.tail:] + [f"exit code {done.returncode}"]
    render(lines, options.output, "$ " + " ".join(command))
    size = options.output.stat().st_size
    print(f"{options.output} {size} bytes exit={done.returncode}")
    return 0 if size < 500_000 else 1


if __name__ == "__main__":
    sys.exit(main())
