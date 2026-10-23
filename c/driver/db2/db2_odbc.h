// Copyright (c) 2026 ADBC Drivers Contributors
//
// This file has been modified from its original version, which is
// under the Apache License:
//
// Licensed to the Apache Software Foundation (ASF) under one
// or more contributor license agreements.  See the NOTICE file
// distributed with this work for additional information
// regarding copyright ownership.  The ASF licenses this file
// to you under the Apache License, Version 2.0 (the
// "License"); you may not use this file except in compliance
// with the License.  You may obtain a copy of the License at
//
//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing,
// software distributed under the License is distributed on an
// "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
// KIND, either express or implied.  See the License for the
// specific language governing permissions and limitations
// under the License.

/// \file db2_odbc.h
///
/// Unified include for the IBM Db2 CLI API.
///
/// All driver source files that need Db2 CLI types or functions MUST include
/// this header instead of including sqlcli1.h directly.  This allows a single
/// point of control for platform guards and any portability shims required.
///
/// Prerequisites:
///   IBM_DB_HOME must point to the clidriver directory (from pip install ibm_db).
///   CMakeLists.txt passes -I${IBM_DB_HOME}/include to every translation unit.
///
/// Fallback:
///   On CI machines without ibm_db installed, sqlcli1.h may be absent.
///   In that case we fall back to the standard ODBC headers (sql.h + sqlext.h)
///   so that the driver can be compiled and link-checked without a live Db2 install.

#ifndef ADBC_DRIVER_DB2_DB2_ODBC_H
#define ADBC_DRIVER_DB2_DB2_ODBC_H

#include "db2_constants.h"

#if defined( _WIN32 )
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Prefer Db2 CLI master header when available; otherwise use standard ODBC headers.
#if __has_include( <sqlcli1.h>)
#include <sqlcli1.h>
#else
#include <sql.h>
#include <sqlext.h>
#endif

// Standard ODBC convenience macro; some older CLI headers omit it.
#ifndef SQL_SUCCEEDED
#define SQL_SUCCEEDED( rc ) ( ( ( rc ) & ( ~1 ) ) == 0 )
#endif

// Db2 CLI-specific SQL type constants.
// The real sqlcli1.h defines these; the fallback generic ODBC headers
// (unixodbc-dev on Linux CI) do not.  Guard with #ifndef so there is
// no conflict when sqlcli1.h is present.
#ifndef SQL_BLOB
#define SQL_BLOB ( -98 )
#endif
#ifndef SQL_CLOB
#define SQL_CLOB ( -99 )
#endif
#ifndef SQL_DBCLOB
#define SQL_DBCLOB ( -350 )
#endif
#ifndef SQL_XML
#define SQL_XML ( -370 )
#endif
#ifndef SQL_GRAPHIC
#define SQL_GRAPHIC ( -95 )
#endif
#ifndef SQL_VARGRAPHIC
#define SQL_VARGRAPHIC ( -96 )
#endif
#ifndef SQL_LONGVARGRAPHIC
#define SQL_LONGVARGRAPHIC ( -97 )
#endif
#ifndef SQL_DECFLOAT
#define SQL_DECFLOAT ( -360 )
#endif
#ifndef SQL_BOOLEAN
#define SQL_BOOLEAN 16
#endif

#endif // ADBC_DRIVER_DB2_DB2_ODBC_H
