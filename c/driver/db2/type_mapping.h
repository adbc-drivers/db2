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

#ifndef ADBC_DRIVER_DB2_TYPE_MAPPING_H
#define ADBC_DRIVER_DB2_TYPE_MAPPING_H

#include "db2_odbc.h"
#include "driver/framework/status.h"
#include "nanoarrow/nanoarrow.h"

namespace adbc::db2
{

/// Maps a Db2 CLI SQL type code to the nanoarrow ArrowType that best
/// represents its values in an Arrow array.
///
/// All Db2-specific type codes (SQL_BLOB, SQL_CLOB, SQL_XML, etc.) are
/// handled.  Unknown types fall back to NANOARROW_TYPE_STRING so that
/// values are never silently dropped.
ArrowType SqlTypeToArrowType( SQLSMALLINT sql_type );

/// Maps a Db2 CLI SQL type code to the ODBC C type (SQL_C_*) that
/// SQLGetData should use when fetching values of that column.
///
/// The returned C type is always compatible with the ArrowType returned
/// by SqlTypeToArrowType() for the same sql_type.
SQLSMALLINT SqlTypeToCType( SQLSMALLINT sql_type );

/// Maps a nanoarrow ArrowType to the Db2 DDL type keyword used in a
/// CREATE TABLE statement generated during bulk ingestion.
///
/// VARCHAR and VARBINARY columns are sized using DB2ADBC_INGEST_VARCHAR_SIZE
/// and DB2ADBC_INGEST_VARBINARY_SIZE respectively.  Unknown types fall back
/// to VARCHAR(DB2ADBC_INGEST_VARCHAR_SIZE).
///
/// Returns a pointer to a static string literal — never NULL.
const char* ArrowTypeToDdlType( ArrowType arrow_type );

/* Map supported Db2 timestamp precision to a lossless Arrow time unit. */
adbc::driver::Result<ArrowTimeUnit> TimestampUnit( SQLSMALLINT precision );

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_TYPE_MAPPING_H
