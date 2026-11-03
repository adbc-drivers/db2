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

from setuptools import setup
from setuptools.command.bdist_wheel import bdist_wheel
from setuptools.dist import Distribution


class BinaryDistribution(Distribution):
    """Mark the distribution as containing platform-specific binaries."""

    def has_ext_modules(self) -> bool:
        return True


class PlatformWheel(bdist_wheel):
    """Tag the wheel py3-none-<platform> instead of cpXY-cpXY-<platform>."""

    def get_tag(self):
        _, _, plat = super().get_tag()
        return "py3", "none", plat


setup(
    distclass=BinaryDistribution,
    cmdclass={"bdist_wheel": PlatformWheel},
)
