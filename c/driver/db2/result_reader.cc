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

#include "result_reader.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_conn_control.h"
#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"
#include "db2_utf.h"
#include "error.h"
#include "nanoarrow/nanoarrow.h"
#include "type_mapping.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2ResultReader
 *  Descriptive Name = Constructor
 *  Function = Initializes member variables and scratch buffers.
 *  Input = hstmt — active Db2 statement handle
 *          control — connection lifecycle control block
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2ResultReader::Db2ResultReader( SQLHSTMT hstmt,
                                  std::shared_ptr<Db2ConnControl> control,
                                  int64_t batch_size )
    : hstmt_( hstmt ), control_( std::move( control ) ), col_count_( 0 ), done_( false ),
      last_error_(), cols_(),
      batch_size_( static_cast<SQLULEN>( batch_size > 0 ? batch_size
                                                        : DB2ADBC_RESULT_BATCH_SIZE ) ),
      rows_fetched_( 0 )
{
    std::memset( &schema_, 0, sizeof( schema_ ) );
    wchar_buf_.resize( DB2ADBC_WCHAR_FETCH_BUF_LEN / sizeof( SQLWCHAR ) );
    utf8_buf_.resize( DB2ADBC_UTF8_BUF_LEN );
}

/**************************************************************************
 *  Function Name = ~Db2ResultReader
 *  Descriptive Name = Destructor
 *  Function = Releases schema and frees statement handle if connection alive.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2ResultReader::~Db2ResultReader()
{
    if( schema_.release != nullptr )
    {
        schema_.release( &schema_ );
    }

    /*
     *  The reader owns hstmt_ (transferred from Db2Statement::ExecuteQueryImpl).
     *  Free it only if the parent connection is still alive.  If the connection
     *  was released first, SQLDisconnect already reclaimed every child statement
     *  handle on that DBC — calling SQLFreeHandle(STMT) again would be a
     *  use-after-free producing HY010 (Function sequence error) from the CLI.
     *
     *  We acquire the control mutex for the same window that ReleaseImpl holds it
     *  (alive=false + SQLDisconnect + SQLFreeHandle(DBC)), so there is no race
     *  between "check alive" and "free DBC handle".
     */

    if( hstmt_ != SQL_NULL_HSTMT )
    {
        if( control_ )
        {
            std::lock_guard<std::mutex> lock( control_->mu );
            if( control_->alive )
            {
                SQLFreeHandle( SQL_HANDLE_STMT, hstmt_ );
            }
        }
        else
        {
            SQLFreeHandle( SQL_HANDLE_STMT, hstmt_ );
        }
        hstmt_ = SQL_NULL_HSTMT;
    }
}

/**************************************************************************
 *  Function Name = SetParamRepeat
 *  Descriptive Name = Run the statement once per remaining parameter row
 *  Function = Stores the binder holding the unbound parameter rows and the
 *             SQL text used to re-execute, so FetchBatch can chain the
 *             result sets of every bound row into one stream.
 *  Input = binder — owns the remaining parameter rows and the bind buffers
 *          sql — ad-hoc SQL text, or empty for a prepared statement
 *  Output = None
 *  Return Values = None
 **************************************************************************/
void Db2ResultReader::SetParamRepeat( std::unique_ptr<Db2ParamBinder> binder,
                                      std::string sql )
{
    param_binder_ = std::move( binder );
    repeat_sql_ = std::move( sql );
}

/**************************************************************************
 *  Function Name = Inspect
 *  Descriptive Name = Schema inspection and column binding
 *  Function = Discovers column count and types, constructs ArrowSchema,
 *             and binds rowset memory buffers using SQLBindCol.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, Status::IO on CLI error
 **************************************************************************/
