"""Host tests for the supplied training codec and detector."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class CompactFormatTests(unittest.TestCase):
    def test_supplied_components(self):
        cases = {
            "codec": [
                "tests/test_compact_record.c",
                "Core/Src/compact_record.c",
                "Core/Src/records.c",
                "Core/Src/usb_protocol.c",
            ],
            "detector": ["tests/test_launch_detector.c", "Core/Src/launch_detector.c"],
        }
        with tempfile.TemporaryDirectory() as tmp:
            for name, sources in cases.items():
                with self.subTest(name=name):
                    executable = Path(tmp) / name
                    subprocess.run(
                        [
                            "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-ICore/Inc", *sources,
                            "-lm", "-o", str(executable),
                        ],
                        cwd=ROOT, check=True,
                    )
                    subprocess.run([str(executable)], cwd=ROOT, check=True)
