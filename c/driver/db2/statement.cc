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

#include "statement.h"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "connection.h"
#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"
#include "error.h"
#include "nanoarrow/nanoarrow.h"
#include "result_reader.h"
#include "type_mapping.h"

namespace adbc::db2
{

namespace
{

/**************************************************************************
 *  Function Name = DaysToDate
 *  Descriptive Name = Convert Arrow Date32 days to Year, Month, Day
 *  Function = Decomposes integer days since Unix epoch (1970-01-01) into
 *             proleptic Gregorian calendar year, month, and day components.
 *  Input = days — integer days since Unix epoch
 *  Output = out_year  — Gregorian year (1-indexed)
 *           out_month — Gregorian month (1-12)
 *           out_day   — Gregorian day of month (1-31)
 *  Return Values = None
 **************************************************************************/
void DaysToDate( int64_t days,
                 SQLSMALLINT* out_year,
                 SQLUSMALLINT* out_month,
                 SQLUSMALLINT* out_day )
{
    if( out_year == nullptr || out_month == nullptr || out_day == nullptr )
    {
        return;
    }

    static const int s_mdays[13] = { 0,
                                     DB2ADBC_DAYS_IN_MONTH_1,
                                     DB2ADBC_DAYS_IN_MONTH_2,
                                     DB2ADBC_DAYS_IN_MONTH_3,
                                     DB2ADBC_DAYS_IN_MONTH_4,
                                     DB2ADBC_DAYS_IN_MONTH_5,
                                     DB2ADBC_DAYS_IN_MONTH_6,
                                     DB2ADBC_DAYS_IN_MONTH_7,
                                     DB2ADBC_DAYS_IN_MONTH_8,
                                     DB2ADBC_DAYS_IN_MONTH_9,
                                     DB2ADBC_DAYS_IN_MONTH_10,
                                     DB2ADBC_DAYS_IN_MONTH_11,
                                     DB2ADBC_DAYS_IN_MONTH_12 };

    int32_t n = static_cast<int32_t>( days ) + DB2ADBC_DAYS_BEFORE_EPOCH - 1;
    int32_t y400 = n / DB2ADBC_DAYS_IN_400_YEARS;
    n -= y400 * DB2ADBC_DAYS_IN_400_YEARS;
    int32_t y100 = n / DB2ADBC_DAYS_IN_100_YEARS;
    if( y100 == 4 )
    {
        y100 = 3;
    }
    n -= y100 * DB2ADBC_DAYS_IN_100_YEARS;
    int32_t y4 = n / DB2ADBC_DAYS_IN_4_YEARS;
    n -= y4 * DB2ADBC_DAYS_IN_4_YEARS;
    int32_t y1 = n / DB2ADBC_DAYS_IN_YEAR;
    if( y1 == 4 )
    {
        y1 = 3;
    }
    n -= y1 * DB2ADBC_DAYS_IN_YEAR;
    int32_t year = y400 * 400 + y100 * 100 + y4 * 4 + y1 + 1;
    int32_t leap = ( ( year % 4 == 0 && year % 100 != 0 ) || year % 400 == 0 ) ? 1 : 0;

    int32_t month = 1;
    for( int32_t m = 1; m <= 12; m++ )
    {
        int32_t md = s_mdays[m] + ( m == 2 ? leap : 0 );
        if( n < md )
        {
            month = m;
            break;
        }
        n -= md;
    }

    *out_year = static_cast<SQLSMALLINT>( year );
    *out_month = static_cast<SQLUSMALLINT>( month );
    *out_day = static_cast<SQLUSMALLINT>( n + 1 );
}

/**************************************************************************
 *  Function Name = TimeToCli
 *  Descriptive Name = Convert Arrow time ticks to a Db2 CLI time
 *  Function = Validates the original time of day, then truncates fractional
 *             seconds to match Db2 TIME precision.
 *  Input = value — time ticks since midnight
 *          unit — Arrow time unit
 *  Output = out — CLI time with whole-second precision
 *  Return Values = Status::Ok() or InvalidArgument for an invalid time
 **************************************************************************/
Status TimeToCli( int64_t value, ArrowTimeUnit unit, SQL_TIME_STRUCT* out )
{
    int64_t ticks_per_second;
    switch( unit )
    {
    case NANOARROW_TIME_UNIT_SECOND:
        ticks_per_second = 1;
        break;
    case NANOARROW_TIME_UNIT_MILLI:
        ticks_per_second = 1000;
        break;
    case NANOARROW_TIME_UNIT_MICRO:
        ticks_per_second = 1000000;
        break;
    case NANOARROW_TIME_UNIT_NANO:
        ticks_per_second = 1000000000;
        break;
    default:
        return ( Status::InvalidArgument( "Unsupported Arrow time unit" ) );
    }

    if( value < 0 || value >= DB2ADBC_SECS_PER_DAY * ticks_per_second )
    {
        return ( Status::InvalidArgument( "Time must be within [00:00:00, 24:00:00)" ) );
    }

    const int64_t seconds = value / ticks_per_second;
    out->hour = static_cast<SQLUSMALLINT>( seconds / DB2ADBC_SECS_PER_HOUR );
    out->minute = static_cast<SQLUSMALLINT>( ( seconds % DB2ADBC_SECS_PER_HOUR ) /
                                             DB2ADBC_SECS_PER_MIN );
    out->second = static_cast<SQLUSMALLINT>( seconds % DB2ADBC_SECS_PER_MIN );
    return ( Status::Ok() );
}

/**************************************************************************
 *  Convert an Arrow timestamp unit to its decimal precision and tick rate.
 **************************************************************************/
int TimestampPrecision( ArrowTimeUnit unit )
{
    switch( unit )
    {
    case NANOARROW_TIME_UNIT_SECOND:
        return ( 0 );
    case NANOARROW_TIME_UNIT_MILLI:
        return ( 3 );
    case NANOARROW_TIME_UNIT_MICRO:
        return ( 6 );
    case NANOARROW_TIME_UNIT_NANO:
        return ( 9 );
    }
    return ( 0 );
}

/**************************************************************************
 *  Convert epoch ticks without scaling the full epoch or losing fractions.
 *  Floor division keeps the fraction positive for pre-epoch timestamps.
 **************************************************************************/
Status TimestampToCli( int64_t value, ArrowTimeUnit unit, SQL_TIMESTAMP_STRUCT* out )
{
    int64_t ticks_per_second = 1;
    for( int i = 0; i < TimestampPrecision( unit ); i++ )
    {
        ticks_per_second *= 10;
    }
    int64_t seconds = value / ticks_per_second;
    int64_t fraction = value % ticks_per_second;
    if( fraction < 0 )
    {
        fraction += ticks_per_second;
        seconds--;
    }
    int64_t days = seconds / 86400;
    int64_t remainder = seconds % 86400;
    if( remainder < 0 )
    {
        remainder += 86400;
        days--;
    }
    if( days < -719162 || days > 2932896 )
    {
        return (
            Status::InvalidArgument( "Timestamp is outside Db2 year range 1–9999" ) );
    }
    DaysToDate( days, &out->year, &out->month, &out->day );
    out->hour = static_cast<SQLUSMALLINT>( remainder / 3600 );
    out->minute = static_cast<SQLUSMALLINT>( remainder / 60 % 60 );
    out->second = static_cast<SQLUSMALLINT>( remainder % 60 );
    out->fraction =
        static_cast<SQLUINTEGER>( fraction * ( 1000000000 / ticks_per_second ) );
    return ( Status::Ok() );
}

} // namespace

/**************************************************************************
 *  Function Name = Db2Statement::Db2Statement
 *  Descriptive Name = Construct Db2Statement instance
 *  Function = Initializes statement handle and default result batch size.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2Statement::Db2Statement()
    : connection_( nullptr ), hstmt_( SQL_NULL_HSTMT ),
      batch_rows_( DB2ADBC_RESULT_BATCH_SIZE )
{
}

/**************************************************************************
 *  Function Name = SetOptionImpl
 *  Descriptive Name = Set statement option key/value
 *  Function = Handles db2.query.batch_rows and forwards other keys.
 *  Input = key — Option key name
 *          value — Option value (string, int64, etc.)
 *  Output = None
 *  Return Values = Status::Ok() on success, error status otherwise
 **************************************************************************/
Status Db2Statement::SetOptionImpl( std::string_view key, Option value )
{
    if( key == DB2ADBC_OPT_QUERY_BATCH_ROWS )
    {
        int64_t val = 0;
        UNWRAP_RESULT( val, value.AsInt() );

        if( val <= 0 )
        {
            return ( status::InvalidArgument( DB2ADBC_MSG_BATCH_ROWS_BAD_VAL ) );
        }

        batch_rows_ = val;
        return ( Status::Ok() );
    }

    return ( Base::SetOptionImpl( key, std::move( value ) ) );
}

/**************************************************************************
 *  Function Name = Db2Statement::ClearBindBuffers
 *  Descriptive Name = Clear temporary parameter bind buffers
 *  Function = Clears all indicator and typed parameter bind vectors.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2Statement::ClearBindBuffers()
{
    bind_indicators_.clear();
    bind_str_bufs_.clear();
    bind_float_bufs_.clear();
    bind_double_bufs_.clear();
    bind_date_bufs_.clear();
    bind_time_bufs_.clear();
    bind_ts_bufs_.clear();
}

/**************************************************************************
 *  Function Name = Db2Statement::ResetBoundParameters
 *  Descriptive Name = Release CLI parameter bindings
 *  Function = Frees the SQLBindParameter bindings on hstmt_ and clears the
 *             driver-side bind buffers they pointed at.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2Statement::ResetBoundParameters()
{
    if( hstmt_ != SQL_NULL_HSTMT )
    {
        SQLFreeStmt( hstmt_, SQL_RESET_PARAMS );
    }
    ClearBindBuffers();
}

/**************************************************************************
 *  Function Name = Db2Statement::BindFirstParameterRow
 *  Descriptive Name = Bind the single parameter row of a query
 *  Function = Reads bind_parameters_ and binds its one row to hstmt_.  A
 *             query produces one result set, so exactly one row is allowed.
 *             bind_parameters_ is always released so a later execute without
 *             a new Bind does not reuse stale parameters.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Statement::BindFirstParameterRow()
{
    ArrowSchema param_schema;
    ArrowArray param_array;
    ArrowArrayView param_view;
    ArrowError ae;
    Status result = Status::Ok();
    bool bound = false;
    int na_rc = 0;

    std::memset( &param_schema, 0, sizeof( param_schema ) );
    std::memset( &param_array, 0, sizeof( param_array ) );
    ArrowArrayViewInitFromType( &param_view, NANOARROW_TYPE_STRUCT );

    na_rc = bind_parameters_.get_schema( &bind_parameters_, &param_schema );
    if( na_rc != NANOARROW_OK )
    {
        result = status::IO( DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED );
    }

    while( result.ok() )
    {
        std::memset( &param_array, 0, sizeof( param_array ) );
        na_rc = bind_parameters_.get_next( &bind_parameters_, &param_array );
        if( na_rc != NANOARROW_OK )
        {
            result = status::IO( DB2ADBC_MSG_BIND_GET_BATCH_FAILED );
            break;
        }
        if( param_array.release == nullptr )
        {
            break;
        }
        if( param_array.length == 0 )
        {
            param_array.release( &param_array );
            continue;
        }
        if( bound || param_array.length > 1 )
        {
            result = status::InvalidArgument( DB2ADBC_MSG_BIND_QUERY_MULTI_ROW );
            param_array.release( &param_array );
            break;
        }

        na_rc = ArrowArrayViewInitFromSchema( &param_view, &param_schema, &ae );
        if( na_rc != NANOARROW_OK )
        {
            result = status::IO( DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED );
        }
        else
        {
            na_rc = ArrowArrayViewSetArray( &param_view, &param_array, &ae );
            if( na_rc != NANOARROW_OK )
            {
                result = status::IO( DB2ADBC_MSG_BIND_ARRAY_SET_FAILED );
            }
        }
        if( result.ok() )
        {
            /*  BindOneRow copies every value into the bind_* buffers, so the
             *  Arrow array can be released as soon as it returns.  */
            result = BindOneRow( &param_schema, &param_view, 0 );
            bound = result.ok();
        }
        ArrowArrayViewReset( &param_view );
        param_array.release( &param_array );
    } // end while( result.ok() )

    if( result.ok() && !bound )
    {
        result = status::InvalidArgument( DB2ADBC_MSG_BIND_QUERY_NO_ROWS );
    }

    if( param_schema.release )
    {
        param_schema.release( &param_schema );
    }
    ArrowArrayViewReset( &param_view );
    if( bind_parameters_.release )
    {
        bind_parameters_.release( &bind_parameters_ );
    }

    return ( result );
}