Status Db2ResultReader::Inspect()
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLSMALLINT n_cols = 0;
    ArrowError na_error;
    int na_rc = 0;

    /*
     *  Get the number of result columns.
     */

    rc = SQLNumResultCols( hstmt_, &n_cols );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( status::IO( DB2ADBC_MSG_NUM_COLS_FAILED ) );
    }
    col_count_ = n_cols;

    /*
     *  Initialise the top-level struct schema and allocate + init child slots.
     *  ArrowSchemaSetTypeStruct allocates children AND calls ArrowSchemaInit on
     *  each one, so children[i]->format and other pointer fields are zeroed
     *  before we call ArrowSchemaInitFromType on them below.
     */

    ArrowSchemaInit( &schema_ );
    na_rc = ArrowSchemaSetTypeStruct( &schema_, col_count_ );
    if( na_rc != NANOARROW_OK )
    {
        return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
    }

    c_types_.resize( static_cast<size_t>( col_count_ ) );
    cols_.resize( static_cast<size_t>( col_count_ ) );

    bool has_lob = false;
    int64_t row_width = 0;

    /*
     *  Describe each column, populate metadata and set the matching Arrow schema type.
     */

    for( SQLSMALLINT i = 0; i < col_count_; i++ )
    {
        SQLCHAR col_name[256] = { 0 };
        SQLSMALLINT name_len = 0;
        SQLSMALLINT col_type = 0;
        SQLULEN col_size = 0;
        SQLSMALLINT decimal_dig = 0;
        SQLSMALLINT nullable = 0;
        ArrowType arrow_type = NANOARROW_TYPE_STRING;

        rc = SQLDescribeCol( hstmt_,
                             static_cast<SQLUSMALLINT>( i + 1 ),
                             col_name,
                             static_cast<SQLSMALLINT>( sizeof( col_name ) ),
                             &name_len,
                             &col_type,
                             &col_size,
                             &decimal_dig,
                             &nullable );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( status::IO( DB2ADBC_MSG_DESCRIBE_COL_FAILED ) );
        }

        arrow_type = SqlTypeToArrowType( col_type );
        SQLSMALLINT c_type = SqlTypeToCType( col_type );
        c_types_[static_cast<size_t>( i )] = c_type;

        Db2ResultColBuffer& cb = cols_[static_cast<size_t>( i )];
        cb.sql_type = col_type;
        cb.col_size = col_size;
        cb.decimal_digits = decimal_dig;
        cb.nullable = nullable;
        cb.arrow_type = arrow_type;
        cb.c_type = c_type;

        cb.is_lob = ( col_type == SQL_CLOB || col_type == SQL_BLOB ||
                      col_type == SQL_DBCLOB || col_type == SQL_LONGVARCHAR ||
                      col_type == SQL_LONGVARBINARY || col_type == SQL_LONGVARGRAPHIC );
        if( cb.is_lob )
        {
            has_lob = true;
        }

        switch( c_type )
        {
        case SQL_C_SHORT:
            cb.element_size = sizeof( SQLSMALLINT );
            break;
        case SQL_C_LONG:
            cb.element_size = sizeof( SQLINTEGER );
            break;
        case SQL_C_SBIGINT:
            cb.element_size = sizeof( SQLBIGINT );
            break;
        case SQL_C_FLOAT:
            cb.element_size = sizeof( SQLREAL );
            break;
        case SQL_C_DOUBLE:
            cb.element_size = sizeof( SQLDOUBLE );
            break;
        case SQL_C_BIT:
            cb.element_size = sizeof( SQLCHAR );
            break;
        case SQL_C_TYPE_DATE:
            cb.element_size = sizeof( SQL_DATE_STRUCT );
            break;
        case SQL_C_TYPE_TIME:
            cb.element_size = sizeof( SQL_TIME_STRUCT );
            break;
        case SQL_C_TYPE_TIMESTAMP:
            cb.element_size = sizeof( SQL_TIMESTAMP_STRUCT );
            break;
        case SQL_C_CHAR:
            cb.element_size = ( col_size > 0 && col_size < DB2ADBC_MAX_VARCHAR_BUF_LEN )
                                  ? ( col_size + 1 )
                                  : DB2ADBC_MAX_VARCHAR_BUF_LEN;
            break;
        case SQL_C_WCHAR:
            cb.element_size = ( col_size > 0 && ( col_size + 1 ) * sizeof( SQLWCHAR ) <
                                                    DB2ADBC_MAX_VARCHAR_BUF_LEN )
                                  ? ( ( col_size + 1 ) * sizeof( SQLWCHAR ) )
                                  : DB2ADBC_MAX_VARCHAR_BUF_LEN;
            break;
        case SQL_C_BINARY:
            cb.element_size = ( col_size > 0 && col_size < DB2ADBC_MAX_VARCHAR_BUF_LEN )
                                  ? col_size
                                  : DB2ADBC_MAX_VARCHAR_BUF_LEN;
            break;
        default:
            cb.element_size = DB2ADBC_MAX_VARCHAR_BUF_LEN;
            break;
        }

        row_width += static_cast<int64_t>( cb.element_size ) +
                     static_cast<int64_t>( sizeof( SQLLEN ) );

        /*
         *  TIMESTAMP and TIME32 have no format template in ArrowSchemaFormatTemplate
         *  (nanoarrow returns NULL for them), so ArrowSchemaInitFromType would return
         *  EINVAL.  Use ArrowSchemaSetTypeDateTime directly instead — the child was
         *  already ArrowSchemaInit-ed by ArrowSchemaSetTypeStruct above.
         *  All other types have valid template strings and work with
         * ArrowSchemaInitFromType.
         */
        if( arrow_type == NANOARROW_TYPE_TIMESTAMP )
        {
            ArrowTimeUnit unit;
            UNWRAP_RESULT( unit, TimestampUnit( decimal_dig ) );
            switch( unit )
            {
            case NANOARROW_TIME_UNIT_SECOND:
                cb.timestamp_ticks_per_second = 1;
                break;
            case NANOARROW_TIME_UNIT_MILLI:
                cb.timestamp_ticks_per_second = 1000;
                break;
            case NANOARROW_TIME_UNIT_MICRO:
                cb.timestamp_ticks_per_second = 1000000;
                break;
            case NANOARROW_TIME_UNIT_NANO:
                cb.timestamp_ticks_per_second = 1000000000;
                break;
            }
            na_rc = ArrowSchemaSetTypeDateTime(
                schema_.children[i], NANOARROW_TYPE_TIMESTAMP, unit, nullptr );
            if( na_rc != NANOARROW_OK )
            {
                return ( status::IO( DB2ADBC_MSG_SCHEMA_DATETIME_FAILED ) );
            }
        }
        else if( arrow_type == NANOARROW_TYPE_TIME32 )
        {
            na_rc = ArrowSchemaSetTypeDateTime( schema_.children[i],
                                                NANOARROW_TYPE_TIME32,
                                                NANOARROW_TIME_UNIT_SECOND,
                                                nullptr );
            if( na_rc != NANOARROW_OK )
            {
                return ( status::IO( DB2ADBC_MSG_SCHEMA_DATETIME_FAILED ) );
            }
        }
        else
        {
            na_rc = ArrowSchemaSetType( schema_.children[i], arrow_type );
            if( na_rc != NANOARROW_OK )
            {
                return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
            }
        }

        na_rc = ArrowSchemaSetName( schema_.children[i],
                                    reinterpret_cast<const char*>( col_name ) );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_SCHEMA_ALLOC_FAILED ) );
        }

        if( nullable == SQL_NULLABLE || nullable == SQL_NULLABLE_UNKNOWN )
        {
            schema_.children[i]->flags |= ARROW_FLAG_NULLABLE;
        }

        (void)na_error;
    }

    /*
     *  Calculate effective batch size.
     */

    if( has_lob )
    {
        batch_size_ = 1;
    }
    else
    {
        if( row_width < 1 )
        {
            row_width = 1;
        }
        int64_t max_rows = DB2ADBC_MAX_ROWSET_BYTES / row_width;
        if( max_rows < 1 )
        {
            max_rows = 1;
        }
        int64_t eff_batch = static_cast<int64_t>( batch_size_ );
        if( eff_batch > max_rows )
        {
            eff_batch = max_rows;
        }
        if( eff_batch < 1 )
        {
            eff_batch = 1;
        }
        batch_size_ = static_cast<SQLULEN>( eff_batch );
    }

    rc = SQLSetStmtAttr(
        hstmt_,
        SQL_ATTR_ROW_ARRAY_SIZE,
        reinterpret_cast<SQLPOINTER>( static_cast<uintptr_t>( batch_size_ ) ),
        DB2ADBC_ATTR_LEN_IGNORED );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_SET_STMT_ATTR_FAILED ) );
    }

    rc = SQLSetStmtAttr( hstmt_,
                         SQL_ATTR_ROWS_FETCHED_PTR,
                         reinterpret_cast<SQLPOINTER>( &rows_fetched_ ),
                         DB2ADBC_ATTR_LEN_IGNORED );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_SET_STMT_ATTR_FAILED ) );
    }

    /*
     *  Bind column buffers.
     */

    for( SQLSMALLINT i = 0; i < col_count_; i++ )
    {
        Db2ResultColBuffer& cb = cols_[static_cast<size_t>( i )];
        if( !cb.is_lob )
        {
            cb.data.resize( static_cast<size_t>( cb.element_size * batch_size_ ), 0 );
            cb.indicator.resize( static_cast<size_t>( batch_size_ ), 0 );
            rc = SQLBindCol( hstmt_,
                             static_cast<SQLUSMALLINT>( i + 1 ),
                             cb.c_type,
                             cb.data.data(),
                             static_cast<SQLLEN>( cb.element_size ),
                             cb.indicator.data() );
            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt_,
                                        DB2ADBC_MSG_BIND_COL_FAILED ) );
            }
        }
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = ExportStream
 *  Descriptive Name = ArrowArrayStream export
 *  Function = Connects stream callbacks to Db2ResultReader methods.
 *  Input = out — destination ArrowArrayStream struct
 *  Output = out is initialized
 *  Return Values = None
 **************************************************************************/
