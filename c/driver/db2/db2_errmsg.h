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

#ifndef ADBC_DRIVER_DB2_DB2_ERRMSG_H
#define ADBC_DRIVER_DB2_DB2_ERRMSG_H

/*
 * -----------------------------------------------------------------------
 *  get_objects (connection.cc) messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_ALLOC_CATALOG_STMT_FAILED[] =
    "[Db2] GetObjects: SQLAllocHandle(SQL_HANDLE_STMT) failed";

static const char DB2ADBC_MSG_SQL_TABLES_FAILED[]          =
    "[Db2] GetObjects: SQLTables failed";

static const char DB2ADBC_MSG_SQL_COLUMNS_FAILED[]         =
    "[Db2] GetObjects: SQLColumns failed";

static const char DB2ADBC_MSG_GET_DB_NAME_FAILED[]         =
    "[Db2] GetObjects: SQLGetInfo(SQL_DATABASE_NAME) failed";

/*
 * -----------------------------------------------------------------------
 *  error.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_NO_DIAG[]              =
    "[Db2] (no diagnostic record available)";

/*
 * -----------------------------------------------------------------------
 *  database.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_ALLOC_ENV_FAILED[]    =
    "[Db2] SQLAllocHandle(SQL_HANDLE_ENV) failed";

static const char DB2ADBC_MSG_SET_ODBC_VER_FAILED[] =
    "[Db2] SQLSetEnvAttr(SQL_ATTR_ODBC_VERSION) failed";

static const char DB2ADBC_MSG_FREE_ENV_FAILED[]     =
    "[Db2] SQLFreeHandle(SQL_HANDLE_ENV) failed";

static const char DB2ADBC_MSG_OPT_URI_NOT_STRING[]  =
    "[Db2] Option 'uri' must be a string";

/*
 * -----------------------------------------------------------------------
 *  connection.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_INIT_NULL_PARENT[]    =
    "[Db2] InitImpl: parent database is null";

static const char DB2ADBC_MSG_INIT_NULL_HENV[]      =
    "[Db2] InitImpl: database not initialized (null SQLHENV)";

static const char DB2ADBC_MSG_ALLOC_DBC_FAILED[]    =
    "[Db2] SQLAllocHandle(SQL_HANDLE_DBC) failed";

static const char DB2ADBC_MSG_DRIVER_CONNECT_FAILED[] =
    "[Db2] SQLDriverConnect failed";

static const char DB2ADBC_MSG_FREE_DBC_FAILED[]     =
    "[Db2] SQLFreeHandle(SQL_HANDLE_DBC) failed";

static const char DB2ADBC_MSG_CANCEL_NOT_CONNECTED[] =
    "[Db2] CancelImpl: not connected";

static const char DB2ADBC_MSG_CANCEL_FAILED[]       =
    "[Db2] SQLCancelHandle(SQL_HANDLE_DBC) failed";

static const char DB2ADBC_MSG_COMMIT_FAILED[]       =
    "[Db2] SQLEndTran(SQL_COMMIT) failed";

static const char DB2ADBC_MSG_ROLLBACK_FAILED[]     =
    "[Db2] SQLEndTran(SQL_ROLLBACK) failed";

static const char DB2ADBC_MSG_AUTOCOMMIT_BAD_VAL[]  =
    "[Db2] SQLSetConnectAttr(SQL_ATTR_AUTOCOMMIT) failed";

static const char DB2ADBC_MSG_AUTOCOMMIT_BAD_OPT[]  =
    "[Db2] Option 'autocommit' must be 'true' or 'false'";

/*
 * -----------------------------------------------------------------------
 *  statement.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_STMT_INIT_NULL_PARENT[] =
    "[Db2] Statement InitImpl: parent connection is null";

static const char DB2ADBC_MSG_ALLOC_STMT_FAILED[]    =
    "[Db2] SQLAllocHandle(SQL_HANDLE_STMT) failed";

static const char DB2ADBC_MSG_FREE_STMT_FAILED[]     =
    "[Db2] SQLFreeHandle(SQL_HANDLE_STMT) failed";

static const char DB2ADBC_MSG_STMT_CANCEL_FAILED[]   =
    "[Db2] SQLCancel(SQLHSTMT) failed";

static const char DB2ADBC_MSG_PREPARE_FAILED[]       =
    "[Db2] SQLPrepare failed";

static const char DB2ADBC_MSG_EXECUTE_FAILED[]       =
    "[Db2] SQLExecute failed";

static const char DB2ADBC_MSG_EXEC_DIRECT_FAILED[]   =
    "[Db2] SQLExecDirect failed";

static const char DB2ADBC_MSG_ROW_COUNT_FAILED[]     =
    "[Db2] SQLRowCount failed";

static const char DB2ADBC_MSG_BATCH_ROWS_BAD_VAL[]   =
    "[Db2] Option 'adbc.db2.query.batch_rows' must be a positive integer";

static const char DB2ADBC_MSG_EXEC_QUERY_NOT_IMPL[]  =
    "[Db2] ExecuteQuery with result stream not yet implemented";

/*
 * -----------------------------------------------------------------------
 *  result_reader.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_NUM_COLS_FAILED[]      =
    "[Db2] SQLNumResultCols failed";

static const char DB2ADBC_MSG_DESCRIBE_COL_FAILED[]  =
    "[Db2] SQLDescribeCol failed";

static const char DB2ADBC_MSG_SCHEMA_ALLOC_FAILED[]  =
    "[Db2] ArrowSchema allocation failed";

static const char DB2ADBC_MSG_ARRAY_INIT_FAILED[]    =
    "[Db2] ArrowArray initialisation failed";

static const char DB2ADBC_MSG_FETCH_FAILED[]         =
    "[Db2] SQLFetch failed";

static const char DB2ADBC_MSG_BIND_COL_FAILED[]      =
    "[Db2] SQLBindCol failed";

static const char DB2ADBC_MSG_SET_STMT_ATTR_FAILED[] =
    "[Db2] SQLSetStmtAttr failed";

static const char DB2ADBC_MSG_GET_DATA_FAILED[]      =
    "[Db2] SQLGetData failed";

static const char DB2ADBC_MSG_APPEND_FAILED[]        =
    "[Db2] ArrowArrayAppendString failed";

static const char DB2ADBC_MSG_APPEND_NULL_FAILED[]   =
    "[Db2] ArrowArrayAppendNull failed";

static const char DB2ADBC_MSG_ARRAY_FINISH_FAILED[]  =
    "[Db2] ArrowArrayFinishBuildingDefault failed";

static const char DB2ADBC_MSG_UNSUPPORTED_C_TYPE[]   =
    "[Db2] FetchBatch: unsupported C type for column";

static const char DB2ADBC_MSG_APPEND_INT_FAILED[]    =
    "[Db2] ArrowArrayAppendInt failed";

static const char DB2ADBC_MSG_APPEND_DOUBLE_FAILED[] =
    "[Db2] ArrowArrayAppendDouble failed";

static const char DB2ADBC_MSG_APPEND_BYTES_FAILED[]  =
    "[Db2] ArrowArrayAppendBytes failed";

static const char DB2ADBC_MSG_APPEND_BOOL_FAILED[]   =
    "[Db2] ArrowArrayAppendInt (bool) failed";

/*
 * -----------------------------------------------------------------------
 *  connection.cc — GetTableSchemaImpl messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_GET_TABLE_SCHEMA_STMT_FAILED[] =
    "[Db2] GetTableSchema: SQLAllocHandle(SQL_HANDLE_STMT) failed";

static const char DB2ADBC_MSG_GET_TABLE_SCHEMA_COLS_FAILED[] =
    "[Db2] GetTableSchema: SQLColumns failed";

static const char DB2ADBC_MSG_GET_TABLE_SCHEMA_NOT_FOUND[]   =
    "[Db2] GetTableSchema: table not found";

static const char DB2ADBC_MSG_GET_TABLE_SCHEMA_ALLOC_FAILED[] =
    "[Db2] GetTableSchema: ArrowSchema allocation failed";

/*
 * -----------------------------------------------------------------------
 *  type_mapping.cc messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_SCHEMA_DATETIME_FAILED[] =
    "[Db2] ArrowSchemaSetTypeDateTime failed";

/*
 * -----------------------------------------------------------------------
 *  result_reader.cc — WCHAR / iconv transcoding messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_WCHAR_ICONV_OPEN_FAILED[] =
    "[Db2] FetchBatch: iconv_open(UTF-8, UCS-2LE) failed";

static const char DB2ADBC_MSG_WCHAR_TRANSCODE_FAILED[]  =
    "[Db2] FetchBatch: iconv transcoding from UCS-2LE to UTF-8 failed";

static const char DB2ADBC_MSG_LOB_READ_FAILED[]         =
    "[Db2] FetchBatch: SQLGetData LOB streaming chunk read failed";

/*
 * -----------------------------------------------------------------------
 *  statement.cc — bind parameters messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_NUM_PARAMS_FAILED[]        =
    "[Db2] SQLNumParams failed";

static const char DB2ADBC_MSG_DESCRIBE_PARAM_FAILED[]    =
    "[Db2] SQLDescribeParam failed";

static const char DB2ADBC_MSG_BIND_PARAM_FAILED[]        =
    "[Db2] SQLBindParameter failed";

static const char DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED[]   =
    "[Db2] BindParameters: get_schema from bind stream failed";

static const char DB2ADBC_MSG_BIND_GET_BATCH_FAILED[]    =
    "[Db2] BindParameters: get_next from bind stream failed";

static const char DB2ADBC_MSG_BIND_UNSUPPORTED_TYPE[]    =
    "[Db2] BindParameters: unsupported Arrow type for parameter";

static const char DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED[]   =
    "[Db2] BindParameters: ArrowArrayViewInitFromSchema failed";

static const char DB2ADBC_MSG_BIND_ARRAY_SET_FAILED[]    =
    "[Db2] BindParameters: ArrowArrayViewSetArray failed";

/*
 * -----------------------------------------------------------------------
 *  statement.cc — ExecuteIngestImpl messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_DECIMAL_STR_FAILED[]       =
    "[Db2] BindOneRow: ArrowDecimalAppendStringToBuffer failed";

static const char DB2ADBC_MSG_INGEST_NO_TABLE[]          =
    "[Db2] Ingest: target table name not set";

static const char DB2ADBC_MSG_INGEST_TABLE_EXISTS[]      =
    "[Db2] Ingest: table already exists (mode=create)";

static const char DB2ADBC_MSG_INGEST_CREATE_FAILED[]     =
    "[Db2] Ingest: CREATE TABLE failed";

static const char DB2ADBC_MSG_INGEST_INSERT_FAILED[]     =
    "[Db2] Ingest: INSERT failed";

static const char DB2ADBC_MSG_INGEST_DROP_FAILED[]       =
    "[Db2] Ingest: DROP TABLE failed";

static const char DB2ADBC_MSG_INGEST_NO_STREAM[]         =
    "[Db2] Ingest: no bind stream provided (call AdbcStatementBindStream first)";

/*
 * -----------------------------------------------------------------------
 *  database.cc — SSL option messages
 * -----------------------------------------------------------------------
 */

static const char DB2ADBC_MSG_SSL_SECURITY_NOT_STRING[]   =
    "[Db2] Option 'adbc.db2.ssl.security' must be a string";

static const char DB2ADBC_MSG_SSL_KEYSTOREDB_NOT_STRING[] =
    "[Db2] Option 'adbc.db2.ssl.client_keystoredb' must be a string";

static const char DB2ADBC_MSG_SSL_KEYSTASH_NOT_STRING[]   =
    "[Db2] Option 'adbc.db2.ssl.client_keystash' must be a string";

static const char DB2ADBC_MSG_SSL_SERVER_CERT_NOT_STRING[] =
    "[Db2] Option 'adbc.db2.ssl.server_certificate' must be a string";

#endif  // ADBC_DRIVER_DB2_DB2_ERRMSG_H