/**************************************************************************
 *  Function Name = Db2Statement::AllocateStatement
 *  Descriptive Name = Allocate Db2 statement handle
 *  Function = Allocates an SQL_HANDLE_STMT against the active connection.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Statement::AllocateStatement()
{
    SQLRETURN rc = SQL_SUCCESS;

    if( hstmt_ != SQL_NULL_HSTMT )
    {
        return ( Status::Ok() );
    }

    rc = SQLAllocHandle( SQL_HANDLE_STMT, connection_->GetHdbc(), &hstmt_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        hstmt_ = SQL_NULL_HSTMT;
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_DBC,
                                connection_->GetHdbc(),
                                DB2ADBC_MSG_ALLOC_STMT_FAILED ) );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Statement::InitImpl
 *  Descriptive Name = Initialise statement against parent connection
 *  Function = Attaches statement to connection and allocates SQLHSTMT.
 *  Input = parent — pointer to owning Db2Connection instance
 *  Output = None
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Statement::InitImpl( void* parent )
{
    connection_ = reinterpret_cast<Db2Connection*>( parent );
    if( connection_ == nullptr )
    {
        return ( status::InvalidState( DB2ADBC_MSG_STMT_INIT_NULL_PARENT ) );
    }

    /*  Allocate the statement handle immediately so that PrepareImpl and
     *  other operations can use it before ExecuteQueryImpl is called. */
    return ( AllocateStatement() );
}

/**************************************************************************
 *  Function Name = Db2Statement::ReleaseImpl
 *  Descriptive Name = Free Db2 statement handle
 *  Function = Frees the active SQLHSTMT handle via SQLFreeHandle.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Statement::ReleaseImpl()
{
    SQLRETURN rc = SQL_SUCCESS;

    if( hstmt_ == SQL_NULL_HSTMT )
    {
        return ( Status::Ok() );
    }

    rc = SQLFreeHandle( SQL_HANDLE_STMT, hstmt_ );

    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        hstmt_ = SQL_NULL_HSTMT;
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_STMT,
                                SQL_NULL_HANDLE,
                                DB2ADBC_MSG_FREE_STMT_FAILED ) );
    }

    hstmt_ = SQL_NULL_HSTMT;

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Statement::CancelImpl
 *  Descriptive Name = Cancel in-flight statement execution
 *  Function = Cancels running SQL query via SQLCancel.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Statement::CancelImpl()
{
    SQLRETURN rc = SQLCancel( hstmt_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_STMT_CANCEL_FAILED ) );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Statement::PrepareImpl
 *  Descriptive Name = Prepare SQL statement
 *  Function = Prepares SQL text for execution via SQLPrepare.
 *  Input = state — QueryState containing query string
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Statement::PrepareImpl( QueryState& state )
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR* sql_str = reinterpret_cast<SQLCHAR*>( state.query.data() );
    SQLINTEGER sql_len = static_cast<SQLINTEGER>( state.query.size() );

    /*
     *  A previous ExecuteQueryImpl transfers hstmt_ to its result reader and
     *  leaves it null.  Re-allocate it so a reused statement can prepare.
     */
    UNWRAP_STATUS( AllocateStatement() );

    rc = SQLPrepare( hstmt_, sql_str, sql_len );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_PREPARE_FAILED ) );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Statement::ExecuteQueryImpl
 *  Descriptive Name = Execute direct SQL query and produce Arrow stream
 *  Function = Executes SQL query via SQLExecDirect and binds results into
 *             a Db2ResultReader ArrowArrayStream.
 *  Input = state — QueryState containing SQL query
 *  Output = out — ArrowArrayStream to export result stream into
 *  Return Values = DB2ADBC_ROW_COUNT_UNKNOWN on success, or error status
 **************************************************************************/
Result<int64_t> Db2Statement::ExecuteQueryImpl( QueryState& state,
                                                struct ArrowArrayStream* out )
{
    SQLRETURN rc = SQL_SUCCESS;
    Db2ResultReader* reader = nullptr;
    bool has_params = false;

    /*
     *  Re-allocate hstmt_ if it was transferred to a prior result reader.
     *  This allows re-executing the same statement after consuming a result.
     */
    UNWRAP_STATUS( AllocateStatement() );

    /*
     *  Strip trailing semicolons and whitespace before sending to Db2.
     *  Db2 rejects SQL with trailing semicolons (e.g. "SELECT x;;;").
     */
    std::string sql = state.query;
    while( !sql.empty() &&
           ( sql.back() == ';' || sql.back() == ' ' || sql.back() == '\t' ||
             sql.back() == '\r' || sql.back() == '\n' ) )
    {
        sql.pop_back();
    }

    SQLCHAR* sql_str = reinterpret_cast<SQLCHAR*>( sql.data() );
    SQLINTEGER sql_len = static_cast<SQLINTEGER>( sql.size() );

    /*
     *  Bind the single parameter row (if the caller called Bind) before the
     *  statement runs, so "?" markers are resolved by SQLExecDirect.
     */
    if( bind_parameters_.release != nullptr )
    {
        Status bind_status = BindFirstParameterRow();
        if( !bind_status.ok() )
        {
            ResetBoundParameters();
            return ( bind_status );
        }
        has_params = true;
    }

    rc = SQLExecDirect( hstmt_, sql_str, sql_len );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status exec_status = Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_EXEC_DIRECT_FAILED );
        ResetBoundParameters();
        return ( exec_status );
    }
    if( has_params )
    {
        ResetBoundParameters();
    }

    /*
     *  Transfer hstmt_ ownership to the reader.  Null the member immediately so
     *  that ReleaseImpl does not call SQLFreeHandle(STMT) on the same handle —
     *  the reader's destructor is responsible for freeing it (guarded by the
     *  control alive flag so it is safe even if the connection releases first).
     */

    reader = new Db2ResultReader( hstmt_, connection_->GetControl(), batch_rows_ );
    hstmt_ = SQL_NULL_HSTMT;

    {
        Status inspect_status = reader->Inspect();
        if( !inspect_status.ok() )
        {
            delete reader;
            return ( inspect_status );
        }
    }

    reader->ExportStream( out );

    return ( static_cast<int64_t>( DB2ADBC_ROW_COUNT_UNKNOWN ) );
}

/**************************************************************************
 *  Function Name = Db2Statement::ExecuteQueryImpl
 *  Descriptive Name = Execute prepared SQL query and produce Arrow stream
 *  Function = Executes prepared statement via SQLExecute and exports
 *             a Db2ResultReader ArrowArrayStream.
 *  Input = state — PreparedState representing prepared statement
 *  Output = out — ArrowArrayStream to export result stream into
 *  Return Values = DB2ADBC_ROW_COUNT_UNKNOWN on success, or error status
 **************************************************************************/
Result<int64_t> Db2Statement::ExecuteQueryImpl( PreparedState& state,
                                                struct ArrowArrayStream* out )
{
    SQLRETURN rc = SQL_SUCCESS;
    Db2ResultReader* reader = nullptr;
    bool has_params = false;

    (void)state;