void Db2ResultReader::ExportStream( struct ArrowArrayStream* out )
{
    out->get_schema = &Db2ResultReader::GetSchema;
    out->get_next = &Db2ResultReader::GetNext;
    out->get_last_error = &Db2ResultReader::GetLastError;
    out->release = &Db2ResultReader::Release;
    out->private_data = this;
}

/**************************************************************************
 *  Function Name = GetSchema
 *  Descriptive Name = ArrowArrayStream get_schema callback
 *  Function = Performs deep copy of schema_ into out.
 *  Input = stream — ArrowArrayStream pointer
 *          out — destination ArrowSchema pointer
 *  Output = out contains copied schema
 *  Return Values = 0 on success, nanoarrow error code otherwise
 **************************************************************************/
int Db2ResultReader::GetSchema( struct ArrowArrayStream* stream, struct ArrowSchema* out )
{
    auto* self = reinterpret_cast<Db2ResultReader*>( stream->private_data );
    return ( ArrowSchemaDeepCopy( &self->schema_, out ) );
}

/**************************************************************************
 *  Function Name = GetNext
 *  Descriptive Name = ArrowArrayStream get_next callback
 *  Function = Fetches next batch of rows into out.
 *  Input = stream — ArrowArrayStream pointer
 *          out — destination ArrowArray pointer
 *  Output = out populated with record batch
 *  Return Values = 0 on success, EIO / nanoarrow error on failure
 **************************************************************************/
