# Copyright (c) 2026 ADBC Drivers Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# setup.py — platform-wheel shim for adbc_driver_ibm_db2
#
# setuptools treats this package as pure-Python (no .pyd/.so Python extension)
# and stamps wheels as "py3-none-any".  That is wrong: each wheel bundles a
# platform-specific C++ shared library (libadbc_driver_db2.so / .dylib / .dll).
#
# The bundled library is a plain shared object loaded through the ADBC driver
# manager.  It is NOT a CPython extension, so it does not depend on the Python
# version.  We therefore want exactly one wheel per platform, tagged
# "py3-none-<platform>", that works on every supported Python.
#
# Declaring the distribution as having extension modules makes setuptools
# install files into the wheel's platlib root instead of
# "<name>.data/purelib/", which tools such as auditwheel require.  That also
# makes setuptools emit a cpXY-cpXY-<platform> tag, so we override the tag
# below to keep the wheel Python-version independent.
#
# Bundled mode (linux/ppc64le)
# ----------------------------
# There is no adbc-driver-manager wheel for ppc64le.  ci/scripts/
# build-ppc64le-wheel.sh compiles the manager from its PyPI sdist and stages the
# result as python/adbc_driver_manager/.  When that directory contains compiled
# extension modules, the wheel carries CPython extensions for every supported
# interpreter side by side (one suffix per version, e.g. _lib.cpython-312-*.so).
# It is tagged cp311.cp312.cp313.cp314-none-<platform>: one wheel for all
# of them.  This is not an abi3 wheel; a new Python version needs a rebuild.
#
# That wheel also bundles ibm_db (ci/scripts/build-ppc64le-wheel.sh unpacks the
# IBM Power wheels into python/_ibm_db_stage/).  The stage directory is laid out
# exactly like the root of site-packages (ibm_db*.so, ibm_db_dbi.py, clidriver/,
# ibm_db.libs/, certs/), because the libraries find each other through RPATHs
# relative to that layout.  Package discovery cannot express a top-level
# ibm_db.libs/, so BuildPy copies the whole stage directory into the wheel root.

import shutil
from pathlib import Path
from tempfile import TemporaryDirectory

from setuptools import setup
from setuptools.command.bdist_wheel import bdist_wheel
from setuptools.command.build_py import build_py
from setuptools.dist import Distribution
from setuptools.errors import SetupError

PROJECT_DIR = Path(__file__).resolve().parent

# PEP 639 license files must be inside the Python project. Copy from the
# checkout atomically. An unpacked sdist already includes these files.
if (PROJECT_DIR.parent / "adbc-make.toml").is_file():
    with TemporaryDirectory(dir=PROJECT_DIR) as staging:
        for name in ("LICENSE.txt", "NOTICE.txt"):
            staged = Path(staging) / name
            shutil.copyfile(PROJECT_DIR.parent / name, staged)
            staged.replace(PROJECT_DIR / name)

_BUNDLED_PYTHON_TAGS = "cp311.cp312.cp313.cp314"
_HERE = Path(__file__).resolve().parent
_MANAGER_DIR = _HERE / "adbc_driver_manager"
_IBM_DB_STAGE = _HERE / "_ibm_db_stage"
BUNDLED_MANAGER = _MANAGER_DIR.is_dir() and any(_MANAGER_DIR.glob("*.so"))


class BuildPy(build_py):
    """Copy the staged ibm_db tree into the wheel root, keeping file modes."""

    def run(self):
        super().run()
        if _IBM_DB_STAGE.is_dir():
            shutil.copytree(
                _IBM_DB_STAGE,
                self.build_lib,
                symlinks=True,
                dirs_exist_ok=True,
            )


class BinaryDistribution(Distribution):
    """Mark the distribution as containing platform-specific binaries."""

    def has_ext_modules(self) -> bool:
        return True


class PlatformWheel(bdist_wheel):
    """Tag the wheel py3-none-<platform> instead of cpXY-cpXY-<platform>.

    A wheel that bundles the compiled driver manager is tagged for every
    interpreter it carries extensions for.
    """

    def run(self):
        platform = self.get_tag()[2]
        if platform.startswith("win"):
            names = ("libadbc_driver_db2.dll", "adbc_driver_db2.dll")
        elif platform.startswith("macosx"):
            names = ("libadbc_driver_db2.dylib",)
        else:
            names = ("libadbc_driver_db2.so",)

        package = PROJECT_DIR / "adbc_driver_ibm_db2"
        if not any((package / name).is_file() for name in names):
            raise SetupError(
                f"Missing native Db2 driver for {platform} in {package}. "
                "Build the shared CMake target adbc_driver_db2_shared before building the wheel."
            )
        super().run()

    def get_tag(self):
        _, _, plat = super().get_tag()
        if BUNDLED_MANAGER:
            return _BUNDLED_PYTHON_TAGS, "none", plat
        return "py3", "none", plat


setup(
    distclass=BinaryDistribution,
    cmdclass={"bdist_wheel": PlatformWheel, "build_py": BuildPy},
)
