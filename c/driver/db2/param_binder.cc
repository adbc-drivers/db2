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

#include "param_binder.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"
#include "error.h"
#include "nanoarrow/nanoarrow.h"

namespace adbc::db2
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

/**************************************************************************
 *  Function Name = Db2ParamBinder::Db2ParamBinder
 *  Descriptive Name = Construct an empty binder
 *  Function = Zeroes the stream, schema and batch holders.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2ParamBinder::Db2ParamBinder()
    : have_schema_( false ), have_batch_( false ), next_row_( 0 )
{
    std::memset( &stream_, 0, sizeof( stream_ ) );
    std::memset( &schema_, 0, sizeof( schema_ ) );
    std::memset( &batch_, 0, sizeof( batch_ ) );
    ArrowArrayViewInitFromType( &view_, NANOARROW_TYPE_STRUCT );
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::~Db2ParamBinder
 *  Descriptive Name = Destroy the binder
 *  Function = Releases the batch, schema and adopted stream.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2ParamBinder::~Db2ParamBinder()
{
    ReleaseStream();
    ArrowArrayViewReset( &view_ );
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::ClearBuffers
 *  Descriptive Name = Clear temporary parameter bind buffers
 *  Function = Clears all indicator and typed parameter bind vectors.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ParamBinder::ClearBuffers()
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
 *  Function Name = Db2ParamBinder::ResetParams
 *  Descriptive Name = Release CLI parameter bindings
 *  Function = Frees the SQLBindParameter bindings on hstmt and clears the
 *             driver-side bind buffers they pointed at.
 *  Input = hstmt — statement handle (may be SQL_NULL_HSTMT)
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ParamBinder::ResetParams( SQLHSTMT hstmt )
{
    if( hstmt != SQL_NULL_HSTMT )
    {
        SQLFreeStmt( hstmt, SQL_RESET_PARAMS );
    }
    ClearBuffers();
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::TakeStream
 *  Descriptive Name = Adopt a parameter stream
 *  Function = Moves stream into the binder; the caller's struct is left
 *             with a null release callback.
 *  Input = stream — ArrowArrayStream of parameter batches
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ParamBinder::TakeStream( struct ArrowArrayStream* stream )
{
    ReleaseStream();
    stream_ = *stream;
    std::memset( stream, 0, sizeof( *stream ) );
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::ReleaseStream
 *  Descriptive Name = Release the adopted parameter stream
 *  Function = Drops the current batch, the cached schema and the stream so
 *             the binder can adopt a new stream with no stale state.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ParamBinder::ReleaseStream()
{
    ReleaseBatch();
    if( schema_.release != nullptr )
    {
        schema_.release( &schema_ );
    }
    std::memset( &schema_, 0, sizeof( schema_ ) );
    have_schema_ = false;
    if( stream_.release != nullptr )
    {
        stream_.release( &stream_ );
    }
    std::memset( &stream_, 0, sizeof( stream_ ) );
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::ReleaseBatch
 *  Descriptive Name = Drop the current parameter batch
 *  Function = Resets the array view and releases the batch.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ParamBinder::ReleaseBatch()
{
    if( have_batch_ )
    {
        ArrowArrayViewReset( &view_ );
        ArrowArrayViewInitFromType( &view_, NANOARROW_TYPE_STRUCT );
        batch_.release( &batch_ );
        have_batch_ = false;
    }
    next_row_ = 0;
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::HasMore
 *  Descriptive Name = Test whether an unbound parameter row remains
 *  Function = Reads the schema on first use and pulls batches (skipping
 *             empty ones) until a row is available or the stream ends.
 *  Input = None
 *  Output = more — true when BindNext can bind another row
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2ParamBinder::HasMore( bool* more )
{
    ArrowError ae;
    int na_rc = 0;

    *more = false;

    if( stream_.release == nullptr )
    {
        return ( Status::Ok() );
    }

    if( !have_schema_ )
    {
        na_rc = stream_.get_schema( &stream_, &schema_ );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_BIND_GET_SCHEMA_FAILED ) );
        }
        have_schema_ = true;
    }

    while( true )
    {
        if( have_batch_ && next_row_ < batch_.length )
        {
            *more = true;
            return ( Status::Ok() );
        }

        ReleaseBatch();

        std::memset( &batch_, 0, sizeof( batch_ ) );
        na_rc = stream_.get_next( &stream_, &batch_ );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_BIND_GET_BATCH_FAILED ) );
        }
        if( batch_.release == nullptr )
        {
            return ( Status::Ok() );
        }
        have_batch_ = true;

        na_rc = ArrowArrayViewInitFromSchema( &view_, &schema_, &ae );
        if( na_rc != NANOARROW_OK )
        {
            ReleaseBatch();
            return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_VIEW_FAILED ) );
        }
        na_rc = ArrowArrayViewSetArray( &view_, &batch_, &ae );
        if( na_rc != NANOARROW_OK )
        {
            ReleaseBatch();
            return ( status::IO( DB2ADBC_MSG_BIND_ARRAY_SET_FAILED ) );
        }
    } // end while( true )
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::BindNext
 *  Descriptive Name = Bind the next parameter row from the stream
 *  Function = Binds the next unbound row to hstmt and advances the cursor.
 *  Input = hstmt — statement handle to bind against
 *  Output = None
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2ParamBinder::BindNext( SQLHSTMT hstmt )
{
    bool more = false;
    Status result = Status::Ok();

    UNWRAP_STATUS( HasMore( &more ) );
    if( !more )
    {
        return ( status::InvalidArgument( DB2ADBC_MSG_BIND_QUERY_NO_ROWS ) );
    }

    result = BindRow( hstmt, &schema_, &view_, next_row_ );
    next_row_++;

    return ( result );
}

/**************************************************************************
 *  Function Name = Db2ParamBinder::BindRow
 *  Descriptive Name = Bind single row of Arrow values as SQL parameters
 *  Function = Binds scalar Arrow values for a single row to SQLHSTMT via
 *             SQLBindParameter for parameterised query execution.
 *  Input = hstmt — statement handle to bind against
 *          schema — struct ArrowSchema describing parameter columns
 *          view — ArrowArrayView holding row data
 *          row_idx — index of row to bind
 *  Output = None
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2ParamBinder::BindRow( SQLHSTMT hstmt,
                                struct ArrowSchema* schema,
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

    ClearBuffers();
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
            rc = SQLBindParameter( hstmt,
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
                                        hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            rc = SQLBindParameter( hstmt,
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
                hstmt,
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
            rc = SQLBindParameter( hstmt,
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
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt, DB2ADBC_MSG_BIND_PARAM_FAILED ) );
        }

    } // end for( col )

    return ( Status::Ok() );
}

} // end namespace adbc::db2