int Db2ResultReader::GetNext( struct ArrowArrayStream* stream, struct ArrowArray* out )
{
    auto* self = reinterpret_cast<Db2ResultReader*>( stream->private_data );
    int na_rc = 0;

    std::memset( out, 0, sizeof( *out ) );

    if( self->done_ )
    {
        return ( 0 );
    }

    na_rc = ArrowArrayInitFromSchema( out, &self->schema_, nullptr );
    if( na_rc != NANOARROW_OK )
    {
        self->last_error_ = DB2ADBC_MSG_ARRAY_INIT_FAILED;
        return ( na_rc );
    }

    na_rc = ArrowArrayStartAppending( out );
    if( na_rc != NANOARROW_OK )
    {
        self->last_error_ = DB2ADBC_MSG_ARRAY_INIT_FAILED;
        ArrowArrayRelease( out );
        return ( na_rc );
    }

    Status fetch_status = self->FetchBatch( out );
    if( !fetch_status.ok() )
    {
        AdbcError error = ADBC_ERROR_INIT;
        AdbcStatusCode code = fetch_status.ToAdbc( &error );
        self->last_error_ = error.message ? error.message : DB2ADBC_MSG_FETCH_FAILED;
        if( error.release )
        {
            error.release( &error );
        }
        ArrowArrayRelease( out );
        return ( code == ADBC_STATUS_INVALID_ARGUMENT ? EINVAL : EIO );
    }

    /*
     *  If no rows were fetched, signal end-of-stream per Arrow C Stream Interface.
     */

    if( out->length == 0 )
    {
        ArrowArrayRelease( out );
        std::memset( out, 0, sizeof( *out ) );
        return ( 0 );
    }

    ArrowError na_error;
    na_rc = ArrowArrayFinishBuildingDefault( out, &na_error );
    if( na_rc != NANOARROW_OK )
    {
        self->last_error_ = DB2ADBC_MSG_ARRAY_FINISH_FAILED;
        ArrowArrayRelease( out );
        return ( na_rc );
    }

    return ( 0 );
}

/**************************************************************************
 *  Function Name = GetLastError
 *  Descriptive Name = ArrowArrayStream get_last_error callback
 *  Function = Returns last error message string or nullptr.
 *  Input = stream — ArrowArrayStream pointer
 *  Output = None
 *  Return Values = const char* error string or nullptr
 **************************************************************************/
const char* Db2ResultReader::GetLastError( struct ArrowArrayStream* stream )
{
    auto* self = reinterpret_cast<Db2ResultReader*>( stream->private_data );
    if( self->last_error_.empty() )
    {
        return ( nullptr );
    }
    return ( self->last_error_.c_str() );
}

/**************************************************************************
 *  Function Name = Release
 *  Descriptive Name = ArrowArrayStream release callback
 *  Function = Deletes Db2ResultReader instance.
 *  Input = stream — ArrowArrayStream pointer
 *  Output = stream cleared
 *  Return Values = None
 **************************************************************************/
void Db2ResultReader::Release( struct ArrowArrayStream* stream )
{
    auto* self = reinterpret_cast<Db2ResultReader*>( stream->private_data );
    delete self;
    stream->private_data = nullptr;
    stream->release = nullptr;
}

/**************************************************************************
 *  Function Name = IsFixedWidthBulkCopyable
 *  Descriptive Name = Check if Arrow type supports memcpy bulk fast path
 *  Function = Returns true for INT16/32/64 and FLOAT/DOUBLE.
 *  Input = type — ArrowType enum value
 *  Output = None
 *  Return Values = bool
 **************************************************************************/
static bool IsFixedWidthBulkCopyable( ArrowType type )
{
    switch( type )
    {
    case NANOARROW_TYPE_INT16:
    case NANOARROW_TYPE_INT32:
    case NANOARROW_TYPE_INT64:
    case NANOARROW_TYPE_FLOAT:
    case NANOARROW_TYPE_DOUBLE:
        return ( true );
    default:
        return ( false );
    }
}

/**************************************************************************
 *  Function Name = FixedWidthBytes
 *  Descriptive Name = Byte width of fixed-width Arrow types
 *  Function = Returns sizeof element in bytes for fixed width types.
 *  Input = type — ArrowType enum value
 *  Output = None
 *  Return Values = int byte width (0 if unsupported)
 **************************************************************************/
static int FixedWidthBytes( ArrowType type )
{
    switch( type )
    {
    case NANOARROW_TYPE_INT16:
        return ( sizeof( int16_t ) );
    case NANOARROW_TYPE_INT32:
        return ( sizeof( int32_t ) );
    case NANOARROW_TYPE_INT64:
        return ( sizeof( int64_t ) );
    case NANOARROW_TYPE_FLOAT:
        return ( sizeof( float ) );
    case NANOARROW_TYPE_DOUBLE:
        return ( sizeof( double ) );
    default:
        return ( 0 );
    }
}

/**************************************************************************
 *  Function Name = BulkCopyFixedWidth
 *  Descriptive Name = Direct memcpy bulk copy for fixed width columns
 *  Function = Populates nanoarrow data buffer and bitmask from indicator.
 *  Input = child — ArrowArray destination node
 *          cb — Column buffer
 *          nrows — Row count
 *  Output = child data and validity populated
 *  Return Values = 0 on success, ENOMEM / EINVAL on error
 **************************************************************************/
static int BulkCopyFixedWidth( struct ArrowArray* child,
                               const Db2ResultColBuffer& cb,
                               int64_t nrows )
{
    int width = FixedWidthBytes( cb.arrow_type );
    if( width == 0 )
    {
        return ( EINVAL );
    }

    ArrowBuffer* data_buf = ArrowArrayBuffer( child, 1 );
    if( ArrowBufferReserve( data_buf, nrows * width ) != NANOARROW_OK )
    {
        return ( ENOMEM );
    }
    std::memcpy( data_buf->data, cb.data.data(), static_cast<size_t>( nrows * width ) );
    data_buf->size_bytes = nrows * width;

    ArrowBuffer* validity_buf = ArrowArrayBuffer( child, 0 );
    int64_t bitmap_bytes = ( nrows + 7 ) / 8;
    if( ArrowBufferReserve( validity_buf, bitmap_bytes ) != NANOARROW_OK )
    {
        return ( ENOMEM );
    }
    std::memset( validity_buf->data, 0xFF, static_cast<size_t>( bitmap_bytes ) );
    validity_buf->size_bytes = bitmap_bytes;

    int64_t null_count = 0;
    for( int64_t i = 0; i < nrows; i++ )
    {
        if( cb.indicator[static_cast<size_t>( i )] == SQL_NULL_DATA )
        {
            reinterpret_cast<uint8_t*>( validity_buf->data )[i / 8] &=
                ~( 1 << ( i % 8 ) );
            null_count++;
            std::memset( reinterpret_cast<uint8_t*>( data_buf->data ) + i * width,
                         0,
                         static_cast<size_t>( width ) );
        }
    }

    child->length = nrows;
    child->null_count = null_count;
    return ( 0 );
}

