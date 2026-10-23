// Copyright (c) 2026 ADBC Drivers Contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef ADBC_DRIVER_DB2_ERROR_H
#define ADBC_DRIVER_DB2_ERROR_H

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_odbc.h"

namespace adbc::db2
{

using adbc::driver::Status;

/// Builds a Status from the Db2 CLI diagnostic records on handle.
///
/// Calls SQLGetDiagRec in a loop, collecting every diagnostic record
/// (SQLSTATE, native error code, message text) and concatenating them
/// into a single message string.  The SQLSTATE from the first record is
/// attached to the Status via SetSqlState().
///
/// Parameters:
///   code         — AdbcStatusCode to embed in the returned Status
///                  (e.g. ADBC_STATUS_IO, ADBC_STATUS_INVALID_STATE)
///   handle_type  — SQL_HANDLE_ENV, SQL_HANDLE_DBC, or SQL_HANDLE_STMT
///   handle       — the CLI handle to query for diagnostics
///   fallback_msg — used verbatim when SQLGetDiagRec returns no records
///                  (e.g. the handle is SQL_NULL_HANDLE)
Status Db2MakeStatus( AdbcStatusCode code,
                      SQLSMALLINT handle_type,
                      SQLHANDLE handle,
                      const char* fallback_msg );

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_ERROR_H
