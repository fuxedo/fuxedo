"""Shared helpers for fuxedo pytests.

Run via the pytests/Makefile which sets TUXDIR, PATH, LD_LIBRARY_PATH and
PYTHONPATH (tuxedo-python module). Tests are plain python3 with asserts so
they can also run directly:

    cd pytests && python3 test_tmloadcf.py
"""

import os
import pathlib
import shutil
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent
SCRATCH_ROOT = ROOT / "scratch"

# keep spill files and other temp artifacts inside the scratch tree:
# Tuxedo honors TMPDIR per-process (file transfer spills included)
os.environ["TMPDIR"] = str(SCRATCH_ROOT / "tmp")
os.makedirs(os.environ["TMPDIR"], exist_ok=True)


def check_env():
    tuxdir = os.environ.get("TUXDIR")
    assert tuxdir, "TUXDIR is not set"
    return pathlib.Path(tuxdir)


def is_fuxedo(tuxdir=None):
    tuxdir = pathlib.Path(tuxdir or os.environ["TUXDIR"])
    lib = tuxdir / "lib"
    return any((lib / name).exists() for name in
               ("libfuxedo.so", "libfuxedo.so.0", "libfuxedo.dylib"))


def is_221():
    """True when the installation emulates the 22.x generation: the 22.x
    loader refuses a RESOURCES section without SECURITY (CMDTUX_CAT:8422)
    where the 12.x generation defaults it. The probe is a syntax-check
    load of a throwaway config, so it works against fuxedo builds of
    either generation and against Oracle installations."""
    import subprocess
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        ubb = pathlib.Path(tmp) / "ubbconfig"
        ubb.write_text("*RESOURCES\nIPCKEY 99999\nMASTER probe\nMODEL SHM\n\n"
                       "*MACHINES\n\"probe\" LMID=probe\n")
        proc = subprocess.run(
            [str(pathlib.Path(os.environ["TUXDIR"]) / "bin" / "tmloadcf"),
             "-n", str(ubb)],
            env={"PATH": os.environ.get("PATH", ""),
                 "TUXCONFIG": str(pathlib.Path(tmp) / "tuxconfig")},
            capture_output=True, text=True)
    return "8422" in proc.stderr


class scratch:
    """Per-test scratch directory, with domain cleanup before removal."""

    def __init__(self, name):
        self.dir = SCRATCH_ROOT / f"{name}-{os.getpid()}"

    def __enter__(self):
        shutil.rmtree(self.dir, ignore_errors=True)
        self.dir.mkdir(parents=True)
        return self.dir

    def __exit__(self, *exc):
        tuxdir = pathlib.Path(os.environ.get("TUXDIR", ""))
        for config in self.dir.rglob("tuxconfig"):
            env = dict(os.environ, TUXCONFIG=str(config))
            try:
                subprocess.run([str(tuxdir / "bin" / "tmshutdown"),
                                "-y", "-w", "5"], cwd=config.parent, env=env,
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=60)
            except (OSError, subprocess.TimeoutExpired):
                pass
            try:
                subprocess.run([str(tuxdir / "bin" / "tmipcrm"), "-y"],
                               cwd=config.parent, env=env,
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=10)
            except (OSError, subprocess.TimeoutExpired):
                pass
        # FUXTEST_KEEP=1 preserves the tree for post-mortem (ULOGs, queue
        # files); CI uploads it as an artifact on failure
        if exc[0] is None or os.environ.get("FUXTEST_KEEP") != "1":
            shutil.rmtree(self.dir, ignore_errors=True)
        return False


def run(args, input=None, expect=0, cwd=None, env=None):
    full_env = dict(os.environ)
    if env:
        full_env.update({k: str(v) for k, v in env.items()})
    proc = subprocess.run(
        [str(a) for a in args],
        input=input,
        capture_output=True,
        text=True,
        cwd=cwd,
        env=full_env,
    )
    if expect is not None:
        # a process exiting -1 shows up as 255 in subprocess
        failed = proc.returncode == 0 if expect < 0 else proc.returncode != expect
        if failed:
            raise AssertionError(
                f"{args[0]} exited {proc.returncode}, expected {expect}\n"
                f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")
    return proc


def load_boot(dir, env=None, boot=True):
    """Pre-clean stale IPC, tmloadcf ubbconfig, tmboot -y.

    Publishes TUXCONFIG into os.environ for in-process clients; tests
    that need their field tables in-process publish those themselves.
    Returns the domain env (TUXCONFIG + env).
    """
    e = {"TUXCONFIG": dir / "tuxconfig"}
    if env:
        e.update(env)
    run(["tmshutdown", "-y"], env=e, cwd=dir, expect=-1)
    run(["tmipcrm", "-y"], env=e, cwd=dir, expect=-1)
    run(["tmloadcf", "-y", "ubbconfig"], env=e, cwd=dir)
    if boot:
        run(["tmboot", "-y"], env=e, cwd=dir)
    os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
    return e


def main(globs):
    tests = sorted(
        (name, fn) for name, fn in globs.items()
        if name.startswith("test_") and callable(fn))
    assert tests, "no test_ functions found"
    # suites that point TUXCONFIG at a fresh file per test set this: the
    # platform resolves TUXCONFIG once per client session, so the context
    # must end for the next test's directory to take effect
    reinit = globs.get("REINIT_BETWEEN_TESTS", False)
    for name, fn in tests:
        try:
            fn()
        finally:
            if reinit:
                import tuxedo
                tuxedo.tpterm()
        print(f"{name}: OK")
    print(f"{globs['__file__']}: {len(tests)} tests passed")