/**************************************************************************
 *  Function Name = ExecuteNextParamRow
 *  Descriptive Name = Execute the statement for the next parameter row
 *  Function = Closes the finished cursor, binds the next bound parameter row
 *             and re-executes (SQLExecute when prepared, SQLExecDirect for
 *             ad-hoc SQL).
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, error status otherwise
 **************************************************************************/
Status Db2ResultReader::ExecuteNextParamRow()
{
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR* sql_str = reinterpret_cast<SQLCHAR*>( repeat_sql_.data() );
    SQLINTEGER sql_len = static_cast<SQLINTEGER>( repeat_sql_.size() );

    /*
     *  Close the finished cursor.  The SQLBindCol column bindings and the
     *  rowset size stay in place, so Inspect() is not repeated.
     */

    rc = SQLFreeStmt( hstmt_, SQL_CLOSE );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_CLOSE_CURSOR_FAILED ) );
    }

    UNWRAP_STATUS( param_binder_->BindNext( hstmt_ ) );

    if( repeat_sql_.empty() )
    {
        rc = SQLExecute( hstmt_ );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_EXECUTE_FAILED ) );
        }
    }
    else
    {
        rc = SQLExecDirect( hstmt_, sql_str, sql_len );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt_,
                                    DB2ADBC_MSG_EXEC_DIRECT_FAILED ) );
        }
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = FetchBatch
 *  Descriptive Name = Fetch and populate Arrow array batch
 *  Function = Invokes SQLFetch once per batch and populates Arrow array
 *             children directly from pre-bound column memory.  When the
 *             result set is exhausted and parameter rows remain, runs the
 *             statement again for the next row and keeps fetching.
 *  Input = array — ArrowArray to append rows into
 *  Output = array length updated with fetched rows
 *  Return Values = Status::Ok() on success, error status otherwise
 **************************************************************************/
