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

"""ADBC Driver for IBM Db2."""

from __future__ import annotations

import ctypes
import importlib
import importlib.resources
import logging
import os
import pathlib
import site
import sys

import adbc_driver_manager
import adbc_driver_manager.dbapi

from ._version import __version__

__all__ = [
    "DatabaseOptions",
    "__version__",
    "connect",
]

_logger = logging.getLogger(__name__)


def _preload_clidriver() -> None:
    """
    Automatically locate and pre-load libdb2 from the installed ibm_db package
    so customers do not need to configure DYLD_LIBRARY_PATH, LD_LIBRARY_PATH,
    or Windows PATH/DLL directories.
    """
    try:
        ibm_db_mod = importlib.import_module("ibm_db")
    except ImportError:
        _logger.debug("Could not import ibm_db for library preloading", exc_info=True)
        return

    try:
        if getattr(ibm_db_mod, "__file__", None) is None:
            return
        ibm_path = pathlib.Path(str(ibm_db_mod.__file__)).resolve().parent
        candidates = [
            ibm_path / "clidriver",
            ibm_path.parent / "clidriver",
        ]
        for sp in site.getsitepackages():
            candidates.append(pathlib.Path(sp) / "clidriver")

        lib_dir = None
        for c in candidates:
            if (c / "bin").is_dir() or (c / "lib").is_dir():
                lib_dir = c / "bin" if (c / "bin").is_dir() else c / "lib"
                if "IBM_DB_HOME" not in os.environ:
                    os.environ["IBM_DB_HOME"] = str(c)
                break

        if lib_dir is not None:
            if sys.platform == "win32":
                # On Windows (Python 3.8+), register DLL search directory
                if hasattr(os, "add_dll_directory"):
                    try:
                        os.add_dll_directory(str(lib_dir))
                        if (lib_dir.parent / "bin").is_dir():
                            os.add_dll_directory(str(lib_dir.parent / "bin"))
                        if (lib_dir.parent / "lib").is_dir():
                            os.add_dll_directory(str(lib_dir.parent / "lib"))
                    except OSError:
                        _logger.debug(
                            "Could not register DLL search directories for %s",
                            lib_dir,
                            exc_info=True,
                        )
                os.environ["PATH"] = (
                    str(lib_dir) + os.pathsep + os.environ.get("PATH", "")
                )

                for dll_name in ["db2cli64.dll", "db2app64.dll", "db2cli.dll"]:
                    dll_path = lib_dir / dll_name
                    if not dll_path.is_file():
                        dll_path = lib_dir.parent / "bin" / dll_name
                    if dll_path.is_file():
                        try:
                            ctypes.CDLL(str(dll_path), mode=ctypes.RTLD_GLOBAL)
                        except OSError:
                            _logger.debug(
                                "Could not preload DLL %s", dll_path, exc_info=True
                            )
            elif sys.platform == "darwin":
                libdb2 = lib_dir / "libdb2.dylib"
                if libdb2.is_file():
                    ctypes.CDLL(str(libdb2), mode=ctypes.RTLD_GLOBAL)
            else:
                libdb2 = lib_dir / "libdb2.so"
                if libdb2.is_file():
                    for p in [
                        lib_dir.parent.parent / "ibm_db.libs",
                        lib_dir.parent / "ibm_db.libs",
                    ]:
                        if p.is_dir():
                            for extra in p.glob("*.so*"):
                                try:
                                    ctypes.CDLL(str(extra), mode=ctypes.RTLD_GLOBAL)
                                except OSError:
                                    _logger.debug(
                                        "Could not preload dependency %s",
                                        extra,
                                        exc_info=True,
                                    )
                    ctypes.CDLL(str(libdb2), mode=ctypes.RTLD_GLOBAL)
    except OSError:
        _logger.debug("Could not locate or preload the Db2 library", exc_info=True)


_preload_clidriver()


