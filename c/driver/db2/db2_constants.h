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

#ifndef ADBC_DRIVER_DB2_DB2_CONSTANTS_H
#define ADBC_DRIVER_DB2_DB2_CONSTANTS_H

/*
 *  SQLSetEnvAttr / SQLSetConnectAttr StringLength parameter.
 *
 *  When the attribute value is an integer cast to SQLPOINTER, the
 *  StringLength parameter is ignored by Db2 CLI.  Pass this constant
 *  to make the intent explicit at every call site.
 */
#define DB2ADBC_ATTR_LEN_IGNORED     0

/*
 *  SQL_ATTR_PARAMSET_SIZE value for the default row-at-a-time bind mode.
 */
#define DB2ADBC_PARAMSET_SIZE_SINGLE 1

/*
 *  Output connection string buffer size for SQLDriverConnect.
 *
 *  SQLDriverConnect writes the completed connection string into an
 *  output buffer.  1024 bytes is sufficient for all Db2 CLI keyword=value
 *  strings including SSL keywords.
 */
#define DB2ADBC_CONN_STR_BUF_LEN     1024

/*
 *  Row count sentinel returned by SQLRowCount when the count is unavailable.
 *
 *  ADBC specifies -1 as "unknown / not applicable" for rows_affected.
 */
#define DB2ADBC_ROW_COUNT_UNKNOWN    (-1)

/*
 *  Number of rows fetched per get_next call in Db2ResultReader.
 *
 *  65536 rows per batch maximizes throughput while DB2ADBC_MAX_ROWSET_BYTES
 *  safely clamps memory for wide columns.
 */
#define DB2ADBC_RESULT_BATCH_SIZE    65536

/*
 *  SQLTables / SQLColumns fetch buffer sizes.
 *
 *  DB2ADBC_CATALOG_BUF_LEN  — catalog name (database name), schema name,
 *                             table name, column name.  Db2 maximum is 128.
 *  DB2ADBC_TYPENAME_BUF_LEN — SQL type name string returned by SQLColumns col 6.
 *  DB2ADBC_TABTYPE_BUF_LEN  — table type value (e.g. "TABLE", "VIEW") and the
 *                             comma-joined type filter string passed to SQLTables.
 */
#define DB2ADBC_CATALOG_BUF_LEN      128
#define DB2ADBC_TYPENAME_BUF_LEN     128
#define DB2ADBC_TABTYPE_BUF_LEN      256

/*
 *  SQLGetInfo string output buffer size.
 *
 *  256 bytes is sufficient for all Db2 SQLGetInfo string attributes
 *  (DBMS name, DBMS version, driver name, driver version, etc.).
 */
#define DB2ADBC_INFO_BUF_LEN         256

/*
 *  SQLGetDiagRec buffer sizes.
 *
 *  DB2ADBC_DIAG_MSG_BUF_LEN — maximum bytes for a single Db2 diagnostic
 *  message text (includes SQLSTATE prefix and native error code).
 *  DB2ADBC_DIAG_STATE_LEN   — SQLSTATE is always 5 characters plus a
 *  null terminator; 6 bytes is the exact required size.
 */
#define DB2ADBC_DIAG_MSG_BUF_LEN     512
#define DB2ADBC_DIAG_STATE_LEN       6

/*
 *  Date / timestamp arithmetic constants.
 *
 *  Used by Db2ResultReader::FetchBatch to convert SQL_DATE_STRUCT,
 *  SQL_TIME_STRUCT and SQL_TIMESTAMP_STRUCT to the integer values
 *  Arrow DATE32 (days since Unix epoch), TIME32 (seconds of day) and
 *  TIMESTAMP (microseconds since Unix epoch) require.
 */

/*  Proleptic Gregorian ordinal of the Unix epoch (1970-01-01).
 *  datetime.date(1970,1,1).toordinal() == 719163.
 *  Subtract this from the computed ordinal of a date to obtain the
 *  Arrow DATE32 value (days since 1970-01-01).
 */
