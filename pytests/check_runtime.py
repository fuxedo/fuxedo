import os
from pathlib import Path
import shutil
import subprocess

import tuxedo
import tuxedowsc


root = Path(os.environ["TUXDIR"]).resolve()
libdir = root / "lib"
assert not os.environ.get("LD_PRELOAD"), "LD_PRELOAD must not affect tests"
assert os.environ.get("LD_LIBRARY_PATH") == str(libdir), \
    f"loader path must be exactly {libdir}"

prefixes = ("libfuxedo", "libtux", "libfml", "libtmib", "libengine",
            "libwsc", "libbuft", "libqm")
loaded = set()
with open("/proc/self/maps") as maps:
    for line in maps:
        fields = line.rstrip().split(None, 5)
        if len(fields) != 6 or not fields[5].startswith("/"):
            continue
        path = Path(fields[5])
        if path.name.startswith(prefixes):
            path = path.resolve()
            assert path.is_relative_to(root), \
                f"wrong Tuxedo library loaded: {path}, expected below {root}"
            loaded.add(path)

is_fuxedo = (libdir / "libfuxedo.so").exists()
if is_fuxedo:
    assert any(path.name.startswith("libfuxedo") for path in loaded), \
        "the Python extension did not load libfuxedo"
assert loaded, "no Tuxedo libraries found after importing the Python modules"

for tool in ("buildclient", "buildserver", "tmloadcf", "tmboot", "tmadmin",
             "ud", "ud32"):
    resolved = shutil.which(tool)
    assert resolved, f"{tool} not found"
    assert Path(resolved).resolve() == (root / "bin" / tool).resolve(), \
        f"wrong {tool}: {resolved}"

if is_fuxedo:
    env = dict(os.environ)
    env.pop("LD_LIBRARY_PATH")
    for tool in ("buildserver", "tmboot", "ud", "ud32"):
        proc = subprocess.run(["ldd", str(root / "bin" / tool)],
                              capture_output=True, text=True, env=env,
                              check=True)
        assert "not found" not in proc.stdout, \
            f"{tool} needs LD_LIBRARY_PATH:\n{proc.stdout}"
        for line in proc.stdout.splitlines():
            if "libfuxedo" not in line or "=>" not in line:
                continue
            path = Path(line.split("=>", 1)[1].strip().split()[0]).resolve()
            assert path.is_relative_to(root), \
                f"{tool} resolves libfuxedo outside TUXDIR: {path}"

print(f"runtime isolation: {len(loaded)} libraries below {root}")