Status Db2ResultReader::FetchBatch( struct ArrowArray* array )
{
    SQLCHAR char_buf[DB2ADBC_LOB_CHUNK_SIZE] = { 0 };
    SQLCHAR bin_buf[DB2ADBC_LOB_CHUNK_SIZE] = { 0 };
    SQLWCHAR wchar_chunk[DB2ADBC_LOB_CHUNK_SIZE / sizeof( SQLWCHAR )] = { 0 };
    SQLLEN ind = 0;
    SQLRETURN rc = SQL_SUCCESS;
    int na_rc = 0;

    rows_fetched_ = 0;
    rc = SQLFetch( hstmt_ );

    /*
     *  End of this result set.  If bound parameter rows remain, execute the
     *  statement again for the next row; a row that returns no data simply
     *  moves on to the following one.
     */

    while( rc == SQL_NO_DATA && param_binder_ != nullptr )
    {
        bool more_rows = false;

        UNWRAP_STATUS( param_binder_->HasMore( &more_rows ) );
        if( !more_rows )
        {
            break;
        }
        UNWRAP_STATUS( ExecuteNextParamRow() );
        rows_fetched_ = 0;
        rc = SQLFetch( hstmt_ );
    } // end while( more parameter rows )

    if( rc == SQL_NO_DATA )
    {
        done_ = true;
        if( param_binder_ != nullptr )
        {
            param_binder_->ResetParams( hstmt_ );
        }
        return ( Status::Ok() );
    }
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt_, DB2ADBC_MSG_FETCH_FAILED ) );
    }

    SQLULEN nrows = rows_fetched_;
    if( nrows == 0 )
    {
        nrows = 1;
    }

    ArrowArrayReserve( array, static_cast<int64_t>( nrows ) );

    /*
     *  Fast path: bulk copy fixed-width columns in one contiguous memcpy pass.
     */
    for( SQLSMALLINT col = 0; col < col_count_; col++ )
    {
        Db2ResultColBuffer& cb = cols_[static_cast<size_t>( col )];
        if( !cb.is_lob && IsFixedWidthBulkCopyable( cb.arrow_type ) )
        {
            int copy_rc = BulkCopyFixedWidth(
                array->children[col], cb, static_cast<int64_t>( nrows ) );
            if( copy_rc != 0 )
            {
                return ( status::IO( DB2ADBC_MSG_ARRAY_INIT_FAILED ) );
            }
        }
    }

    for( SQLULEN row = 0; row < nrows; row++ )
    {
        for( SQLSMALLINT col = 0; col < col_count_; col++ )
        {
            Db2ResultColBuffer& cb = cols_[static_cast<size_t>( col )];
            SQLSMALLINT c_type = cb.c_type;

            if( !cb.is_lob && IsFixedWidthBulkCopyable( cb.arrow_type ) )
            {
                continue;
            }

            /*
             *  -----------------------------------------------------------------------
             *  True LOB column handling via SQLGetData (batch_size_ == 1).
             *  -----------------------------------------------------------------------
             */
            if( cb.is_lob )
            {
                if( c_type == SQL_C_CHAR )
                {
                    std::string accum;
                    bool first = true;

                    do
                    {
                        rc = SQLGetData( hstmt_,
                                         static_cast<SQLUSMALLINT>( col + 1 ),
                                         SQL_C_CHAR,
                                         char_buf,
                                         static_cast<SQLLEN>( sizeof( char_buf ) ),
                                         &ind );

                        if( rc == SQL_NO_DATA )
                        {
                            break;
                        }
                        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                        {
                            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                                    SQL_HANDLE_STMT,
                                                    hstmt_,
                                                    DB2ADBC_MSG_LOB_READ_FAILED ) );
                        }

                        if( first && ind == SQL_NULL_DATA )
                        {
                            na_rc = ArrowArrayAppendNull( array->children[col], 1 );
                            if( na_rc != NANOARROW_OK )
                            {
                                return ( status::IO( DB2ADBC_MSG_APPEND_NULL_FAILED ) );
                            }
                            goto next_col;
                        }
                        first = false;

                        {
                            size_t chunk =
                                ( ind == SQL_NO_TOTAL ||
                                  ind > static_cast<SQLLEN>( sizeof( char_buf ) - 1 ) )
                                    ? sizeof( char_buf ) - 1
                                    : static_cast<size_t>( ind );
                            accum.append( reinterpret_cast<const char*>( char_buf ),
                                          chunk );
                        }

                    } while( rc == SQL_SUCCESS_WITH_INFO );

                    {
                        ArrowStringView sv;
                        sv.data = accum.data();
                        sv.size_bytes = static_cast<int64_t>( accum.size() );
                        na_rc = ArrowArrayAppendString( array->children[col], sv );
                        if( na_rc != NANOARROW_OK )
                        {
                            return ( status::IO( DB2ADBC_MSG_APPEND_FAILED ) );
                        }
                    }
                    goto next_col;
                }

                if( c_type == SQL_C_BINARY )
                {
                    std::vector<uint8_t> accum;
                    bool first = true;

                    do
                    {
                        rc = SQLGetData( hstmt_,
                                         static_cast<SQLUSMALLINT>( col + 1 ),
                                         SQL_C_BINARY,
                                         bin_buf,
                                         static_cast<SQLLEN>( sizeof( bin_buf ) ),
                                         &ind );

                        if( rc == SQL_NO_DATA )
                        {
                            break;
                        }
                        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                        {
                            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                                    SQL_HANDLE_STMT,
                                                    hstmt_,
                                                    DB2ADBC_MSG_LOB_READ_FAILED ) );
                        }

                        if( first && ind == SQL_NULL_DATA )
                        {
                            na_rc = ArrowArrayAppendNull( array->children[col], 1 );
                            if( na_rc != NANOARROW_OK )
                            {
                                return ( status::IO( DB2ADBC_MSG_APPEND_NULL_FAILED ) );
                            }
                            goto next_col;
                        }
                        first = false;

                        {
                            size_t chunk =
                                ( ind == SQL_NO_TOTAL ||
                                  ind > static_cast<SQLLEN>( sizeof( bin_buf ) ) )
                                    ? sizeof( bin_buf )
                                    : static_cast<size_t>( ind );
                            accum.insert( accum.end(), bin_buf, bin_buf + chunk );
                        }

                    } while( rc == SQL_SUCCESS_WITH_INFO );

                    {
                        ArrowBufferView bv;
                        bv.data.as_uint8 = accum.data();
                        bv.size_bytes = static_cast<int64_t>( accum.size() );
                        na_rc = ArrowArrayAppendBytes( array->children[col], bv );
                        if( na_rc != NANOARROW_OK )
                        {
                            return ( status::IO( DB2ADBC_MSG_APPEND_BYTES_FAILED ) );
                        }
                    }
                    goto next_col;
                }

                if( c_type == SQL_C_WCHAR )
                {
                    std::vector<SQLWCHAR> waccum;
                    bool first = true;

                    do
                    {
                        rc = SQLGetData( hstmt_,
                                         static_cast<SQLUSMALLINT>( col + 1 ),
                                         SQL_C_WCHAR,
                                         wchar_chunk,
                                         static_cast<SQLLEN>( sizeof( wchar_chunk ) ),
                                         &ind );

                        if( rc == SQL_NO_DATA )
                        {
                            break;
                        }
                        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                        {
                            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                                    SQL_HANDLE_STMT,
                                                    hstmt_,
                                                    DB2ADBC_MSG_LOB_READ_FAILED ) );
                        }

                        if( first && ind == SQL_NULL_DATA )
                        {
                            na_rc = ArrowArrayAppendNull( array->children[col], 1 );
                            if( na_rc != NANOARROW_OK )
                            {
                                return ( status::IO( DB2ADBC_MSG_APPEND_NULL_FAILED ) );
                            }
                            goto next_col;
                        }
                        first = false;

                        {
                            size_t chunk_bytes =
                                ( ind == SQL_NO_TOTAL ||
                                  ind > static_cast<SQLLEN>( sizeof( wchar_chunk ) -
                                                             sizeof( SQLWCHAR ) ) )
                                    ? sizeof( wchar_chunk ) - sizeof( SQLWCHAR )
                                    : static_cast<size_t>( ind );
                            size_t chunk_wchars = chunk_bytes / sizeof( SQLWCHAR );
                            waccum.insert(
                                waccum.end(), wchar_chunk, wchar_chunk + chunk_wchars );
                        }

                    } while( rc == SQL_SUCCESS_WITH_INFO );

                    {
                        size_t utf8_len = 0;

                        UNWRAP_STATUS( Db2Utf16LeToUtf8(
                            reinterpret_cast<const char16_t*>( waccum.data() ),
                            waccum.size(),
                            utf8_buf_,
                            utf8_len ) );

                        ArrowStringView sv;
                        sv.data = utf8_buf_.data();
                        sv.size_bytes = static_cast<int64_t>( utf8_len );

                        na_rc = ArrowArrayAppendString( array->children[col], sv );
                        if( na_rc != NANOARROW_OK )
                        {
                            return ( status::IO( DB2ADBC_MSG_APPEND_FAILED ) );
                        }
                    }
                    goto next_col;
                }
            }

            /*
             *  -----------------------------------------------------------------------
             *  Pre-bound column memory fetch (non-LOB).
             *  Read directly from cb.data and cb.indicator in memory.
             *  -----------------------------------------------------------------------
             */
            ind = cb.indicator[static_cast<size_t>( row )];
            {
                uint8_t* ptr =
                    cb.data.data() + ( static_cast<size_t>( row ) *
                                       static_cast<size_t>( cb.element_size ) );

                if( ind == SQL_NULL_DATA )
                {
                    na_rc = ArrowArrayAppendNull( array->children[col], 1 );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_NULL_FAILED ) );
                    }
                    goto next_col;
                }

                switch( c_type )
                {
                case SQL_C_SHORT:
                {
                    SQLSMALLINT val = *reinterpret_cast<SQLSMALLINT*>( ptr );
                    na_rc = ArrowArrayAppendInt( array->children[col],
                                                 static_cast<int64_t>( val ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                case SQL_C_LONG:
                {
                    SQLINTEGER val = *reinterpret_cast<SQLINTEGER*>( ptr );
                    na_rc = ArrowArrayAppendInt( array->children[col],
                                                 static_cast<int64_t>( val ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                case SQL_C_SBIGINT:
                {
                    SQLBIGINT val = *reinterpret_cast<SQLBIGINT*>( ptr );
                    na_rc = ArrowArrayAppendInt( array->children[col],
                                                 static_cast<int64_t>( val ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                case SQL_C_FLOAT:
                {
                    SQLREAL val = *reinterpret_cast<SQLREAL*>( ptr );
                    na_rc = ArrowArrayAppendDouble( array->children[col],
                                                    static_cast<double>( val ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_DOUBLE_FAILED ) );
                    }
                    break;
                }

                case SQL_C_DOUBLE:
                {
                    SQLDOUBLE val = *reinterpret_cast<SQLDOUBLE*>( ptr );
                    na_rc = ArrowArrayAppendDouble( array->children[col],
                                                    static_cast<double>( val ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_DOUBLE_FAILED ) );
                    }
                    break;
                }

                case SQL_C_BIT:
                {
                    unsigned char val = *reinterpret_cast<unsigned char*>( ptr );
                    na_rc = ArrowArrayAppendInt(
                        array->children[col], static_cast<int64_t>( val != 0 ? 1 : 0 ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_BOOL_FAILED ) );
                    }
                    break;
                }

                case SQL_C_CHAR:
                {
                    size_t len = 0;
                    if( ind == SQL_NTS || ind == SQL_NO_TOTAL )
                    {
                        len = strnlen( reinterpret_cast<const char*>( ptr ),
                                       static_cast<size_t>( cb.element_size ) );
                    }
                    else if( ind >= 0 )
                    {
                        len = (std::min)( static_cast<size_t>( ind ),
                                          static_cast<size_t>( cb.element_size - 1 ) );
                    }
                    ArrowStringView sv;
                    sv.data = reinterpret_cast<const char*>( ptr );
                    sv.size_bytes = static_cast<int64_t>( len );
                    na_rc = ArrowArrayAppendString( array->children[col], sv );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_FAILED ) );
                    }
                    break;
                }

                case SQL_C_WCHAR:
                {
                    size_t w_chars = 0;
                    if( ind == SQL_NTS || ind == SQL_NO_TOTAL )
                    {
                        const SQLWCHAR* wp = reinterpret_cast<const SQLWCHAR*>( ptr );
                        while( *wp != 0 && ( static_cast<size_t>(
                                                 reinterpret_cast<const uint8_t*>( wp ) -
                                                 ptr ) < cb.element_size ) )
                        {
                            wp++;
                        }
                        w_chars = static_cast<size_t>(
                            wp - reinterpret_cast<const SQLWCHAR*>( ptr ) );
                    }
                    else if( ind >= 0 )
                    {
                        w_chars = static_cast<size_t>( ind ) / sizeof( SQLWCHAR );
                    }

                    size_t utf8_len = 0;

                    UNWRAP_STATUS(
                        Db2Utf16LeToUtf8( reinterpret_cast<const char16_t*>( ptr ),
                                          w_chars,
                                          utf8_buf_,
                                          utf8_len ) );

                    ArrowStringView sv;
                    sv.data = utf8_buf_.data();
                    sv.size_bytes = static_cast<int64_t>( utf8_len );
                    na_rc = ArrowArrayAppendString( array->children[col], sv );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_FAILED ) );
                    }
                    break;
                }

                case SQL_C_BINARY:
                {
                    size_t len = 0;
                    if( ind == SQL_NO_TOTAL )
                    {
                        len = static_cast<size_t>( cb.element_size );
                    }
                    else if( ind >= 0 )
                    {
                        len = (std::min)( static_cast<size_t>( ind ),
                                          static_cast<size_t>( cb.element_size ) );
                    }
                    ArrowBufferView bv;
                    bv.data.as_uint8 = ptr;
                    bv.size_bytes = static_cast<int64_t>( len );
                    na_rc = ArrowArrayAppendBytes( array->children[col], bv );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_BYTES_FAILED ) );
                    }
                    break;
                }

                case SQL_C_TYPE_DATE:
                {
                    SQL_DATE_STRUCT* ds = reinterpret_cast<SQL_DATE_STRUCT*>( ptr );
                    int32_t y = static_cast<int32_t>( ds->year );
                    int32_t m = static_cast<int32_t>( ds->month );
                    int32_t d = static_cast<int32_t>( ds->day );
                    int32_t days = 0;
                    int32_t yr = y - 1;

                    days = DB2ADBC_DAYS_IN_YEAR * yr + yr / 4 - yr / 100 + yr / 400;

                    {
                        static const int s_month_days[13] = { 0,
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
                        int32_t leap =
                            ( ( y % 4 == 0 && y % 100 != 0 ) || y % 400 == 0 ) ? 1 : 0;
                        for( int32_t mi = 1; mi < m; mi++ )
                        {
                            days += s_month_days[mi];
                            if( mi == 2 )
                            {
                                days += leap;
                            }
                        }
                    }

                    days += d;
                    days -= DB2ADBC_DAYS_BEFORE_EPOCH;

                    na_rc = ArrowArrayAppendInt( array->children[col],
                                                 static_cast<int64_t>( days ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                case SQL_C_TYPE_TIME:
                {
                    SQL_TIME_STRUCT* ts = reinterpret_cast<SQL_TIME_STRUCT*>( ptr );
                    int32_t sec =
                        static_cast<int32_t>( ts->hour ) * DB2ADBC_MINS_PER_HOUR *
                            DB2ADBC_SECS_PER_MIN +
                        static_cast<int32_t>( ts->minute ) * DB2ADBC_SECS_PER_MIN +
                        static_cast<int32_t>( ts->second );

                    na_rc = ArrowArrayAppendInt( array->children[col],
                                                 static_cast<int64_t>( sec ) );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                case SQL_C_TYPE_TIMESTAMP:
                {
                    SQL_TIMESTAMP_STRUCT* ts =
                        reinterpret_cast<SQL_TIMESTAMP_STRUCT*>( ptr );
                    int32_t y = static_cast<int32_t>( ts->year );
                    int32_t m = static_cast<int32_t>( ts->month );
                    int32_t d = static_cast<int32_t>( ts->day );
                    int64_t days = 0;
                    int32_t yr = y - 1;

                    days = static_cast<int64_t>( DB2ADBC_DAYS_IN_YEAR * yr + yr / 4 -
                                                 yr / 100 + yr / 400 );

                    {
                        static const int s_month_days[13] = { 0,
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
                        int32_t leap =
                            ( ( y % 4 == 0 && y % 100 != 0 ) || y % 400 == 0 ) ? 1 : 0;
                        for( int32_t mi = 1; mi < m; mi++ )
                        {
                            days += static_cast<int64_t>( s_month_days[mi] );
                            if( mi == 2 )
                            {
                                days += static_cast<int64_t>( leap );
                            }
                        }
                    }

                    days += static_cast<int64_t>( d );
                    days -= static_cast<int64_t>( DB2ADBC_DAYS_BEFORE_EPOCH );

                    int64_t seconds =
                        days * 86400 + ts->hour * 3600 + ts->minute * 60 + ts->second;
                    const int64_t scale = cb.timestamp_ticks_per_second;
                    int64_t fraction = ts->fraction / ( 1000000000 / scale );
                    /* For negative epochs, move one second into the fraction
                     * before multiplying. This permits INT64_MIN even when
                     * the start of its containing second is out of range. */
                    if( seconds < 0 )
                    {
                        seconds++;
                        fraction -= scale;
                    }
                    const int64_t minimum = std::numeric_limits<int64_t>::min();
                    const int64_t maximum = std::numeric_limits<int64_t>::max();
                    if( seconds < minimum / scale || seconds > maximum / scale )
                    {
                        return ( Status::InvalidArgument(
                            "Db2 timestamp is outside the Arrow int64 range at ",
                            scale,
                            " ticks per second" ) );
                    }
                    int64_t ticks = seconds * scale;
                    if( ( fraction < 0 && ticks < minimum - fraction ) ||
                        ( fraction > 0 && ticks > maximum - fraction ) )
                    {
                        return ( Status::InvalidArgument(
                            "Db2 timestamp is outside the Arrow int64 range at ",
                            scale,
                            " ticks per second" ) );
                    }
                    ticks += fraction;
                    na_rc = ArrowArrayAppendInt( array->children[col], ticks );
                    if( na_rc != NANOARROW_OK )
                    {
                        return ( status::IO( DB2ADBC_MSG_APPEND_INT_FAILED ) );
                    }
                    break;
                }

                default:
                    return ( status::IO( DB2ADBC_MSG_UNSUPPORTED_C_TYPE ) );
                }
            }

        next_col:;
        } // end for( col )
    } // end for( row )

    array->length = static_cast<int64_t>( nrows );

    return ( Status::Ok() );
}

} // end namespace adbc::db2
