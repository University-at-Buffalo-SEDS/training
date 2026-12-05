"""Pick the ST-Link to flash with when several are attached.

Shared by the SEDS firmware repositories' build.py (one identical copy next to
each build.py). Order of preference:

1. an explicit serial (--stlink-serial, or SEDS_STLINK_SERIAL);
2. the only attached ST-Link;
3. the only ST-Link whose target is this repository's MCU (its STM32 device
   ID, read without resetting the target);
4. among several with that MCU, the one running this repository's firmware:
   its flash is compared with distinctive strings (log messages, source names)
   from the image about to be written, which survive version changes;
5. otherwise a warning that the board was not detected, and the user picks
   from every attached ST-Link by number (no terminal: an error naming
   --stlink-serial; a single ST-Link is then used with the warning).

detect() is the non-interactive part, for UIs that offer the choice
themselves (Detection.probes, .chosen, .warning).

Everything here reads only: hot-plug connections, no reset, no erase.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

ANSI = re.compile(r"\x1b\[[0-9;]*m")
SCORE_BYTES = 256 * 1024     # flash compared per probe
MIN_STRING = 12              # printable run length that counts as a string
MAX_STRINGS = 64


class StlinkError(RuntimeError):
    pass


@dataclass
class Probe:
    serial: str
    board: str = ""
    firmware: str = ""
    device_id: Optional[int] = None
    device_name: str = ""
    score: Optional[int] = None
    notes: list[str] = field(default_factory=list)

    def label(self) -> str:
        dev = (f"STM32 0x{self.device_id:03x} {self.device_name}".strip()
               if self.device_id is not None else "no target answered")
        bits = [self.serial, self.board or "ST-Link", dev]
        if self.score is not None:
            bits.append(f"firmware match {self.score}")
        return " · ".join(b for b in bits if b)


def _run(cmd: list[str], timeout: float = 30.0) -> str:
    try:
        out = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise StlinkError(f"{Path(cmd[0]).name} failed: {e}") from e
    return ANSI.sub("", out.stdout + out.stderr)


def list_probes(exe: str) -> list[Probe]:
    """Attached ST-Links (STM32_Programmer_CLI -l st-link)."""
    text = _run([exe, "-l", "st-link"])
    probes: list[Probe] = []
    for block in re.split(r"ST-?Link Probe\s+\d+\s*:", text)[1:]:
        sn = re.search(r"ST-?LINK SN\s*:\s*(\S+)", block, re.I)
        if not sn:
            continue
        board = re.search(r"Board Name\s*:\s*(.+)", block, re.I)
        fw = re.search(r"ST-?LINK FW\s*:\s*(\S+)", block, re.I)
        probes.append(Probe(sn.group(1), board.group(1).strip() if board else "",
                            fw.group(1) if fw else ""))
    return probes


def read_device(exe: str, probe: Probe) -> None:
    """The target's STM32 device ID and name (hot-plug: no reset)."""
    text = _run([exe, "-c", "port=SWD", f"sn={probe.serial}", "mode=HOTPLUG"])
    dev = re.search(r"Device ID\s*:\s*(0x[0-9a-fA-F]+)", text)
    name = re.search(r"Device name\s*:\s*(.+)", text)
    probe.device_id = int(dev.group(1), 16) if dev else None
    probe.device_name = name.group(1).strip() if name else ""


def image_strings(image: bytes, limit: int = MAX_STRINGS) -> list[bytes]:
    """Distinctive printable strings of a firmware image (longest first)."""
    runs = set(re.findall(rb"[\x20-\x7e]{%d,}" % MIN_STRING, image))
    # Strings of only one repeated character or hex digits are not distinctive.
    good = [r for r in runs if len(set(r)) > 4 and not re.fullmatch(rb"[0-9A-Fa-f ]+", r)]
    return sorted(good, key=len, reverse=True)[:limit]


def read_flash(exe: str, probe: Probe, addr: int, size: int) -> bytes:
    with tempfile.TemporaryDirectory() as d:
        out = Path(d) / "dump.bin"
        _run([exe, "-c", "port=SWD", f"sn={probe.serial}", "mode=HOTPLUG",
              "-u", f"0x{addr:08x}", f"0x{size:x}", str(out)], timeout=120.0)
        return out.read_bytes() if out.exists() else b""


def score_firmware(dump: bytes, strings: list[bytes]) -> int:
    return sum(1 for s in strings if s in dump)


@dataclass
class Detection:
    """What detect() found: the probe it is confident is this board (None if
    none), every attached probe, and a warning when the board was not found."""
    chosen: Optional[Probe]
    probes: list[Probe]
    reason: str = ""
    warning: str = ""

    @property
    def confident(self) -> bool:
        return self.chosen is not None and not self.warning


