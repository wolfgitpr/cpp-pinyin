"""The wheel's platform tag: never `any`, and an explicit `--plat-name` is honoured.

Why this file exists. The wheel is `py3-none-<platform>` on purpose: the native
library is opened with ctypes, so no CPython ABI is involved, but the artifact is still platform-specific.
Two things were worth pinning:

* `plat_name` was ACCEPTED on the command line and then silently ignored -- `get_tag()` always rebuilt the
  tag from `sysconfig`, so a cross-build or a release that pins the manylinux level got the build host's
  tag with no error anywhere (the only trace is the wheel's file name, which nobody compares with intent);
* the "not any" rule lived only in `python/tools/check_wheel.py`, i.e. in a tool you must remember to run
  against a built artifact -- these cases fail at the source instead.
"""

import importlib.util
import pathlib
import shutil
import subprocess
import sys

import pytest

SETUP = pathlib.Path(__file__).resolve().parents[1] / "setup.py"


def load_setup():
    """Import setup.py as a module. The `setup()` call at its tail is guarded by __name__, so this is safe."""
    spec = importlib.util.spec_from_file_location("cpp_pinyin2_setup_under_test", SETUP)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope="module")
def setup_module():
    try:
        return load_setup()
    except ImportError as error:  # setuptools missing: the packaging path is not installed at all
        pytest.skip(f"cannot import setup.py here: {error}")


def make_command(setup_module):
    from setuptools.dist import Distribution

    command = setup_module.BDistWheel(Distribution({"name": "probe", "version": "0.0.0"}))
    command.finalize_options()
    return command


def test_the_python_and_abi_tags_are_fixed(setup_module) -> None:
    python_tag, abi_tag, _ = make_command(setup_module).get_tag()
    assert (python_tag, abi_tag) == ("py3", "none")


def test_the_platform_tag_is_never_any(setup_module) -> None:
    """`any` is the one wheel that installs everywhere and works almost nowhere."""
    assert make_command(setup_module).get_tag()[2] != "any"


def test_an_explicit_plat_name_wins_over_the_host_tag(setup_module) -> None:
    command = make_command(setup_module)
    command.plat_name = "manylinux_2_28_x86_64"
    command.plat_name_supplied = True
    assert command.get_tag()[2] == "manylinux_2_28_x86_64"


def test_a_dashed_plat_name_is_normalised(setup_module) -> None:
    command = make_command(setup_module)
    command.plat_name = "macosx-11.0-arm64"
    command.plat_name_supplied = True
    assert command.get_tag()[2] == "macosx_11_0_arm64"


def test_without_an_override_the_host_tag_is_used(setup_module) -> None:
    command = make_command(setup_module)
    assert command.get_tag()[2] == setup_module.platform_tag()


def test_the_documented_environment_override_reaches_a_real_finalized_command(setup_module, monkeypatch) -> None:
    # make_command() runs the real finalize_options(), which fills plat_name from the host. The override
    # must still win for that unset host-filled value; the old code never reached platform_tag() here.
    monkeypatch.setenv("CPP_PINYIN_PLATFORM_TAG", "manylinux_2_28_x86_64")
    command = make_command(setup_module)
    assert command.plat_name_supplied is False
    assert command.get_tag() == ("py3", "none", "manylinux_2_28_x86_64")


def test_explicit_plat_name_beats_the_environment_override(setup_module, monkeypatch) -> None:
    monkeypatch.setenv("CPP_PINYIN_PLATFORM_TAG", "manylinux_2_28_x86_64")
    command = make_command(setup_module)
    command.plat_name = "macosx-11.0-arm64"
    command.plat_name_supplied = True
    assert command.get_tag() == ("py3", "none", "macosx_11_0_arm64")


@pytest.mark.parametrize(
    ("raw", "expected"),
    [
        ("manylinux-2_28.x86_64", "manylinux_2_28_x86_64"),
        ("macosx-11.0-arm64", "macosx_11_0_arm64"),
        ("  ManyLinux_2_28.X86_64  ", "manylinux_2_28_x86_64"),
        ("win AMD64", "win_amd64"),
    ],
)
def test_a_dashed_dotted_or_uppercase_environment_override_is_normalised(
    setup_module, monkeypatch, raw, expected
) -> None:
    # The environment path used to return the raw string while only --plat-name normalised. A dash or dot
    # then entered the wheel Tag/filename as an invalid platform component.
    monkeypatch.setenv("CPP_PINYIN_PLATFORM_TAG", raw)
    command = make_command(setup_module)
    assert command.get_tag() == ("py3", "none", expected)
    # The wheel checker mirrors the same rule, so it cannot accept the malformed alternative.
    checker = load_checker()
    assert checker.expected_platform_tag() == expected


def load_checker():
    path = pathlib.Path(__file__).resolve().parents[1] / "tools" / "check_wheel.py"
    spec = importlib.util.spec_from_file_location("cpp_pinyin2_check_wheel_under_test", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_licences_are_staged_for_real_setup_execution_but_not_on_import(tmp_path) -> None:
    """A clean macOS wheel lacked both licences when staging ran only in bdist_wheel.finalize_options.

    setuptools has already collected license_files by then. Staging at import fixed the wheel but made
    read-only imports write into the tree. Exercise both halves in an isolated mini checkout: importing
    the module as a non-main name must not create anything, while running setup.py as __main__ (the way
    setuptools.build_meta does) must stage the root licence bytes before setup() is called.
    """
    root = tmp_path / "repo"
    package = root / "python"
    (package / "cpp_pinyin2").mkdir(parents=True)
    (package / "cpp_pinyin2" / "_version.py").write_text('__version__ = "0.0.0"\n', encoding="utf-8")
    sources = {"LICENSE": b"root licence bytes", "THIRD_PARTY_NOTICES.md": b"root notice bytes"}
    for name, payload in sources.items():
        (root / name).write_bytes(payload)
    setup_copy = package / "setup.py"
    shutil.copyfile(SETUP, setup_copy)

    spec = importlib.util.spec_from_file_location("setup_import_must_not_stage", setup_copy)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    assert callable(module.stage_licence_files)
    for name in sources:
        assert not (package / name).exists(), "importing setup.py wrote a licence into the source tree"

    completed = subprocess.run(
        [sys.executable, "setup.py", "--name"],
        cwd=package,
        capture_output=True,
        text=True,
        timeout=30,
    )
    assert completed.returncode == 0, completed.stderr
    assert completed.stdout.strip().splitlines()[-1] == "cpp-pinyin2"
    for name, payload in sources.items():
        assert (package / name).read_bytes() == payload
