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

#ifndef ADBC_DRIVER_DB2_STATEMENT_H
#define ADBC_DRIVER_DB2_STATEMENT_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/statement.h"
#include "driver/framework/status.h"

#include "connection.h"
#include "db2_odbc.h"
#include "nanoarrow/nanoarrow.h"

namespace adbc::db2
{

using adbc::driver::Option;
using adbc::driver::Result;
using adbc::driver::Status;
namespace status = adbc::driver::status;

class Db2Statement : public adbc::driver::Statement<Db2Statement>
{
  public:
    [[maybe_unused]] constexpr static std::string_view kErrorPrefix = "[Db2]";

    Db2Statement();
    ~Db2Statement() = default;

    /// Stores the parent Db2Connection* and allocates SQLHSTMT.
    Status InitImpl( void* parent );

    /// Frees the SQLHSTMT.
    Status ReleaseImpl();

    /// Cancels the in-progress statement via SQLCancel.
    Status CancelImpl();

    /// Prepares the SQL query via SQLPrepare.
    Status PrepareImpl( QueryState& state );

    /// Executes an ad-hoc query; result streaming not yet implemented.
    Result<int64_t> ExecuteQueryImpl( QueryState& state, struct ArrowArrayStream* out );

    /// Executes a prepared statement; result streaming not yet implemented.
    Result<int64_t> ExecuteQueryImpl( PreparedState& state,
                                      struct ArrowArrayStream* out );

    /// Executes an ad-hoc DML statement; returns affected row count.
    Result<int64_t> ExecuteUpdateImpl( QueryState& state );

    /// Executes a prepared DML statement; returns affected row count.
    Result<int64_t> ExecuteUpdateImpl( PreparedState& state );

    /// Bulk-ingests an ArrowArrayStream into a Db2 table using the target
    /// table name, schema, and existence policy from IngestState.
    /// Creates the table if required, drops it first if mode=replace.
    Result<int64_t> ExecuteIngestImpl( IngestState& state );

    /// Sets a statement option key/value.
    Status SetOptionImpl( std::string_view key, Option value );

    /// Returns the SQLHSTMT handle.
    SQLHSTMT GetHstmt() const;

    /// Returns an ArrowSchema describing the parameter types of a prepared statement.
    /// Uses SQLNumParams + SQLDescribeParam to discover parameter count and types.
    Status GetParameterSchemaImpl( PreparedState& state, struct ArrowSchema* schema );

  private:
    /// Allocates hstmt_ if null.  Safe to call multiple times — a no-op if
    /// hstmt_ is already valid.  Called at the start of every Execute path to
    /// support re-execution after hstmt_ has been transferred to a result reader.
    Status AllocateStatement();

    /// Binds one row from view (at index row_idx) to hstmt_ via SQLBindParameter.
    /// Keeps bound data alive in the bind_* storage members below.
    Status BindOneRow( struct ArrowSchema* schema,
                       struct ArrowArrayView* view,
                       int64_t row_idx );

    /// Consumes bind_parameters_ and binds its single row to hstmt_ for a query.
    /// Fails if the stream holds no rows or more than one row.  Always releases
    /// bind_parameters_ so a later execute without a Bind starts clean.
    Status BindFirstParameterRow();

    /// Frees the CLI parameter bindings on hstmt_ and clears the bind buffers.
    void ResetBoundParameters();

    /// Clears all bind storage buffers (call before each SQLExecute).
    void ClearBindBuffers();

    Db2Connection* connection_; ///< non-owning; lifetime managed by AdbcConnection
    SQLHSTMT hstmt_;
    int64_t batch_rows_;

    /*
     *  Bind storage — keep parameter data alive between SQLBindParameter and
     *  SQLExecute.  One slot per parameter column; cleared before each row.
     */
    std::vector<SQLLEN> bind_indicators_;
    std::vector<std::string> bind_str_bufs_;
    std::vector<float> bind_float_bufs_;
    std::vector<double> bind_double_bufs_;
    std::vector<SQL_DATE_STRUCT> bind_date_bufs_;
    std::vector<SQL_TIME_STRUCT> bind_time_bufs_;
    std::vector<SQL_TIMESTAMP_STRUCT> bind_ts_bufs_;

}; // end class Db2Statement

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_STATEMENT_H
