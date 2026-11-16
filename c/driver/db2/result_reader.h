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

#ifndef ADBC_DRIVER_DB2_RESULT_READER_H
#define ADBC_DRIVER_DB2_RESULT_READER_H

#include <memory>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_conn_control.h"
#include "db2_odbc.h"
#include "nanoarrow/nanoarrow.h"
#include "param_binder.h"
#include "type_mapping.h"

namespace adbc::db2
{

using adbc::driver::Status;
namespace status = adbc::driver::status;

/// Per-column metadata and pre-bound row-set memory buffer.
struct Db2ResultColBuffer
{
    SQLSMALLINT sql_type;
    SQLULEN col_size;
    SQLSMALLINT decimal_digits;
    int64_t timestamp_ticks_per_second = 1;
    SQLSMALLINT nullable;
    ArrowType arrow_type;
    SQLSMALLINT c_type;
    SQLULEN element_size;
    bool is_lob;
    std::vector<uint8_t> data;
    std::vector<SQLLEN> indicator;
};

/// Streams rows from a live Db2 CLI result set as Arrow record batches.
///
/// Lifecycle:
///   1. Construct with a live SQLHSTMT after SQLExecDirect / SQLExecute.
///   2. Call Inspect() — builds schema from SQLDescribeCol, binds column
///      arrays with SQLBindCol, and configures SQL_ATTR_ROW_ARRAY_SIZE.
///   3. Call ExportStream() — wires get_schema / get_next / release callbacks
///      into the caller-supplied ArrowArrayStream.
///
/// The reader owns the ArrowSchema it builds.
/// The SQLHSTMT is non-owning — the caller (Db2Statement) frees it.
class Db2ResultReader
{
  public:
    explicit Db2ResultReader( SQLHSTMT hstmt,
                              std::shared_ptr<Db2ConnControl> control,
                              int64_t batch_size = DB2ADBC_RESULT_BATCH_SIZE );
    ~Db2ResultReader();

    /// Makes the stream run the statement once per remaining bound parameter
    /// row.  binder holds the unbound rows (and the bind buffers the CLI
    /// points at); sql is the ad-hoc SQL text to re-run with SQLExecDirect, or
    /// empty when the statement is prepared and is re-run with SQLExecute.
    /// The first execution must already have happened.
    void SetParamRepeat( std::unique_ptr<Db2ParamBinder> binder, std::string sql );

    /// Reads column count and names via SQLNumResultCols + SQLDescribeCol,
    /// sets up rowset binding via SQLBindCol and SQLSetStmtAttr.
    /// Must be called before ExportStream.
    Status Inspect();

    /// Wires this reader into out as an ArrowArrayStream.
    /// Transfers ownership of this object to the stream's private_data.
    /// Do NOT use this object after calling ExportStream.
    void ExportStream( struct ArrowArrayStream* out );

  private:
    /// ArrowArrayStream callback — copies schema_ into out.
    static int GetSchema( struct ArrowArrayStream* stream, struct ArrowSchema* out );

    /// ArrowArrayStream callback — fetches one batch of rows into out.
    static int GetNext( struct ArrowArrayStream* stream, struct ArrowArray* out );

    /// ArrowArrayStream callback — returns last error string.
    static const char* GetLastError( struct ArrowArrayStream* stream );

    /// ArrowArrayStream callback — frees the reader.
    static void Release( struct ArrowArrayStream* stream );

    /// Fetches up to batch_size_ rows into array.
    Status FetchBatch( struct ArrowArray* array );

    /// Closes the cursor, binds the next parameter row and re-executes.
    Status ExecuteNextParamRow();

    SQLHSTMT hstmt_;
    std::shared_ptr<Db2ConnControl> control_;
    SQLSMALLINT col_count_;
    bool done_;
    ArrowSchema schema_;
    std::string last_error_;
    std::vector<SQLSMALLINT> c_types_;
    std::vector<Db2ResultColBuffer> cols_;
    SQLULEN batch_size_;
    SQLULEN rows_fetched_;

    /// Scratch buffer for SQL_C_WCHAR fetches (UCS-2 LE, 2 bytes per char).
    /// Sized DB2ADBC_WCHAR_FETCH_BUF_LEN bytes; filled by FetchBatch.
    std::vector<SQLWCHAR> wchar_buf_;

    /// Scratch buffer for transcoded UTF-8 output (DB2ADBC_UTF8_BUF_LEN bytes).
    std::vector<char> utf8_buf_;

    /// Remaining parameter rows to execute after the current result set, or
    /// null for a single execution.
    std::unique_ptr<Db2ParamBinder> param_binder_;

    /// Ad-hoc SQL for re-execution; empty when the statement is prepared.
    std::string repeat_sql_;

}; // end class Db2ResultReader

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_RESULT_READER_H
