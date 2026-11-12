"""Check signing failures without rebuilding or modifying the daily app.

Run: python3 tests/signing_config_check.py [existing-build-directory]
"""
from pathlib import Path
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
build = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else project / "build"
cache = (build / "CMakeCache.txt").read_text()
qt_dir = next(line.split("=", 1)[1] for line in cache.splitlines()
              if line.startswith("Qt6_DIR:PATH="))
llama_source = next((line.split("=", 1)[1] for line in cache.splitlines()
                     if line.startswith("FETCHCONTENT_SOURCE_DIR_LLAMA_CPP:PATH=") and line.split("=", 1)[1]),
                    str(build / "_deps" / "llama_cpp-src"))
with tempfile.TemporaryDirectory(prefix="clipmind-signing-check-") as temp:
    for identity, expected in [
        ("-", "ad-hoc signing is not supported here"),
        ("0" * 40, "signing certificate is unavailable or invalid"),
    ]:
        result = subprocess.run([
            "cmake", "-S", str(project), "-B", temp, "-G", "Ninja",
            f"-DQt6_DIR={qt_dir}",
            f"-DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP={llama_source}",
            f"-DCLIPMIND_CODESIGN_IDENTITY={identity}",
        ], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        assert result.returncode != 0 and expected in result.stdout, result.stdout
print("PASS: ad-hoc and unavailable identities are rejected before building")