#define DB2ADBC_DAYS_BEFORE_EPOCH    719163

/*
 *  Default timezone for Arrow timestamp schema definitions.
 *  Db2 TIMESTAMP values mapped to Arrow TIMESTAMP (microsecond) in UTC.
 */
#define DB2ADBC_TIMEZONE_UTC         "UTC"

/*  Seconds per minute / hours / days — used when computing TIME32. */
#define DB2ADBC_SECS_PER_MIN         60
#define DB2ADBC_MINS_PER_HOUR        60
#define DB2ADBC_HOURS_PER_DAY        24

/*  Microseconds per second — used when converting TIMESTAMP fractions
 *  (nanoseconds from SQL_TIMESTAMP_STRUCT.fraction) to microseconds.
 */
#define DB2ADBC_USECS_PER_SEC        1000000LL

/*  Nanoseconds per microsecond — SQL_TIMESTAMP_STRUCT.fraction is in
 *  billionths of a second (nanoseconds).  Divide by this to get µs.
 */
#define DB2ADBC_NSECS_PER_USEC       1000

/*  Days in each month of a non-leap year (1-indexed; index 0 unused). */
#define DB2ADBC_DAYS_IN_MONTH_1      31
#define DB2ADBC_DAYS_IN_MONTH_2      28
#define DB2ADBC_DAYS_IN_MONTH_3      31
#define DB2ADBC_DAYS_IN_MONTH_4      30
#define DB2ADBC_DAYS_IN_MONTH_5      31
#define DB2ADBC_DAYS_IN_MONTH_6      30
#define DB2ADBC_DAYS_IN_MONTH_7      31
#define DB2ADBC_DAYS_IN_MONTH_8      31
#define DB2ADBC_DAYS_IN_MONTH_9      30
#define DB2ADBC_DAYS_IN_MONTH_10     31
#define DB2ADBC_DAYS_IN_MONTH_11     30
#define DB2ADBC_DAYS_IN_MONTH_12     31

/*  Gregorian calendar cycle constants used for ordinal-to-date decomposition. */
#define DB2ADBC_DAYS_IN_400_YEARS    146097
#define DB2ADBC_DAYS_IN_100_YEARS    36524
#define DB2ADBC_DAYS_IN_4_YEARS      1461
#define DB2ADBC_DAYS_IN_YEAR         365

/*  Composite time and microsecond conversion factors. */
#define DB2ADBC_SECS_PER_HOUR        ( DB2ADBC_MINS_PER_HOUR * DB2ADBC_SECS_PER_MIN )
#define DB2ADBC_SECS_PER_DAY         ( DB2ADBC_HOURS_PER_DAY * DB2ADBC_SECS_PER_HOUR )
#define DB2ADBC_USECS_PER_MIN        ( (int64_t) DB2ADBC_SECS_PER_MIN * DB2ADBC_USECS_PER_SEC )
#define DB2ADBC_USECS_PER_HOUR       ( (int64_t) DB2ADBC_SECS_PER_HOUR * DB2ADBC_USECS_PER_SEC )
#define DB2ADBC_USECS_PER_DAY        ( (int64_t) DB2ADBC_SECS_PER_DAY * DB2ADBC_USECS_PER_SEC )

/*  Buffer size (bytes) for a single cell fetched via SQL_C_BINARY.
 *  64 KiB — covers most VARBINARY / BLOB inline segments.
 */
#define DB2ADBC_BINARY_BUF_LEN       65536

/*
 *  Maximum per-element buffer length for VARCHAR / string / binary column fetch.
 *  64 KiB covers wide text columns while bounding row-set memory.
 */
#define DB2ADBC_MAX_VARCHAR_BUF_LEN  65536

/*
 *  Maximum total memory budget for row-set buffers (256 MiB).
 *  Used to clamp effective batch size when binding wide columns.
 */
#define DB2ADBC_MAX_ROWSET_BYTES     (256LL * 1024 * 1024)