def detect(exe: Optional[str], expected_id: Optional[int], image: Optional[Path] = None,
           image_addr: int = 0x08000000, board: str = "this board") -> Detection:
    """Find this board's ST-Link without asking: the only probe whose target is
    this MCU, else among several the one running this firmware (when an image
    is given). Read only: hot-plug connections, no reset, no erase."""
    if not exe:
        return Detection(None, [], warning="STM32_Programmer_CLI not found: cannot tell the ST-Links apart")
    probes = list_probes(exe)
    if not probes:
        return Detection(None, [], warning="No ST-Link detected")
    for p in probes:
        try:
            read_device(exe, p)
        except StlinkError as e:
            p.notes.append(str(e))
    want = f"STM32 0x{expected_id:03x}" if expected_id is not None else "its MCU"
    matching = [p for p in probes if expected_id is not None and p.device_id == expected_id]
    if len(matching) == 1:
        return Detection(matching[0], probes, f"the only ST-Link on a {want}")
    if len(matching) > 1 and image is not None and Path(image).exists():
        data = Path(image).read_bytes()
        strings = image_strings(data)
        if strings:
            size = min(len(data), SCORE_BYTES)
            for p in matching:
                try:
                    p.score = score_firmware(read_flash(exe, p, image_addr, size), strings)
                except StlinkError as e:
                    p.notes.append(str(e))
            ranked = sorted(matching, key=lambda p: p.score or 0, reverse=True)
            best, second = ranked[0].score or 0, ranked[1].score or 0
            if best >= 3 and best >= 2 * max(second, 1):
                return Detection(ranked[0], probes, "it runs this repository's firmware")
        return Detection(None, probes, warning=f"{len(matching)} ST-Links are on a {want} and none clearly runs "
                                               f"{board}'s firmware")
    return Detection(None, probes, warning=f"{board} ({want}) was not detected on any attached ST-Link")


def choose(exe: Optional[str], expected_id: Optional[int], image: Optional[Path], image_addr: int,
           explicit: Optional[str] = None, say: Callable[[str, str], None] = lambda k, m: None,
           ask: Optional[Callable[[str], str]] = None, interactive: Optional[bool] = None,
           board: str = "this board") -> Optional[str]:
    """The serial to use: explicit, else the detected board, else the user picks
    from every attached ST-Link (with a warning). None: let the tool use its
    default (no ST-Link listed, or no STM32_Programmer_CLI to look with)."""
    explicit = explicit or os.environ.get("SEDS_STLINK_SERIAL") or None
    if explicit:
        say("info", f"ST-Link {explicit} (chosen explicitly)")
        return explicit
    det = detect(exe, expected_id, image, image_addr, board)
    if det.confident:
        if len(det.probes) > 1:
            say("info", f"Several ST-Links: using {det.chosen.label()} ({det.reason})")
        return det.chosen.serial
    if not det.probes:
        return None
    say("warn", f"{det.warning}.")
    interactive = sys.stdin.isatty() if interactive is None else interactive
    lines = "\n".join(f"  {i + 1}) {p.label()}" for i, p in enumerate(det.probes))
    if not interactive:
        if len(det.probes) == 1:
            say("warn", f"Using the only ST-Link anyway: {det.probes[0].label()}")
            return det.probes[0].serial
        raise StlinkError(f"{det.warning}. Attached:\n{lines}\nPass --stlink-serial <SN> (or set SEDS_STLINK_SERIAL).")
    ask = ask or input
    print(f"ST-Links attached:\n{lines}", flush=True)
    while True:
        reply = ask(f"Use which one? [1-{len(det.probes)}, Enter cancels]: ").strip()
        if not reply:
            raise StlinkError("No ST-Link chosen.")
        if reply.isdigit() and 1 <= int(reply) <= len(det.probes):
            chosen = det.probes[int(reply) - 1]
            say("warn" if expected_id is not None and chosen.device_id != expected_id else "info",
                f"ST-Link {chosen.label()} (chosen)")
            return chosen.serial
        print(f"Type a number from 1 to {len(det.probes)}.", flush=True)


def find_cli(explicit: Optional[str] = None) -> Optional[str]:
    """STM32_Programmer_CLI: explicit, $STM32_PROGRAMMER_CLI, PATH, then the
    usual STM32CubeCLT / STM32CubeProgrammer install folders."""
    import glob
    import shutil
    for cand in (explicit, os.environ.get("STM32_PROGRAMMER_CLI"),
                 shutil.which("STM32_Programmer_CLI"), shutil.which("STM32ProgrammerCLI")):
        if cand:
            return cand
    patterns = ["/opt/ST/STM32CubeCLT*/STM32CubeProgrammer/bin/STM32_Programmer_CLI",
                "/Applications/STMicroelectronics/STM32Cube/STM32CubeProgrammer/STM32CubeProgrammer.app/"
                "Contents/MacOs/bin/STM32_Programmer_CLI",
                os.path.expanduser("~/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI"),
                "C:/ST/STM32CubeCLT*/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe",
                "C:/Program Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe"]
    for pattern in patterns:
        hits = sorted(glob.glob(pattern), reverse=True)
        if hits:
            return hits[0]
    return None
