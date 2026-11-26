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

"""
Offline tests for the installed ``adbc_driver_ibm_db2`` wheel.

None of these tests need a Db2 server.  They check that the wheel was packaged
correctly and that the bundled native driver can be found and loaded, which is
what the release workflow must prove before anything is published.
"""

import ctypes
import importlib.metadata
import os
import sys

import adbc_driver_ibm_db2
import adbc_driver_manager
import pytest
from adbc_driver_ibm_db2 import DatabaseOptions, _driver_path

# Nothing listens on port 1, so the connection is refused quickly.  That still
# proves the native driver was loaded and ran: the error comes from Db2 CLI.
UNREACHABLE_URI = (
    "DATABASE=nodb;UID=nobody;PWD=nopass;"
    "HOSTNAME=127.0.0.1;PORT=1;PROTOCOL=TCPIP;ConnectTimeout=5"
)


def test_version_matches_package_metadata():
    assert adbc_driver_ibm_db2.__version__ == importlib.metadata.version(
        "adbc-driver-ibm-db2"
    )


def test_wheel_includes_license_and_notice():
    dist = importlib.metadata.distribution("adbc-driver-ibm-db2")
    assert set(dist.metadata.get_all("License-File") or ()) == {
        "LICENSE.txt",
        "NOTICE.txt",
    }
    license_text = dist.read_text("licenses/LICENSE.txt")
    assert license_text and "END OF TERMS AND CONDITIONS" in license_text
    assert "Victor Zverovich" in license_text
    assert "Copyright 2021 The simdutf authors" in license_text
    assert "The Apache Software Foundation" in (
        dist.read_text("licenses/NOTICE.txt") or ""
    )


def test_public_api():
    for name in adbc_driver_ibm_db2.__all__:
        assert hasattr(adbc_driver_ibm_db2, name), name


def test_dbapi_module_exports():
    from adbc_driver_ibm_db2 import dbapi

    for name in dbapi.__all__:
        assert hasattr(dbapi, name), name


def test_database_options_keys():
    assert DatabaseOptions.URI == "uri"
    assert DatabaseOptions.SSL_SECURITY == "db2.ssl.security"
    assert DatabaseOptions.SSL_CLIENT_KEYSTOREDB == "db2.ssl.client_keystoredb"
    assert DatabaseOptions.SSL_CLIENT_KEYSTASH == "db2.ssl.client_keystash"
    assert DatabaseOptions.SSL_SERVER_CERT == "db2.ssl.server_certificate"


def test_bundled_driver_is_in_the_installed_package(monkeypatch):
    monkeypatch.delenv("ADBC_DB2_DRIVER", raising=False)
    path = _driver_path()
    assert os.path.isfile(path)
    assert os.path.getsize(path) > 0
    # The library must sit next to the module, i.e. inside the wheel.
    package_dir = os.path.dirname(os.path.abspath(adbc_driver_ibm_db2.__file__))
    assert os.path.dirname(os.path.abspath(path)) == package_dir
    assert ctypes.CDLL(path).AdbcDriverDb2Init


def test_driver_env_override(monkeypatch, tmp_path):
    fake = tmp_path / "custom_driver.lib"
    fake.write_bytes(b"x")
    monkeypatch.setenv("ADBC_DB2_DRIVER", str(fake))
    assert _driver_path() == str(fake)


def test_driver_env_override_missing_file(monkeypatch, tmp_path):
    monkeypatch.setenv("ADBC_DB2_DRIVER", str(tmp_path / "does_not_exist"))
    with pytest.raises(RuntimeError, match="does not exist"):
        _driver_path()


@pytest.mark.skipif(sys.platform != "linux", reason="Linux wheel only")
def test_linux_wheel_has_no_bundled_db2_library():
    # libdb2 comes from the ibm_db dependency, never from this wheel.
    package_dir = os.path.dirname(os.path.abspath(adbc_driver_ibm_db2.__file__))
    assert not [f for f in os.listdir(package_dir) if f.startswith("libdb2")]


def test_native_driver_loads_and_reports_db2_error(monkeypatch):
    monkeypatch.delenv("ADBC_DB2_DRIVER", raising=False)
    with pytest.raises(adbc_driver_manager.Error) as excinfo:
        adbc_driver_ibm_db2.connect(UNREACHABLE_URI)
    # The message is produced by our C++ driver calling Db2 CLI, so seeing it
    # means the shared library and its libdb2 dependency both loaded.
    assert "Db2" in str(excinfo.value)