/*
 *  DB2ADBC_LOB_CHUNK_SIZE — bytes read per SQLGetData call when streaming
 *  a LOB column (CLOB, BLOB, DBCLOB, VARGRAPHIC > buffer).  SQLGetData
 *  returns SQL_SUCCESS_WITH_INFO while more data remains; the driver loops
 *  and accumulates chunks until SQL_SUCCESS (last chunk) or SQL_NO_DATA.
 *  64 KiB balances per-call overhead against memory usage.
 */
#define DB2ADBC_LOB_CHUNK_SIZE       65536

/*
 *  SQLBindParameter constants for input parameter binding.
 *
 *  DB2ADBC_PARAM_COL_SIZE_DEFAULT   — ColumnSize for SQL_NULL_DATA binds;
 *                                     1 is the minimum valid non-zero value.
 *  DB2ADBC_PARAM_DECIMAL_DIGITS_NONE — DecimalDigits for non-decimal types.
 *  DB2ADBC_PARAM_BUF_LEN_ZERO       — BufferLength when no data buffer is passed.
 *
 *  Date/time buffer lengths and column sizes match the Db2 CLI documented
 *  values for SQL_C_TYPE_DATE, SQL_C_TYPE_TIME, SQL_C_TYPE_TIMESTAMP.
 *
 *  DB2ADBC_PARAM_DATE_COL_SIZE      — 10 ("YYYY-MM-DD")
 *  DB2ADBC_PARAM_TIME_COL_SIZE      — 8  ("HH:MM:SS")
 *  DB2ADBC_PARAM_TIMESTAMP_COL_SIZE — 26 ("YYYY-MM-DD HH:MM:SS.ffffff")
 *  DB2ADBC_PARAM_TIMESTAMP_DEC_DIGITS — 6 (microsecond precision)
 */
#define DB2ADBC_PARAM_COL_SIZE_DEFAULT       1
#define DB2ADBC_PARAM_DECIMAL_DIGITS_NONE    0
#define DB2ADBC_PARAM_BUF_LEN_ZERO           0

#define DB2ADBC_PARAM_DATE_BUF_LEN           ((SQLLEN) sizeof( SQL_DATE_STRUCT ))
#define DB2ADBC_PARAM_DATE_COL_SIZE          10

#define DB2ADBC_PARAM_TIME_BUF_LEN           ((SQLLEN) sizeof( SQL_TIME_STRUCT ))
#define DB2ADBC_PARAM_TIME_COL_SIZE          8

#define DB2ADBC_PARAM_TIMESTAMP_BUF_LEN      ((SQLLEN) sizeof( SQL_TIMESTAMP_STRUCT ))
#define DB2ADBC_PARAM_TIMESTAMP_COL_SIZE     26
#define DB2ADBC_PARAM_TIMESTAMP_DEC_DIGITS   6

/*
 *  Bulk ingestion DDL constants.
 *
 *  DB2ADBC_INGEST_VARCHAR_SIZE    — column width used for VARCHAR columns
 *                                   generated by CREATE TABLE during ingest.
 *                                   512 chars covers most string data without
 *                                   hitting the 32672-byte Db2 row size limit.
 *  DB2ADBC_INGEST_VARBINARY_SIZE  — same for VARBINARY columns.
 *  DB2ADBC_INGEST_DDL_BUF_LEN    — working buffer for building the CREATE
 *                                   TABLE and INSERT SQL strings.  Large
 *                                   enough for a table with ~100 columns.
 */
#define DB2ADBC_INGEST_VARCHAR_SIZE      512
#define DB2ADBC_INGEST_VARBINARY_SIZE    512
#define DB2ADBC_INGEST_DDL_BUF_LEN       8192

/*
 *  WCHAR / graphic column fetch buffer.
 *
 *  Db2 CLI returns SQL_WCHAR, SQL_WVARCHAR, SQL_GRAPHIC, etc. as UCS-2
 *  when fetched with SQL_C_WCHAR.  SQLWCHAR is 2 bytes on every platform
 *  Db2 CLI supports.  8192 bytes = 4096 UCS-2 code units — sufficient
 *  for inline WCHAR / GRAPHIC column values.  LOB streaming is M15.
 */