    /*
     *  Re-allocate hstmt_ if it was transferred to a prior result reader,
     *  then re-prepare the statement on the new handle.
     */
    if( hstmt_ == SQL_NULL_HSTMT )
    {
        UNWRAP_STATUS( AllocateStatement() );

        SQLCHAR* sql_str =
            reinterpret_cast<SQLCHAR*>( const_cast<char*>( state.query.data() ) );
        SQLINTEGER sql_len = static_cast<SQLINTEGER>( state.query.size() );

        rc = SQLPrepare( hstmt_, sql_str, sql_len );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_PREPARE_FAILED ) );
        }
    }

    /*
     *  Bind the single parameter row (if the caller called Bind) before
     *  SQLExecute, so "?" markers in the prepared statement are resolved.
     */
    if( bind_parameters_.release != nullptr )
    {
        Status bind_status = BindFirstParameterRow();
        if( !bind_status.ok() )
        {
            ResetBoundParameters();
            return ( bind_status );
        }
        has_params = true;
    }

    rc = SQLExecute( hstmt_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status exec_status = Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_EXECUTE_FAILED );
        ResetBoundParameters();
        return ( exec_status );
    }
    if( has_params )
    {
        ResetBoundParameters();
    }

    reader = new Db2ResultReader( hstmt_, connection_->GetControl(), batch_rows_ );
    hstmt_ = SQL_NULL_HSTMT;

    {
        Status inspect_status = reader->Inspect();
        if( !inspect_status.ok() )
        {
            delete reader;
            return ( inspect_status );
        }
    }

    reader->ExportStream( out );

    return ( static_cast<int64_t>( DB2ADBC_ROW_COUNT_UNKNOWN ) );
}

/**************************************************************************
 *  Function Name = Db2Statement::ExecuteUpdateImpl
 *  Descriptive Name = Execute direct SQL update/DDL statement
 *  Function = Executes DML/DDL statement and returns affected rows count.
 *  Input = state — QueryState containing SQL query
 *  Output = None
 *  Return Values = Affected row count, or error status
 **************************************************************************/
Result<int64_t> Db2Statement::ExecuteUpdateImpl( QueryState& state )
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR* sql_str = reinterpret_cast<SQLCHAR*>( state.query.data() );
    SQLINTEGER sql_len = static_cast<SQLINTEGER>( state.query.size() );
    SQLLEN row_count = 0;
    int64_t total = 0;

    /*
     *  If the caller bound parameters via AdbcStatementBind / BindStream, the
     *  framework stored them in bind_parameters_ (an ArrowArrayStream).
     *  We must SQLPrepare first, then execute once per row in each batch.
     */

    if( bind_parameters_.release != nullptr )
    {
        ArrowSchema param_schema;
        ArrowArray param_array;
        ArrowArrayView param_view;
        int na_rc = 0;

        std::memset( &param_schema, 0, sizeof( param_schema ) );
        std::memset( &param_array, 0, sizeof( param_array ) );
        ArrowArrayViewInitFromType( &param_view, NANOARROW_TYPE_STRUCT );

        /*
         *  Prepare the SQL so SQLBindParameter can be called before execution.
         */

        rc = SQLPrepare( hstmt_, sql_str, sql_len );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_PREPARE_FAILED ) );
        }

        na_rc = bind_parameters_.get_schema( &bind_parameters_, &param_schema );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED ) );
        }

        while( true )
        {
            SQLLEN batch_count = 0;

            std::memset( &param_array, 0, sizeof( param_array ) );
            na_rc = bind_parameters_.get_next( &bind_parameters_, &param_array );
            if( na_rc != NANOARROW_OK )
            {
                if( param_schema.release )
                {
                    param_schema.release( &param_schema );
                }
                ArrowArrayViewReset( &param_view );
                return ( status::IO( DB2ADBC_MSG_BIND_GET_BATCH_FAILED ) );
            }

            if( param_array.release == nullptr )
            {
                break;
            }

            {
                ArrowError ae;
                na_rc = ArrowArrayViewInitFromSchema( &param_view, &param_schema, &ae );
                if( na_rc != NANOARROW_OK )
                {
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED ) );
                }
                na_rc = ArrowArrayViewSetArray( &param_view, &param_array, &ae );
                if( na_rc != NANOARROW_OK )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_SET_FAILED ) );
                }
            }

            for( int64_t row = 0; row < param_array.length; row++ )
            {
                Status bind_status = BindOneRow( &param_schema, &param_view, row );
                if( !bind_status.ok() )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( bind_status );
                }

                rc = SQLExecute( hstmt_ );
                if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( Db2MakeStatus( ADBC_STATUS_IO,
                                            SQL_HANDLE_STMT,
                                            hstmt_,
                                            DB2ADBC_MSG_EXECUTE_FAILED ) );
                }

                rc = SQLRowCount( hstmt_, &batch_count );
                if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
                {
                    total += static_cast<int64_t>( batch_count );
                }

                SQLFreeStmt( hstmt_, SQL_CLOSE );
            }

            ArrowArrayViewReset( &param_view );
            param_array.release( &param_array );
        }

        if( param_schema.release )
        {
            param_schema.release( &param_schema );
        }
        ClearBindBuffers();

        /*
         *  The bind stream is fully consumed; release it so a later execute
         *  on this statement does not see an exhausted stream.
         */

        bind_parameters_.release( &bind_parameters_ );

        return ( total );
    }

    /*
     *  No bound parameters — plain SQLExecDirect path.
     */

    rc = SQLExecDirect( hstmt_, sql_str, sql_len );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_EXEC_DIRECT_FAILED ) );
    }

    rc = SQLRowCount( hstmt_, &row_count );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_ROW_COUNT_FAILED ) );
    }

    return ( static_cast<int64_t>( row_count ) );
}

/**************************************************************************
 *  Function Name = Db2Statement::ExecuteUpdateImpl
 *  Descriptive Name = Execute prepared SQL update with bound parameters
 *  Function = Executes prepared DML statement across all bound rows and
 *             returns the total count of affected rows.
 *  Input = state — PreparedState representing prepared statement
 *  Output = None
 *  Return Values = Affected row count, or error status
 **************************************************************************/
Result<int64_t> Db2Statement::ExecuteUpdateImpl( PreparedState& state )
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLLEN row_count = 0;
    int64_t total = 0;

    (void)state;

    /*
     *  If the caller bound parameters, execute once per row across all batches.
     */

    if( bind_parameters_.release != nullptr )
    {
        ArrowSchema param_schema;
        ArrowArray param_array;
        ArrowArrayView param_view;
        int na_rc = 0;

        std::memset( &param_schema, 0, sizeof( param_schema ) );
        std::memset( &param_array, 0, sizeof( param_array ) );
        ArrowArrayViewInitFromType( &param_view, NANOARROW_TYPE_STRUCT );

        na_rc = bind_parameters_.get_schema( &bind_parameters_, &param_schema );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED ) );
        }

        while( true )
        {
            SQLLEN batch_count = 0;

            std::memset( &param_array, 0, sizeof( param_array ) );
            na_rc = bind_parameters_.get_next( &bind_parameters_, &param_array );
            if( na_rc != NANOARROW_OK )
            {
                if( param_schema.release )
                {
                    param_schema.release( &param_schema );
                }
                ArrowArrayViewReset( &param_view );
                return ( status::IO( DB2ADBC_MSG_BIND_GET_BATCH_FAILED ) );
            }

            if( param_array.release == nullptr )
            {
                break;
            }

            {
                ArrowError ae;
                na_rc = ArrowArrayViewInitFromSchema( &param_view, &param_schema, &ae );
                if( na_rc != NANOARROW_OK )
                {
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED ) );
                }
                na_rc = ArrowArrayViewSetArray( &param_view, &param_array, &ae );
                if( na_rc != NANOARROW_OK )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_SET_FAILED ) );
                }
            }

            for( int64_t row = 0; row < param_array.length; row++ )
            {
                Status bind_status = BindOneRow( &param_schema, &param_view, row );
                if( !bind_status.ok() )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( bind_status );
                }

                rc = SQLExecute( hstmt_ );
                if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                {
                    ArrowArrayViewReset( &param_view );
                    param_array.release( &param_array );
                    if( param_schema.release )
                    {
                        param_schema.release( &param_schema );
                    }
                    return ( Db2MakeStatus( ADBC_STATUS_IO,
                                            SQL_HANDLE_STMT,
                                            hstmt_,
                                            DB2ADBC_MSG_EXECUTE_FAILED ) );
                }

                rc = SQLRowCount( hstmt_, &batch_count );
                if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
                {
                    total += static_cast<int64_t>( batch_count );
                }

                SQLFreeStmt( hstmt_, SQL_CLOSE );
            }

            ArrowArrayViewReset( &param_view );
            param_array.release( &param_array );
        }

        if( param_schema.release )
        {
            param_schema.release( &param_schema );
        }
        ClearBindBuffers();

        /*
         *  The bind stream is fully consumed; release it so a later execute
         *  on this statement does not see an exhausted stream.
         */

        bind_parameters_.release( &bind_parameters_ );

        return ( total );
    }

    /*
     *  No bound parameters — plain SQLExecute path.
     */

    rc = SQLExecute( hstmt_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_EXECUTE_FAILED ) );
    }

    rc = SQLRowCount( hstmt_, &row_count );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_ROW_COUNT_FAILED ) );
    }

    return ( static_cast<int64_t>( row_count ) );
}

/**************************************************************************
 *  Function Name = Db2Statement::ExecuteIngestImpl
 *  Descriptive Name = Bulk ingest Arrow stream into Db2 table
 *  Function = Creates table if needed and inserts Arrow stream data into
 *             Db2 table using bulk array parameter bindings.
 *  Input = state — IngestState containing target table, mode, and stream
 *  Output = None
 *  Return Values = Total rows ingested, or error status
 **************************************************************************/
