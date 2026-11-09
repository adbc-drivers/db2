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

#ifndef ADBC_DRIVER_DB2_PARAM_BINDER_H
#define ADBC_DRIVER_DB2_PARAM_BINDER_H

#include <cstdint>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_odbc.h"
#include "nanoarrow/nanoarrow.h"

namespace adbc::db2
{

using adbc::driver::Status;
namespace status = adbc::driver::status;

/// Converts Arrow DATE32 days since the Unix epoch to a calendar date.
void DaysToDate( int64_t days,
                 SQLSMALLINT* out_year,
                 SQLUSMALLINT* out_month,
                 SQLUSMALLINT* out_day );

/// Converts Arrow time-of-day ticks to a Db2 CLI time (whole seconds).
Status TimeToCli( int64_t value, ArrowTimeUnit unit, SQL_TIME_STRUCT* out );

/// Returns the decimal fractional-second precision of an Arrow time unit.
int TimestampPrecision( ArrowTimeUnit unit );

/// Converts Arrow timestamp ticks to a Db2 CLI timestamp.
Status TimestampToCli( int64_t value, ArrowTimeUnit unit, SQL_TIMESTAMP_STRUCT* out );

/// Binds rows of Arrow parameter values to a Db2 statement handle.
///
/// SQLBindParameter keeps pointers to caller memory until SQLExecute returns,
/// so the binder owns that memory (the bind_* buffers).  It can be used in two
/// ways:
///   - BindRow(): bind one row of an ArrowArrayView the caller already holds
///     (DML and ingest paths).
///   - Stream mode: TakeStream() adopts an ArrowArrayStream of parameter
///     batches; HasMore() / BindNext() then walk it one row at a time.  The
///     result reader uses this to run a query once per bound row.
class Db2ParamBinder
{
  public:
    Db2ParamBinder();
    ~Db2ParamBinder();

    Db2ParamBinder( const Db2ParamBinder& ) = delete;
    Db2ParamBinder& operator=( const Db2ParamBinder& ) = delete;

    /// Binds row row_idx of view (described by schema) to hstmt.
    Status BindRow( SQLHSTMT hstmt,
                    struct ArrowSchema* schema,
                    struct ArrowArrayView* view,
                    int64_t row_idx );

    /// Clears all bind storage buffers.
    void ClearBuffers();

    /// Frees the CLI parameter bindings on hstmt and clears the buffers.
    void ResetParams( SQLHSTMT hstmt );

    /// Adopts stream (moves it; stream->release becomes null).  Any previously
    /// adopted stream is released first.
    void TakeStream( struct ArrowArrayStream* stream );

    /// Releases the adopted stream, its schema and the current batch.
    void ReleaseStream();

    /// Sets *more to true when at least one unbound row remains in the stream.
    Status HasMore( bool* more );

    /// Binds the next row of the stream to hstmt.  Fails if no row remains.
    Status BindNext( SQLHSTMT hstmt );

  private:
    /// Drops the current batch and its view.
    void ReleaseBatch();

    std::vector<SQLLEN> bind_indicators_;
    std::vector<std::string> bind_str_bufs_;
    std::vector<float> bind_float_bufs_;
    std::vector<double> bind_double_bufs_;
    std::vector<SQL_DATE_STRUCT> bind_date_bufs_;
    std::vector<SQL_TIME_STRUCT> bind_time_bufs_;
    std::vector<SQL_TIMESTAMP_STRUCT> bind_ts_bufs_;

    struct ArrowArrayStream stream_;
    struct ArrowSchema schema_;
    struct ArrowArray batch_;
    struct ArrowArrayView view_;
    bool have_schema_;
    bool have_batch_;
    int64_t next_row_;

}; // end class Db2ParamBinder

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_PARAM_BINDER_H