#define DB2ADBC_WCHAR_FETCH_BUF_LEN      8192

/*
 *  UTF-8 output buffer for UTF-16LE to UTF-8 transcoding (simdutf).
 *
 *  Worst-case UTF-8 expansion from UCS-2 is 3 bytes per code unit
 *  (U+0800..U+FFFF range).  DB2ADBC_WCHAR_FETCH_BUF_LEN / 2 UCS-2
 *  code units × 3 = 12288 bytes guaranteed to hold the result.
 */
#define DB2ADBC_UTF8_MAX_EXPANSION_FACTOR 3
#define DB2ADBC_UTF8_BUF_LEN             12288

/*
 *  SSL / TLS connection option keys.
 *
 *  These are the ADBC option key strings that users pass to
 *  AdbcDatabaseSetOption to configure an SSL-encrypted Db2 connection.
 *  The driver appends the corresponding Db2 CLI DSN keyword=value pair
 *  to the connection string before calling SQLDriverConnect.
 *
 *  DB2ADBC_OPT_SSL_SECURITY      — "SECURITY=SSL" enablement key.
 *                                   Value must be "SSL" (case-insensitive).
 *  DB2ADBC_OPT_SSL_KEYSTOREDB    — Path to client GSKit key database (.kdb).
 *  DB2ADBC_OPT_SSL_KEYSTASH      — Path to stash file (.sth) that holds the
 *                                   keystore password.
 *  DB2ADBC_OPT_SSL_SERVER_CERT   — Path to server ARM certificate (.arm).
 *                                   Used when the server cert is not in the
 *                                   client keystore (self-signed / community).
 */
#define DB2ADBC_OPT_SSL_SECURITY         "adbc.db2.ssl.security"
#define DB2ADBC_OPT_SSL_KEYSTOREDB       "adbc.db2.ssl.client_keystoredb"
#define DB2ADBC_OPT_SSL_KEYSTASH         "adbc.db2.ssl.client_keystash"
#define DB2ADBC_OPT_SSL_SERVER_CERT      "adbc.db2.ssl.server_certificate"

/*
 *  Statement option keys.
 */
#define DB2ADBC_OPT_QUERY_BATCH_ROWS     "adbc.db2.query.batch_rows"

/*
 *  Db2 CLI DSN keyword strings for SSL configuration.
 *
 *  These are appended verbatim to the connection string in the form
 *  "KEYWORD=value;" when the user sets the corresponding ADBC option.
 *  The exact spelling is required by Db2 CLI — do not change case.
 */
#define DB2ADBC_DSN_KW_SECURITY          "SECURITY"
#define DB2ADBC_DSN_KW_KEYSTOREDB        "SSLClientKeystoredb"
#define DB2ADBC_DSN_KW_KEYSTASH          "SSLClientKeystash"
#define DB2ADBC_DSN_KW_SERVER_CERT       "SSLServerCertificate"

/*
 *  Maximum length of the assembled SSL-augmented connection string.
 *
 *  Base URI can be up to DB2ADBC_CONN_STR_BUF_LEN (1024) bytes.
 *  Four SSL keyword=value pairs with maximum filesystem path lengths
 *  (260 chars each on Windows; typically <128 on Linux/macOS) add at
 *  most ~1200 bytes.  2048 bytes comfortably covers all combinations.
 */
#define DB2ADBC_SSL_CONN_STR_BUF_LEN     2048

/*
 *  SQLBindParameter ColumnSize for DECIMAL parameters.
 *  DECIMAL(31,8) is the widest fixed-point type supported by Db2.
 *  Db2 CLI uses the precision as ColumnSize for SQL_DECIMAL.
 */
#define DB2ADBC_PARAM_DECIMAL_COL_SIZE   31

#endif  // ADBC_DRIVER_DB2_DB2_CONSTANTS_H