Result<int64_t> Db2Statement::ExecuteIngestImpl( IngestState& state )
{
    SQLRETURN rc = SQL_SUCCESS;
    int64_t total = 0;
    int na_rc = 0;
    ArrowSchema stream_schema;
    ArrowArray stream_array;
    ArrowArrayView stream_view;
    char sql_buf[DB2ADBC_INGEST_DDL_BUF_LEN] = { 0 };
    int sql_len = 0;

    std::memset( &stream_schema, 0, sizeof( stream_schema ) );
    std::memset( &stream_array, 0, sizeof( stream_array ) );
    ArrowArrayViewInitFromType( &stream_view, NANOARROW_TYPE_STRUCT );

    /*
     *  Re-allocate hstmt_ if it was transferred to a prior result reader.
     */
    {
        Status alloc_status = AllocateStatement();
        if( !alloc_status.ok() )
        {
            return ( alloc_status );
        }
    }

    /*
     *  Validate that a target table name was provided.
     */

    if( !state.target_table.has_value() || state.target_table->empty() )
    {
        return ( status::InvalidArgument( DB2ADBC_MSG_INGEST_NO_TABLE ) );
    }

    /*
     *  Build a schema-qualified, double-quoted table identifier so that Db2
     *  preserves the exact case supplied by the caller.
     *  "schema"."table"   when target_schema is set
     *  "table"            otherwise (Db2 resolves to the current user schema)
     */

    std::string table_name;
    if( state.target_schema.has_value() && !state.target_schema->empty() )
    {
        table_name = "\"" + *state.target_schema + "\".\"" + *state.target_table + "\"";
    }
    else
    {
        table_name = "\"" + *state.target_table + "\"";
    }

    /*
     *  A bind stream must have been supplied via AdbcStatementBindStream.
     */

    if( bind_parameters_.release == nullptr )
    {
        return ( status::InvalidState( DB2ADBC_MSG_INGEST_NO_STREAM ) );
    }

    /*
     *  Read the schema from the bind stream.  We need it before building DDL.
     */

    na_rc = bind_parameters_.get_schema( &bind_parameters_, &stream_schema );
    if( na_rc != NANOARROW_OK )
    {
        return ( status::IO( DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED ) );
    }

    SQLSMALLINT n_cols = static_cast<SQLSMALLINT>( stream_schema.n_children );

    /*
     *  -----------------------------------------------------------------------
     *  DROP TABLE IF EXISTS (mode=replace only).
     *  Uses Db2 11.5+ IF EXISTS syntax — no error if the table does not exist.
     *  -----------------------------------------------------------------------
     */

    if( state.table_exists_ == Statement<Db2Statement>::TableExists::kReplace )
    {
        sql_len = std::snprintf(
            sql_buf, sizeof( sql_buf ), "DROP TABLE IF EXISTS %s", table_name.c_str() );

        if( sql_len > 0 && static_cast<size_t>( sql_len ) < sizeof( sql_buf ) )
        {
            rc = SQLExecDirect( hstmt_,
                                reinterpret_cast<SQLCHAR*>( sql_buf ),
                                static_cast<SQLINTEGER>( sql_len ) );

            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                ArrowArrayViewReset( &stream_view );
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt_,
                                        DB2ADBC_MSG_INGEST_DROP_FAILED ) );
            }

            SQLFreeStmt( hstmt_, SQL_CLOSE );
            if( connection_ != nullptr )
            {
                SQLEndTran( SQL_HANDLE_DBC, connection_->GetHdbc(), SQL_COMMIT );
            }
        }
    }

    /*
     *  -----------------------------------------------------------------------
     *  CREATE TABLE (mode=create or mode=replace).
     *  -----------------------------------------------------------------------
     */

    if( state.table_does_not_exist_ ==
        Statement<Db2Statement>::TableDoesNotExist::kCreate )
    {
        sql_len = std::snprintf(
            sql_buf, sizeof( sql_buf ), "CREATE TABLE %s (", table_name.c_str() );

        for( SQLSMALLINT col = 0; col < n_cols; col++ )
        {
            ArrowSchemaView col_view;
            ArrowError ae;

            na_rc = ArrowSchemaViewInit( &col_view, stream_schema.children[col], &ae );
            if( na_rc != NANOARROW_OK )
            {
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                ArrowArrayViewReset( &stream_view );
                return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
            }

            const char* col_name = stream_schema.children[col]->name;
            const char* ddl_type = ArrowTypeToDdlType( col_view.type );
            std::string timestamp_ddl;
            if( col_view.type == NANOARROW_TYPE_TIMESTAMP )
            {
                timestamp_ddl =
                    "TIMESTAMP(" +
                    std::to_string( TimestampPrecision( col_view.time_unit ) ) + ")";
                ddl_type = timestamp_ddl.c_str();
            }

            if( col > 0 )
            {
                sql_len +=
                    std::snprintf( sql_buf + sql_len,
                                   sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                                   ", " );
            }

            sql_len += std::snprintf(
                sql_buf + sql_len,
                sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                "\"%s\" %s%s",
                col_name,
                ddl_type,
                ( stream_schema.children[col]->flags & ARROW_FLAG_NULLABLE )
                    ? ""
                    : " NOT NULL" );
        }

        sql_len += std::snprintf(
            sql_buf + sql_len, sizeof( sql_buf ) - static_cast<size_t>( sql_len ), ")" );

        rc = SQLExecDirect( hstmt_,
                            reinterpret_cast<SQLCHAR*>( sql_buf ),
                            static_cast<SQLINTEGER>( sql_len ) );

        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            /*
             *  If the table already exists and mode=create (not replace), that is a
             *  user error.  Detect SQLSTATE 42S01 / 42710 (object already exists).
             */

            SQLCHAR sqlstate[DB2ADBC_DIAG_STATE_LEN] = { 0 };
            SQLINTEGER native = 0;
            SQLCHAR msg_buf[DB2ADBC_DIAG_MSG_BUF_LEN] = { 0 };
            SQLSMALLINT msg_len = 0;

            std::memset( sqlstate, 0, sizeof( sqlstate ) );
            SQLGetDiagRec( SQL_HANDLE_STMT,
                           hstmt_,
                           1,
                           sqlstate,
                           &native,
                           msg_buf,
                           static_cast<SQLSMALLINT>( sizeof( msg_buf ) ),
                           &msg_len );

            bool already_exists =
                ( std::strncmp( reinterpret_cast<char*>( sqlstate ), "42S01", 5 ) == 0 ||
                  std::strncmp( reinterpret_cast<char*>( sqlstate ), "42710", 5 ) == 0 );

            if( already_exists &&
                state.table_exists_ == Statement<Db2Statement>::TableExists::kAppend )
            {
                /*  create_append mode: table already exists is OK — fall
                 *  through to the INSERT phase. */
                SQLFreeStmt( hstmt_, SQL_CLOSE );
            }
            else
            {
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                ArrowArrayViewReset( &stream_view );

                if( already_exists )
                {
                    return ( Status( ADBC_STATUS_ALREADY_EXISTS,
                                     DB2ADBC_MSG_INGEST_TABLE_EXISTS ) );
                }

                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt_,
                                        DB2ADBC_MSG_INGEST_CREATE_FAILED ) );
            }
        }
        else
        {
            SQLFreeStmt( hstmt_, SQL_CLOSE );
            if( connection_ != nullptr )
            {
                SQLEndTran( SQL_HANDLE_DBC, connection_->GetHdbc(), SQL_COMMIT );
            }
        }
    }

    /*
     *  -----------------------------------------------------------------------
     *  Build INSERT SQL:  INSERT INTO <table> ("c1","c2",...) VALUES (?,?,...).
     *  -----------------------------------------------------------------------
     */

    sql_len = std::snprintf(
        sql_buf, sizeof( sql_buf ), "INSERT INTO %s (", table_name.c_str() );

    for( SQLSMALLINT col = 0; col < n_cols; col++ )
    {
        if( col > 0 )
        {
            sql_len += std::snprintf( sql_buf + sql_len,
                                      sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                                      ", " );
        }
        sql_len += std::snprintf( sql_buf + sql_len,
                                  sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                                  "\"%s\"",
                                  stream_schema.children[col]->name );
    }

    sql_len += std::snprintf( sql_buf + sql_len,
                              sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                              ") VALUES (" );

    for( SQLSMALLINT col = 0; col < n_cols; col++ )
    {
        if( col > 0 )
        {
            sql_len += std::snprintf( sql_buf + sql_len,
                                      sizeof( sql_buf ) - static_cast<size_t>( sql_len ),
                                      ", " );
        }
        sql_len += std::snprintf(
            sql_buf + sql_len, sizeof( sql_buf ) - static_cast<size_t>( sql_len ), "?" );
    }

    sql_len += std::snprintf(
        sql_buf + sql_len, sizeof( sql_buf ) - static_cast<size_t>( sql_len ), ")" );

    /*
     *  Prepare the INSERT once; reuse for every row across all batches.
     */

    rc = SQLPrepare( hstmt_,
                     reinterpret_cast<SQLCHAR*>( sql_buf ),
                     static_cast<SQLINTEGER>( sql_len ) );

    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        if( stream_schema.release )
        {
            stream_schema.release( &stream_schema );
        }
        ArrowArrayViewReset( &stream_view );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_PREPARE_FAILED ) );
    }

    /*
     *  -----------------------------------------------------------------------
     *  Configure column-wise array binding on the statement handle.
     *  -----------------------------------------------------------------------
     */

    rc = SQLSetStmtAttr( hstmt_,
                         SQL_ATTR_PARAM_BIND_TYPE,
                         reinterpret_cast<SQLPOINTER>( SQL_PARAM_BIND_BY_COLUMN ),
                         DB2ADBC_ATTR_LEN_IGNORED );

    /*
     *  -----------------------------------------------------------------------
     *  Loop over batches from the bind stream; execute once per batch array.
     *  -----------------------------------------------------------------------
     */

    while( true )
    {
        std::memset( &stream_array, 0, sizeof( stream_array ) );
        na_rc = bind_parameters_.get_next( &bind_parameters_, &stream_array );
        if( na_rc != NANOARROW_OK )
        {
            if( stream_schema.release )
            {
                stream_schema.release( &stream_schema );
            }
            ArrowArrayViewReset( &stream_view );
            return ( status::IO( DB2ADBC_MSG_BIND_GET_BATCH_FAILED ) );
        }

        if( stream_array.release == nullptr )
        {
            break;
        }

        if( stream_array.length == 0 )
        {
            stream_array.release( &stream_array );
            continue;
        }

        {
            ArrowError ae;
            na_rc = ArrowArrayViewInitFromSchema( &stream_view, &stream_schema, &ae );
            if( na_rc != NANOARROW_OK )
            {
                stream_array.release( &stream_array );
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                ArrowArrayViewReset( &stream_view );
                return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED ) );
            }
            na_rc = ArrowArrayViewSetArray( &stream_view, &stream_array, &ae );
            if( na_rc != NANOARROW_OK )
            {
                stream_array.release( &stream_array );
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                ArrowArrayViewReset( &stream_view );
                return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_SET_FAILED ) );
            }
        }

        SQLULEN nrows = static_cast<SQLULEN>( stream_array.length );

        rc = SQLSetStmtAttr(
            hstmt_,
            SQL_ATTR_PARAMSET_SIZE,
            reinterpret_cast<SQLPOINTER>( static_cast<uintptr_t>( nrows ) ),
            DB2ADBC_ATTR_LEN_IGNORED );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            ArrowArrayViewReset( &stream_view );
            stream_array.release( &stream_array );
            if( stream_schema.release )
            {
                stream_schema.release( &stream_schema );
            }
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt_,
                                    DB2ADBC_MSG_SET_STMT_ATTR_FAILED ) );
        }

        std::vector<std::vector<SQLLEN>> indicators( static_cast<size_t>( n_cols ) );
        std::vector<std::vector<uint8_t>> data_bufs( static_cast<size_t>( n_cols ) );

        for( SQLSMALLINT col = 0; col < n_cols; col++ )
        {
            ArrowArrayView* child = stream_view.children[col];
            ArrowType arr_type = stream_schema.children[col]->format
                                     ? child->storage_type
                                     : NANOARROW_TYPE_STRING;
            SQLUSMALLINT param_num = static_cast<SQLUSMALLINT>( col + 1 );
            size_t c_idx = static_cast<size_t>( col );
            ArrowSchemaView col_view;
            ArrowError col_err;

            /*
             *  Temporal values use integer storage. Dispatch by logical type so
             *  times and timestamps retain their input units during ingestion.
             */

            if( ArrowSchemaViewInit( &col_view, stream_schema.children[col], &col_err ) ==
                    NANOARROW_OK &&
                ( col_view.type == NANOARROW_TYPE_DATE32 ||
                  col_view.type == NANOARROW_TYPE_TIME32 ||
                  col_view.type == NANOARROW_TYPE_TIME64 ||
                  col_view.type == NANOARROW_TYPE_TIMESTAMP ) )
            {
                arr_type = col_view.type;
            }

            indicators[c_idx].resize( static_cast<size_t>( nrows ), 0 );

            switch( arr_type )
            {
            case NANOARROW_TYPE_BOOL:
            case NANOARROW_TYPE_INT8:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( int8_t ) ),
                                         0 );
                int8_t* buf = reinterpret_cast<int8_t*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        int64_t v = ArrowArrayViewGetIntUnsafe(
                            child, static_cast<int64_t>( r ) );
                        buf[r] = static_cast<int8_t>(
                            arr_type == NANOARROW_TYPE_BOOL ? ( v != 0 ? 1 : 0 ) : v );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter(
                    hstmt_,
                    param_num,
                    SQL_PARAM_INPUT,
                    arr_type == NANOARROW_TYPE_BOOL ? SQL_C_BIT : SQL_C_STINYINT,
                    arr_type == NANOARROW_TYPE_BOOL ? SQL_CHAR : SQL_SMALLINT,
                    1,
                    0,
                    buf,
                    sizeof( int8_t ),
                    indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_INT16:
            case NANOARROW_TYPE_UINT8:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( int16_t ) ),
                                         0 );
                int16_t* buf = reinterpret_cast<int16_t*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        buf[r] = static_cast<int16_t>( ArrowArrayViewGetIntUnsafe(
                            child, static_cast<int64_t>( r ) ) );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_SSHORT,
                                       SQL_SMALLINT,
                                       0,
                                       0,
                                       buf,
                                       sizeof( int16_t ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_INT32:
            case NANOARROW_TYPE_UINT16:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( int32_t ) ),
                                         0 );
                int32_t* buf = reinterpret_cast<int32_t*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        buf[r] = static_cast<int32_t>( ArrowArrayViewGetIntUnsafe(
                            child, static_cast<int64_t>( r ) ) );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_SLONG,
                                       SQL_INTEGER,
                                       0,
                                       0,
                                       buf,
                                       sizeof( int32_t ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_INT64:
            case NANOARROW_TYPE_UINT32:
            case NANOARROW_TYPE_UINT64:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( int64_t ) ),
                                         0 );
                int64_t* buf = reinterpret_cast<int64_t*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        buf[r] = ArrowArrayViewGetIntUnsafe( child,
                                                             static_cast<int64_t>( r ) );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_SBIGINT,
                                       SQL_BIGINT,
                                       0,
                                       0,
                                       buf,
                                       sizeof( int64_t ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_FLOAT:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( float ) ),
                                         0 );
                float* buf = reinterpret_cast<float*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        buf[r] = static_cast<float>( ArrowArrayViewGetDoubleUnsafe(
                            child, static_cast<int64_t>( r ) ) );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_FLOAT,
                                       SQL_REAL,
                                       0,
                                       0,
                                       buf,
                                       sizeof( float ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_DOUBLE:
            {
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * sizeof( double ) ),
                                         0 );
                double* buf = reinterpret_cast<double*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        buf[r] = ArrowArrayViewGetDoubleUnsafe(
                            child, static_cast<int64_t>( r ) );
                        indicators[c_idx][static_cast<size_t>( r )] = 0;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_DOUBLE,
                                       SQL_DOUBLE,
                                       0,
                                       0,
                                       buf,
                                       sizeof( double ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_DATE32:
            {
                size_t stride = sizeof( SQL_DATE_STRUCT );
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                SQL_DATE_STRUCT* buf =
                    reinterpret_cast<SQL_DATE_STRUCT*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                        buf[r].year = 1970;
                        buf[r].month = 1;
                        buf[r].day = 1;
                    }
                    else
                    {
                        int64_t days = ArrowArrayViewGetIntUnsafe(
                            child, static_cast<int64_t>( r ) );
                        DaysToDate( days, &buf[r].year, &buf[r].month, &buf[r].day );
                        indicators[c_idx][static_cast<size_t>( r )] =
                            DB2ADBC_PARAM_DATE_BUF_LEN;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_TYPE_DATE,
                                       SQL_TYPE_DATE,
                                       DB2ADBC_PARAM_DATE_COL_SIZE,
                                       DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                       buf,
                                       DB2ADBC_PARAM_DATE_BUF_LEN,
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_TIME32:
            case NANOARROW_TYPE_TIME64:
            {
                size_t stride = sizeof( SQL_TIME_STRUCT );
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                SQL_TIME_STRUCT* buf =
                    reinterpret_cast<SQL_TIME_STRUCT*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                        buf[r].hour = 0;
                        buf[r].minute = 0;
                        buf[r].second = 0;
                    }
                    else
                    {
                        Status conversion =
                            TimeToCli( ArrowArrayViewGetIntUnsafe(
                                           child, static_cast<int64_t>( r ) ),
                                       col_view.time_unit,
                                       &buf[r] );
                        if( !conversion.ok() )
                        {
                            SQLFreeStmt( hstmt_, SQL_RESET_PARAMS );
                            ArrowArrayViewReset( &stream_view );
                            stream_array.release( &stream_array );
                            stream_schema.release( &stream_schema );
                            return ( conversion );
                        }
                        indicators[c_idx][static_cast<size_t>( r )] =
                            DB2ADBC_PARAM_TIME_BUF_LEN;
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_TYPE_TIME,
                                       SQL_TYPE_TIME,
                                       DB2ADBC_PARAM_TIME_COL_SIZE,
                                       DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                       buf,
                                       DB2ADBC_PARAM_TIME_BUF_LEN,
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_TIMESTAMP:
            {
                size_t stride = sizeof( SQL_TIMESTAMP_STRUCT );
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                SQL_TIMESTAMP_STRUCT* buf =
                    reinterpret_cast<SQL_TIMESTAMP_STRUCT*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                        buf[r].year = 1970;
                        buf[r].month = 1;
                        buf[r].day = 1;
                        buf[r].hour = 0;
                        buf[r].minute = 0;
                        buf[r].second = 0;
                        buf[r].fraction = 0;
                    }
                    else
                    {
                        Status conversion =
                            TimestampToCli( ArrowArrayViewGetIntUnsafe(
                                                child, static_cast<int64_t>( r ) ),
                                            col_view.time_unit,
                                            &buf[r] );
                        if( !conversion.ok() )
                        {
                            SQLFreeStmt( hstmt_, SQL_RESET_PARAMS );
                            ArrowArrayViewReset( &stream_view );
                            stream_array.release( &stream_array );
                            stream_schema.release( &stream_schema );
                            return ( conversion );
                        }
                        indicators[c_idx][static_cast<size_t>( r )] =
                            DB2ADBC_PARAM_TIMESTAMP_BUF_LEN;
                    }
                }
                rc = SQLBindParameter(
                    hstmt_,
                    param_num,
                    SQL_PARAM_INPUT,
                    SQL_C_TYPE_TIMESTAMP,
                    SQL_TYPE_TIMESTAMP,
                    static_cast<SQLULEN>(
                        TimestampPrecision( col_view.time_unit ) == 0
                            ? 19
                            : 20 + TimestampPrecision( col_view.time_unit ) ),
                    static_cast<SQLSMALLINT>( TimestampPrecision( col_view.time_unit ) ),
                    buf,
                    DB2ADBC_PARAM_TIMESTAMP_BUF_LEN,
                    indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_DECIMAL128:
            {
                size_t stride = 64;
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                char* buf = reinterpret_cast<char*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        ArrowDecimal dec;
                        ArrowDecimalInit( &dec,
                                          128,
                                          col_view.decimal_precision,
                                          col_view.decimal_scale );
                        ArrowArrayViewGetDecimalUnsafe(
                            child, static_cast<int64_t>( r ), &dec );
                        char* row_ptr = buf + r * stride;
                        ArrowBuffer dec_buf;
                        ArrowBufferInit( &dec_buf );
                        int conversion =
                            ArrowDecimalAppendStringToBuffer( &dec, &dec_buf );
                        size_t d_len = static_cast<size_t>( dec_buf.size_bytes );
                        if( conversion != NANOARROW_OK || d_len >= stride )
                        {
                            ArrowBufferReset( &dec_buf );
                            SQLFreeStmt( hstmt_, SQL_RESET_PARAMS );
                            ArrowArrayViewReset( &stream_view );
                            stream_array.release( &stream_array );
                            stream_schema.release( &stream_schema );
                            return ( conversion != NANOARROW_OK
                                         ? Status::IO( DB2ADBC_MSG_DECIMAL_STR_FAILED )
                                         : Status::InvalidArgument(
                                               "[Db2] Ingest: decimal exceeds the text "
                                               "buffer size" ) );
                        }
                        std::memcpy( row_ptr, dec_buf.data, d_len );
                        row_ptr[d_len] = '\0';
                        ArrowBufferReset( &dec_buf );
                        indicators[c_idx][static_cast<size_t>( r )] =
                            static_cast<SQLLEN>( d_len );
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_CHAR,
                                       SQL_DECIMAL,
                                       DB2ADBC_PARAM_DECIMAL_COL_SIZE,
                                       8,
                                       buf,
                                       static_cast<SQLLEN>( stride ),
                                       indicators[c_idx].data() );
                break;
            }

            case NANOARROW_TYPE_BINARY:
            case NANOARROW_TYPE_LARGE_BINARY:
            case NANOARROW_TYPE_FIXED_SIZE_BINARY:
            case NANOARROW_TYPE_BINARY_VIEW:
            {
                /*
                 *  Binary data must be bound as SQL_C_BINARY / SQL_VARBINARY.  ColumnSize
                 * is the declared column width (DB2ADBC_INGEST_VARBINARY_SIZE), not the
                 * data length; Db2 rejects a smaller value with SQLSTATE 07006.
                 */
                SQLULEN max_len = 1;
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( !ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        ArrowBufferView bv = ArrowArrayViewGetBytesUnsafe(
                            child, static_cast<int64_t>( r ) );
                        if( static_cast<SQLULEN>( bv.size_bytes ) > max_len )
                        {
                            max_len = static_cast<SQLULEN>( bv.size_bytes );
                        }
                    }
                }
                SQLULEN stride = max_len;
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                uint8_t* buf = data_bufs[c_idx].data();
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        ArrowBufferView bv = ArrowArrayViewGetBytesUnsafe(
                            child, static_cast<int64_t>( r ) );
                        if( bv.size_bytes > 0 )
                        {
                            std::memcpy( buf + r * stride,
                                         bv.data.as_uint8,
                                         static_cast<size_t>( bv.size_bytes ) );
                        }
                        indicators[c_idx][static_cast<size_t>( r )] =
                            static_cast<SQLLEN>( bv.size_bytes );
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_BINARY,
                                       SQL_VARBINARY,
                                       DB2ADBC_INGEST_VARBINARY_SIZE,
                                       DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                       buf,
                                       static_cast<SQLLEN>( stride ),
                                       indicators[c_idx].data() );
                break;
            }

            default: // STRING and others
            {
                SQLULEN max_len = 1;
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( !ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        ArrowStringView sv = ArrowArrayViewGetStringUnsafe(
                            child, static_cast<int64_t>( r ) );
                        if( static_cast<SQLULEN>( sv.size_bytes ) > max_len )
                        {
                            max_len = static_cast<SQLULEN>( sv.size_bytes );
                        }
                    }
                }
                SQLULEN stride = max_len + 1;
                data_bufs[c_idx].resize( static_cast<size_t>( nrows * stride ), 0 );
                char* buf = reinterpret_cast<char*>( data_bufs[c_idx].data() );
                for( SQLULEN r = 0; r < nrows; r++ )
                {
                    if( ArrowArrayViewIsNull( child, static_cast<int64_t>( r ) ) )
                    {
                        indicators[c_idx][static_cast<size_t>( r )] = SQL_NULL_DATA;
                    }
                    else
                    {
                        ArrowStringView sv = ArrowArrayViewGetStringUnsafe(
                            child, static_cast<int64_t>( r ) );
                        char* row_ptr = buf + r * stride;
                        std::memcpy(
                            row_ptr, sv.data, static_cast<size_t>( sv.size_bytes ) );
                        row_ptr[sv.size_bytes] = '\0';
                        indicators[c_idx][static_cast<size_t>( r )] =
                            static_cast<SQLLEN>( sv.size_bytes );
                    }
                }
                rc = SQLBindParameter( hstmt_,
                                       param_num,
                                       SQL_PARAM_INPUT,
                                       SQL_C_CHAR,
                                       SQL_VARCHAR,
                                       max_len,
                                       0,
                                       buf,
                                       static_cast<SQLLEN>( stride ),
                                       indicators[c_idx].data() );
                break;
            }
            } // end switch( arr_type )

            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                ArrowArrayViewReset( &stream_view );
                stream_array.release( &stream_array );
                if( stream_schema.release )
                {
                    stream_schema.release( &stream_schema );
                }
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt_,
                                        DB2ADBC_MSG_BIND_PARAM_FAILED ) );
            }
        } // end for( col )

        rc = SQLExecute( hstmt_ );

        Status execute_status;
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            AdbcStatusCode code = ADBC_STATUS_IO;
            if( state.table_exists_ == Statement<Db2Statement>::TableExists::kAppend )
            {
                SQLCHAR sqlstate[DB2ADBC_DIAG_STATE_LEN] = { 0 };
                SQLRETURN diag_rc = SQLGetDiagField( SQL_HANDLE_STMT,
                                                     hstmt_,
                                                     1,
                                                     SQL_DIAG_SQLSTATE,
                                                     sqlstate,
                                                     sizeof( sqlstate ),
                                                     nullptr );
                /* An undefined INSERT column means the existing table does not
                 * match the ingestion schema. Keep this classification local to
                 * append ingestion, rather than changing ordinary SQL errors. */
                if( ( diag_rc == SQL_SUCCESS || diag_rc == SQL_SUCCESS_WITH_INFO ) &&
                    ( std::memcmp( sqlstate, "42S22", 5 ) == 0 ||
                      std::memcmp( sqlstate, "42703", 5 ) == 0 ) )
                {
                    code = ADBC_STATUS_ALREADY_EXISTS;
                }
            }
            execute_status = Db2MakeStatus(
                code, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_INGEST_INSERT_FAILED );
        }

        /*
         *  Restore the default parameter-set size so a later row-at-a-time bind on
         *  this statement handle does not read nrows parameter sets.
         */

        SQLSetStmtAttr( hstmt_,
                        SQL_ATTR_PARAMSET_SIZE,
                        reinterpret_cast<SQLPOINTER>(
                            static_cast<uintptr_t>( DB2ADBC_PARAMSET_SIZE_SINGLE ) ),
                        DB2ADBC_ATTR_LEN_IGNORED );

        if( !execute_status.ok() )
        {
            ArrowArrayViewReset( &stream_view );
            stream_array.release( &stream_array );
            if( stream_schema.release )
            {
                stream_schema.release( &stream_schema );
            }
            return ( execute_status );
        }

        total += static_cast<int64_t>( nrows );
        ArrowArrayViewReset( &stream_view );
        stream_array.release( &stream_array );

    } // end while( batches )

    SQLFreeStmt( hstmt_, SQL_CLOSE );

    if( connection_ != nullptr )
    {
        SQLEndTran( SQL_HANDLE_DBC, connection_->GetHdbc(), SQL_COMMIT );
    }

    if( stream_schema.release )
    {
        stream_schema.release( &stream_schema );
    }

    ClearBindBuffers();

    /*
     *  The bind stream is fully consumed; release it so a later execute on
     *  this statement does not see an exhausted stream.
     */

    if( bind_parameters_.release != nullptr )
    {
        bind_parameters_.release( &bind_parameters_ );
    }

    return ( total );
}