def _driver_path() -> str:
    """
    Locate the shared library bundled with this package.

    Search order:
      1. ADBC_DB2_DRIVER environment variable — allows override without
         reinstalling (useful during development / CI).
      2. The package data directory — where scikit-build-core installs
         the .dylib / .so / .dll next to the Python sources.

    Raises RuntimeError if neither source yields a usable path.
    """
    # 1. Environment override
    env_path = os.environ.get("ADBC_DB2_DRIVER", "")
    if env_path:
        if not os.path.isfile(env_path):
            raise RuntimeError(
                f"ADBC_DB2_DRIVER is set to '{env_path}' but that file does not exist."
            )
        return env_path

    # 2. Package data (installed wheel)
    if sys.platform == "win32":
        candidates = ["adbc_driver_db2.dll", "libadbc_driver_db2.dll"]
    elif sys.platform == "darwin":
        candidates = ["libadbc_driver_db2.dylib"]
    else:
        candidates = ["libadbc_driver_db2.so"]

    try:
        # Python 3.9+ — importlib.resources.files() is the preferred API
        pkg_files = importlib.resources.files(__name__)
        for name in candidates:
            lib_path = str(pkg_files.joinpath(name))
            if os.path.isfile(lib_path):
                return lib_path
    except (AttributeError, TypeError):
        pass

    raise RuntimeError(
        "Cannot locate {}. Either set the ADBC_DB2_DRIVER environment "
        "variable to the full path of the shared library, or install the "
        "adbc_driver_ibm_db2 package from a binary wheel that bundles it.".format(
            " or ".join(candidates)
        )
    )


class DatabaseOptions:
    """
    String constants for AdbcDatabase / AdbcConnection option keys.

    Pass these as keys in the ``db_kwargs`` dict to :func:`connect` or
    directly to ``adbc_driver_manager.AdbcDatabase``.

    Example::

        conn = adbc_driver_ibm_db2.connect(
            uri,
            db_kwargs={
                DatabaseOptions.SSL_SECURITY:    "SSL",
                DatabaseOptions.SSL_SERVER_CERT: "/path/to/server.arm",
            }
        )
    """

    #: Db2 CLI DSN connection string.
    URI = "uri"

    #: Enable TLS — set to ``"SSL"`` to activate an encrypted connection.
    SSL_SECURITY = "db2.ssl.security"

    #: Path to the client GSKit key database (``.kdb``).
    SSL_CLIENT_KEYSTOREDB = "db2.ssl.client_keystoredb"

    #: Path to the keystore stash file (``.sth``).
    SSL_CLIENT_KEYSTASH = "db2.ssl.client_keystash"

    #: Path to the server ARM certificate (``.arm``).
    #: Required when the server uses a self-signed GSKit9 certificate.
    SSL_SERVER_CERT = "db2.ssl.server_certificate"


def connect(
    uri: str,
    *,
    driver: str | None = None,
    db_kwargs: dict | None = None,
    conn_kwargs: dict | None = None,
) -> adbc_driver_manager.dbapi.Connection:
    """
    Open a PEP 249-compatible connection to an IBM Db2 database.

    Parameters
    ----------
    uri:
        Db2 CLI DSN connection string, e.g.
        ``"DATABASE=testdb;UID=user;PWD=pass;HOSTNAME=host;PORT=50000;PROTOCOL=TCPIP"``
    driver:
        Explicit path to ``libadbc_driver_db2.dylib`` / ``.so``.
        Defaults to the bundled library, or the ``ADBC_DB2_DRIVER``
        environment variable if set.
    db_kwargs:
        Additional AdbcDatabase option key/value pairs.  Use
        :class:`DatabaseOptions` constants as keys.  SSL options belong here.
    conn_kwargs:
        Additional AdbcConnection option key/value pairs.

    Returns
    -------
    adbc_driver_manager.dbapi.Connection
        A DB-API 2.0 connection.  Call ``.cursor()`` to execute SQL.

    Examples
    --------
    Plain TCP connection::

        import adbc_driver_ibm_db2
        conn = adbc_driver_ibm_db2.connect(
            "DATABASE=testdb;UID=db2user;PWD=secret;"
            "HOSTNAME=db2host;PORT=50000;PROTOCOL=TCPIP"
        )
        with conn.cursor() as cur:
            cur.execute("SELECT 1 FROM SYSIBM.SYSDUMMY1")
            print(cur.fetchone())
        conn.close()

    SSL connection::

        conn = adbc_driver_ibm_db2.connect(
            "DATABASE=testdb;UID=db2user;PWD=secret;"
            "HOSTNAME=db2host;PORT=50001;PROTOCOL=TCPIP",
            db_kwargs={
                adbc_driver_ibm_db2.DatabaseOptions.SSL_SECURITY:    "SSL",
                adbc_driver_ibm_db2.DatabaseOptions.SSL_SERVER_CERT: "/etc/db2/server.arm",
            }
        )
    """
    resolved_driver = driver if driver is not None else _driver_path()

    merged_db = {DatabaseOptions.URI: uri}
    if db_kwargs:
        merged_db.update(db_kwargs)

    return adbc_driver_manager.dbapi.connect(
        driver=resolved_driver,
        db_kwargs=merged_db,
        conn_kwargs=conn_kwargs or {},
    )