/**************************************************************************
 *  Function Name = Db2Statement::GetHstmt
 *  Descriptive Name = Get statement handle
 *  Function = Returns the active SQLHSTMT handle.
 *  Input = None
 *  Output = None
 *  Return Values = SQLHSTMT handle
 **************************************************************************/
SQLHSTMT Db2Statement::GetHstmt() const
{
    return ( hstmt_ );
}

/**************************************************************************
 *  Function Name = Db2Statement::GetParameterSchemaImpl
 *  Descriptive Name = Get parameter schema for prepared statement
 *  Function = Inspects prepared statement parameters via SQLDescribeParam
 *             and builds an ArrowSchema describing input parameters.
 *  Input = state — PreparedState representing prepared query
 *  Output = schema — ArrowSchema initialized with parameter fields
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Statement::GetParameterSchemaImpl( PreparedState& state,
                                             struct ArrowSchema* schema )
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLSMALLINT n_params = 0;
    int na_rc = 0;

    (void)state;

    /*
     *  Discover how many parameters the prepared statement has.
     */

    rc = SQLNumParams( hstmt_, &n_params );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_NUM_PARAMS_FAILED ) );
    }

    /*
     *  Allocate a struct schema with one child slot per parameter.
     */

    ArrowSchemaInit( schema );
    na_rc = ArrowSchemaSetTypeStruct( schema, static_cast<int64_t>( n_params ) );
    if( na_rc != NANOARROW_OK )
    {
        return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
    }

    /*
     *  Describe each parameter and map its SQL type to the matching Arrow type.
     */

    for( SQLSMALLINT i = 0; i < n_params; i++ )
    {
        SQLSMALLINT sql_type = 0;
        SQLULEN col_size = 0;
        SQLSMALLINT decimal_dig = 0;
        SQLSMALLINT nullable = SQL_NULLABLE_UNKNOWN;
        ArrowType arrow_type = NANOARROW_TYPE_STRING;
        char param_name[32] = { 0 };

        rc = SQLDescribeParam( hstmt_,
                               static_cast<SQLUSMALLINT>( i + 1 ),
                               &sql_type,
                               &col_size,
                               &decimal_dig,
                               &nullable );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            schema->release( schema );
            /*  SQLDescribeParam is only conditionally supported by Db2 CLI —
             *  it may fail for complex prepared statements.  Return
             *  NOT_IMPLEMENTED so callers (and the validation suite) can
             *  handle the absence gracefully rather than treating it as an
             *  unrecoverable IO error. */
            return ( status::NotImplemented( DB2ADBC_MSG_DESCRIBE_PARAM_FAILED ) );
        }

        arrow_type = SqlTypeToArrowType( sql_type );

        if( arrow_type == NANOARROW_TYPE_TIMESTAMP )
        {
            auto unit = TimestampUnit( decimal_dig );
            if( !unit.has_value() )
            {
                schema->release( schema );
                return ( std::move( unit ).status() );
            }
            na_rc = ArrowSchemaSetTypeDateTime(
                schema->children[i], NANOARROW_TYPE_TIMESTAMP, unit.value(), nullptr );
        }
        else if( arrow_type == NANOARROW_TYPE_TIME32 )
        {
            na_rc = ArrowSchemaSetTypeDateTime( schema->children[i],
                                                NANOARROW_TYPE_TIME32,
                                                NANOARROW_TIME_UNIT_SECOND,
                                                nullptr );
        }
        else
        {
            na_rc = ArrowSchemaSetType( schema->children[i], arrow_type );
        }

        if( na_rc != NANOARROW_OK )
        {
            schema->release( schema );
            return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
        }

        /*
         *  Name each child "p1", "p2", ... so consumers can identify parameters.
         */

        std::snprintf(
            param_name, sizeof( param_name ), "p%d", static_cast<int>( i + 1 ) );
        ArrowSchemaSetName( schema->children[i], param_name );

        if( nullable == SQL_NULLABLE || nullable == SQL_NULLABLE_UNKNOWN )
        {
            schema->children[i]->flags |= ARROW_FLAG_NULLABLE;
        }

        (void)col_size;
        (void)decimal_dig;
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Statement::BindOneRow
 *  Descriptive Name = Bind single row of Arrow values as SQL parameters
 *  Function = Binds scalar Arrow values for a single row to SQLHSTMT via
 *             SQLBindParameter for parameterised query execution.
 *  Input = schema — struct ArrowSchema describing parameter columns
 *          view — ArrowArrayView holding row data
 *          row_idx — index of row to bind
 *  Output = None
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Statement::BindOneRow( struct ArrowSchema* schema,
                                 struct ArrowArrayView* view,
                                 int64_t row_idx )
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLSMALLINT n_cols = static_cast<SQLSMALLINT>( view->n_children );

    /*
     *  Reset all bind storage buffers so the previous row's data is gone.
     *  SQLBindParameter requires the pointed-to memory to remain valid until
     *  after SQLExecute returns — so we size the vectors here and index into
     *  them by column number below.
     */

    ClearBindBuffers();
    bind_indicators_.resize( static_cast<size_t>( n_cols ), SQL_NULL_DATA );
    bind_str_bufs_.resize( static_cast<size_t>( n_cols ) );
    bind_float_bufs_.resize( static_cast<size_t>( n_cols ) );
    bind_double_bufs_.resize( static_cast<size_t>( n_cols ) );
    bind_date_bufs_.resize( static_cast<size_t>( n_cols ) );
    bind_time_bufs_.resize( static_cast<size_t>( n_cols ) );
    bind_ts_bufs_.resize( static_cast<size_t>( n_cols ) );

    for( SQLSMALLINT col = 0; col < n_cols; col++ )
    {
        size_t idx = static_cast<size_t>( col );
        SQLUSMALLINT param_num = static_cast<SQLUSMALLINT>( col + 1 );
        ArrowArrayView* child = view->children[col];

        /*
         *  Use the LOGICAL Arrow type (from the schema format string) rather than
         *  the STORAGE type from ArrowArrayView.  Logical and storage types differ
         *  for DATE32, TIME32, TIME64, and TIMESTAMP — they store as INT32/INT64
         *  (storage_type) rather than their logical temporal type.
         */

        ArrowSchemaView schema_view;
        ArrowError ae;
        ArrowType arrow_type;

        if( ArrowSchemaViewInit( &schema_view, schema->children[col], &ae ) == 0 )
        {
            arrow_type = schema_view.type;
        }
        else
        {
            arrow_type = child->storage_type;
        }

        /*
         *  Check for NULL.  If the slot is null, bind SQL_NULL_DATA and skip.
         *  Map the Arrow storage type to the matching C type and SQL type so that
         *  Db2 CLI does not see a type mismatch (SQLSTATE 07006 / 22007) for
         *  VARBINARY and DATE columns when a NULL is bound via SQL_CHAR.
         */

        if( ArrowArrayViewIsNull( child, row_idx ) )
        {
            SQLSMALLINT null_c_type;
            SQLSMALLINT null_sql_type;
            SQLULEN null_col_size;
            void* null_buf_ptr;
            SQLLEN null_buf_len;

            /*
             *  Db2 CLI validates the data buffer pointer even when SQL_NULL_DATA is
             *  set in the indicator.  Passing nullptr causes SQLSTATE 22007 for DATE
             *  and similar types.  Point at a zeroed scratch buffer of the right type.
             */

            switch( arrow_type )
            {
            case NANOARROW_TYPE_FLOAT:
            {
                null_c_type = SQL_C_FLOAT;
                null_sql_type = SQL_REAL;
                null_col_size = 0;
                null_buf_ptr = &bind_float_bufs_[idx];
                null_buf_len = sizeof( float );
                break;
            }
            case NANOARROW_TYPE_DOUBLE:
            {
                null_c_type = SQL_C_DOUBLE;
                null_sql_type = SQL_DOUBLE;
                null_col_size = 0;
                null_buf_ptr = &bind_double_bufs_[idx];
                null_buf_len = sizeof( double );
                break;
            }
            case NANOARROW_TYPE_BINARY:
            case NANOARROW_TYPE_LARGE_BINARY:
            case NANOARROW_TYPE_FIXED_SIZE_BINARY:
            case NANOARROW_TYPE_BINARY_VIEW:
            {
                null_c_type = SQL_C_BINARY;
                null_sql_type = SQL_VARBINARY;
                null_col_size = DB2ADBC_INGEST_VARBINARY_SIZE;
                bind_str_bufs_[idx].assign( 1, '\0' );
                null_buf_ptr = const_cast<char*>( bind_str_bufs_[idx].data() );
                null_buf_len = 1;
                break;
            }
            case NANOARROW_TYPE_DATE32:
            {
                null_c_type = SQL_C_TYPE_DATE;
                null_sql_type = SQL_TYPE_DATE;
                null_col_size = DB2ADBC_PARAM_DATE_COL_SIZE;
                /*
                 *  Db2 CLI validates the date struct even when SQL_NULL_DATA is set.
                 *  Provide a valid date (1970-01-01) so the CLI does not raise 22007.
                 */
                bind_date_bufs_[idx].year = 1970;
                bind_date_bufs_[idx].month = 1;
                bind_date_bufs_[idx].day = 1;
                null_buf_ptr = &bind_date_bufs_[idx];
                null_buf_len = DB2ADBC_PARAM_DATE_BUF_LEN;
                break;
            }
            case NANOARROW_TYPE_TIME32:
            case NANOARROW_TYPE_TIME64:
            {
                null_c_type = SQL_C_TYPE_TIME;
                null_sql_type = SQL_TYPE_TIME;
                null_col_size = DB2ADBC_PARAM_TIME_COL_SIZE;
                /*
                 *  Provide a valid time (00:00:00) for the same reason.
                 */
                bind_time_bufs_[idx].hour = 0;
                bind_time_bufs_[idx].minute = 0;
                bind_time_bufs_[idx].second = 0;
                null_buf_ptr = &bind_time_bufs_[idx];
                null_buf_len = DB2ADBC_PARAM_TIME_BUF_LEN;
                break;
            }
            case NANOARROW_TYPE_TIMESTAMP:
            {
                null_c_type = SQL_C_TYPE_TIMESTAMP;
                null_sql_type = SQL_TYPE_TIMESTAMP;
                null_col_size = TimestampPrecision( schema_view.time_unit ) == 0
                                    ? 19
                                    : 20 + TimestampPrecision( schema_view.time_unit );
                /*
                 *  Provide a valid timestamp (1970-01-01 00:00:00) for the same reason.
                 */
                bind_ts_bufs_[idx].year = 1970;
                bind_ts_bufs_[idx].month = 1;
                bind_ts_bufs_[idx].day = 1;
                bind_ts_bufs_[idx].hour = 0;
                bind_ts_bufs_[idx].minute = 0;
                bind_ts_bufs_[idx].second = 0;
                bind_ts_bufs_[idx].fraction = 0;
                null_buf_ptr = &bind_ts_bufs_[idx];
                null_buf_len = DB2ADBC_PARAM_TIMESTAMP_BUF_LEN;
                break;
            }
            case NANOARROW_TYPE_DECIMAL128:
            {
                null_c_type = SQL_C_CHAR;
                null_sql_type = SQL_DECIMAL;
                null_col_size = DB2ADBC_PARAM_DECIMAL_COL_SIZE;
                bind_str_bufs_[idx].assign( 1, '\0' );
                null_buf_ptr = const_cast<char*>( bind_str_bufs_[idx].data() );
                null_buf_len = 1;
                break;
            }
            default:
            {
                null_c_type = SQL_C_CHAR;
                null_sql_type = SQL_VARCHAR;
                null_col_size = DB2ADBC_PARAM_COL_SIZE_DEFAULT;
                bind_str_bufs_[idx].assign( 1, '\0' );
                null_buf_ptr = const_cast<char*>( bind_str_bufs_[idx].data() );
                null_buf_len = 1;
                break;
            }
            }

            bind_indicators_[idx] = SQL_NULL_DATA;
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   null_c_type,
                                   null_sql_type,
                                   null_col_size,
                                   static_cast<SQLSMALLINT>(
                                       arrow_type == NANOARROW_TYPE_TIMESTAMP
                                           ? TimestampPrecision( schema_view.time_unit )
                                           : DB2ADBC_PARAM_DECIMAL_DIGITS_NONE ),
                                   null_buf_ptr,
                                   null_buf_len,
                                   &bind_indicators_[idx] );
            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt_,
                                        DB2ADBC_MSG_BIND_PARAM_FAILED ) );
            }
            continue;
        }

        /*
         *  Dispatch on the Arrow storage type — convert the value and call
         *  SQLBindParameter with the appropriate C type.
         */

        switch( arrow_type )
        {

        case NANOARROW_TYPE_INT8:
        case NANOARROW_TYPE_INT16:
        case NANOARROW_TYPE_INT32:
        case NANOARROW_TYPE_INT64:
        case NANOARROW_TYPE_UINT8:
        case NANOARROW_TYPE_UINT16:
        case NANOARROW_TYPE_UINT32:
        case NANOARROW_TYPE_UINT64:
        {
            int64_t val = ArrowArrayViewGetIntUnsafe( child, row_idx );
            bind_str_bufs_[idx] = std::to_string( val );
            bind_indicators_[idx] = static_cast<SQLLEN>( bind_str_bufs_[idx].size() );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_CHAR,
                                   SQL_VARCHAR,
                                   static_cast<SQLULEN>( bind_str_bufs_[idx].size() ),
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bind_str_bufs_[idx].size() ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_FLOAT:
        {
            bind_float_bufs_[idx] =
                static_cast<float>( ArrowArrayViewGetDoubleUnsafe( child, row_idx ) );
            bind_indicators_[idx] = 0;
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_FLOAT,
                                   SQL_REAL,
                                   0,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   &bind_float_bufs_[idx],
                                   sizeof( float ),
                                   &bind_indicators_[idx] );
            break;
        }
        case NANOARROW_TYPE_DOUBLE:
        {
            bind_double_bufs_[idx] = ArrowArrayViewGetDoubleUnsafe( child, row_idx );
            bind_indicators_[idx] = 0;
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_DOUBLE,
                                   SQL_DOUBLE,
                                   0,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   &bind_double_bufs_[idx],
                                   sizeof( double ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_BOOL:
        {
            int64_t val = ArrowArrayViewGetIntUnsafe( child, row_idx );
            bind_str_bufs_[idx] = ( val != 0 ) ? "1" : "0";
            bind_indicators_[idx] = static_cast<SQLLEN>( bind_str_bufs_[idx].size() );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_CHAR,
                                   SQL_VARCHAR,
                                   static_cast<SQLULEN>( bind_str_bufs_[idx].size() ),
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bind_str_bufs_[idx].size() ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_STRING:
        case NANOARROW_TYPE_LARGE_STRING:
        {
            ArrowStringView sv = ArrowArrayViewGetStringUnsafe( child, row_idx );
            bind_str_bufs_[idx].assign( sv.data, static_cast<size_t>( sv.size_bytes ) );
            bind_indicators_[idx] = static_cast<SQLLEN>( bind_str_bufs_[idx].size() );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_CHAR,
                                   SQL_VARCHAR,
                                   static_cast<SQLULEN>( bind_str_bufs_[idx].size() ),
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bind_str_bufs_[idx].size() ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_BINARY:
        case NANOARROW_TYPE_LARGE_BINARY:
        {
            /*
             *  ColumnSize must be the declared column width
             * (DB2ADBC_INGEST_VARBINARY_SIZE), NOT the actual data length.  Db2 rejects
             * SQL_VARBINARY binds where ColumnSize < declared column width with SQLSTATE
             * 07006.
             */
            ArrowBufferView bv = ArrowArrayViewGetBytesUnsafe( child, row_idx );
            bind_str_bufs_[idx].assign( reinterpret_cast<const char*>( bv.data.as_uint8 ),
                                        static_cast<size_t>( bv.size_bytes ) );
            bind_indicators_[idx] = static_cast<SQLLEN>( bv.size_bytes );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_BINARY,
                                   SQL_VARBINARY,
                                   DB2ADBC_INGEST_VARBINARY_SIZE,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bv.size_bytes ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_FIXED_SIZE_BINARY:
        {
            /*
             *  Fixed-width binary: ArrowArrayViewGetBytesUnsafe returns the exact
             *  element_size_bits[1]/8 bytes for this row.  ColumnSize must still be
             *  DB2ADBC_INGEST_VARBINARY_SIZE (the declared column width).
             *  DDL for FIXED_SIZE_BINARY maps to
             * VARBINARY(DB2ADBC_INGEST_VARBINARY_SIZE).
             */
            ArrowBufferView bv = ArrowArrayViewGetBytesUnsafe( child, row_idx );
            bind_str_bufs_[idx].assign( reinterpret_cast<const char*>( bv.data.as_uint8 ),
                                        static_cast<size_t>( bv.size_bytes ) );
            bind_indicators_[idx] = static_cast<SQLLEN>( bv.size_bytes );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_BINARY,
                                   SQL_VARBINARY,
                                   DB2ADBC_INGEST_VARBINARY_SIZE,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bv.size_bytes ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_BINARY_VIEW:
        {
            /*
             *  Binary-view arrays use the same ArrowArrayViewGetBytesUnsafe API as
             *  NANOARROW_TYPE_BINARY.  Bind as SQL_C_BINARY / SQL_VARBINARY with
             *  ColumnSize = DB2ADBC_INGEST_VARBINARY_SIZE (declared column width).
             */
            ArrowBufferView bv = ArrowArrayViewGetBytesUnsafe( child, row_idx );
            bind_str_bufs_[idx].assign( reinterpret_cast<const char*>( bv.data.as_uint8 ),
                                        static_cast<size_t>( bv.size_bytes ) );
            bind_indicators_[idx] = static_cast<SQLLEN>( bv.size_bytes );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_BINARY,
                                   SQL_VARBINARY,
                                   DB2ADBC_INGEST_VARBINARY_SIZE,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bv.size_bytes ),
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_DATE32:
        {
            /*
             *  Convert Arrow DATE32 (days since epoch) to SQL_DATE_STRUCT.
             *  Reverse of the epoch→days arithmetic in result_reader.cc.
             */
            int32_t days =
                static_cast<int32_t>( ArrowArrayViewGetIntUnsafe( child, row_idx ) );

            /*
             *  Add epoch offset to get proleptic Gregorian ordinal, then decompose.
             *  Algorithm: days → year/month/day via the proleptic Gregorian rules.
             */
            DaysToDate( days,
                        &bind_date_bufs_[idx].year,
                        &bind_date_bufs_[idx].month,
                        &bind_date_bufs_[idx].day );

            bind_indicators_[idx] = DB2ADBC_PARAM_DATE_BUF_LEN;
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_TYPE_DATE,
                                   SQL_TYPE_DATE,
                                   DB2ADBC_PARAM_DATE_COL_SIZE,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   &bind_date_bufs_[idx],
                                   DB2ADBC_PARAM_DATE_BUF_LEN,
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_TIME32:
        case NANOARROW_TYPE_TIME64:
        {
            UNWRAP_STATUS( TimeToCli( ArrowArrayViewGetIntUnsafe( child, row_idx ),
                                      schema_view.time_unit,
                                      &bind_time_bufs_[idx] ) );

            bind_indicators_[idx] = DB2ADBC_PARAM_TIME_BUF_LEN;
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_TYPE_TIME,
                                   SQL_TYPE_TIME,
                                   DB2ADBC_PARAM_TIME_COL_SIZE,
                                   DB2ADBC_PARAM_DECIMAL_DIGITS_NONE,
                                   &bind_time_bufs_[idx],
                                   DB2ADBC_PARAM_TIME_BUF_LEN,
                                   &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_TIMESTAMP:
        {
            UNWRAP_STATUS( TimestampToCli( ArrowArrayViewGetIntUnsafe( child, row_idx ),
                                           schema_view.time_unit,
                                           &bind_ts_bufs_[idx] ) );
            bind_indicators_[idx] = DB2ADBC_PARAM_TIMESTAMP_BUF_LEN;
            rc = SQLBindParameter(
                hstmt_,
                param_num,
                SQL_PARAM_INPUT,
                SQL_C_TYPE_TIMESTAMP,
                SQL_TYPE_TIMESTAMP,
                static_cast<SQLULEN>(
                    TimestampPrecision( schema_view.time_unit ) == 0
                        ? 19
                        : 20 + TimestampPrecision( schema_view.time_unit ) ),
                static_cast<SQLSMALLINT>( TimestampPrecision( schema_view.time_unit ) ),
                &bind_ts_bufs_[idx],
                DB2ADBC_PARAM_TIMESTAMP_BUF_LEN,
                &bind_indicators_[idx] );
            break;
        }

        case NANOARROW_TYPE_DECIMAL128:
        {
            /*
             *  Convert Arrow DECIMAL128 to its decimal string representation and bind
             *  as SQL_C_CHAR / SQL_DECIMAL.  ArrowDecimalAppendStringToBuffer writes
             *  the sign-aware decimal string (e.g. "123.45678900") into a nanoarrow
             *  ArrowBuffer which we then move into bind_str_bufs_[idx].
             */
            struct ArrowDecimal dec;
            struct ArrowBuffer buf;
            ArrowBufferInit( &buf );
            ArrowDecimalInit(
                &dec, 128, schema_view.decimal_precision, schema_view.decimal_scale );
            ArrowArrayViewGetDecimalUnsafe( child, row_idx, &dec );
            if( ArrowDecimalAppendStringToBuffer( &dec, &buf ) != NANOARROW_OK )
            {
                ArrowBufferReset( &buf );
                return ( status::IO( DB2ADBC_MSG_DECIMAL_STR_FAILED ) );
            }
            bind_str_bufs_[idx].assign( reinterpret_cast<const char*>( buf.data ),
                                        static_cast<size_t>( buf.size_bytes ) );
            ArrowBufferReset( &buf );
            bind_indicators_[idx] = static_cast<SQLLEN>( bind_str_bufs_[idx].size() );
            rc = SQLBindParameter( hstmt_,
                                   param_num,
                                   SQL_PARAM_INPUT,
                                   SQL_C_CHAR,
                                   SQL_DECIMAL,
                                   static_cast<SQLULEN>( schema_view.decimal_precision ),
                                   static_cast<SQLSMALLINT>( schema_view.decimal_scale ),
                                   const_cast<char*>( bind_str_bufs_[idx].data() ),
                                   static_cast<SQLLEN>( bind_str_bufs_[idx].size() ),
                                   &bind_indicators_[idx] );
            break;
        }

        default:
        {
            return ( status::NotImplemented( DB2ADBC_MSG_BIND_UNSUPPORTED_TYPE ) );
        }

        } // end switch( arrow_type )

        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt_,
                                    DB2ADBC_MSG_BIND_PARAM_FAILED ) );
        }

    } // end for( col )

    return ( Status::Ok() );
}

} // end namespace adbc::db2
