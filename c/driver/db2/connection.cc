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

#include "connection.h"

#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"
#include "driver/framework/utility.h"

#include "database.h"
#include "db2_conn_control.h"
#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_info.h"
#include "db2_odbc.h"
#include "error.h"
#include "get_objects.h"
#include "nanoarrow/nanoarrow.h"
#include "type_mapping.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2Connection::Db2Connection
 *  Descriptive Name = Construct Db2Connection object
 *  Function = Initializes member variables and sets default autocommit state.
 *  Input = None
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2Connection::Db2Connection()
    : database_( nullptr ), hdbc_( SQL_NULL_HDBC ), control_( nullptr ),
      autocommit_( true ) /* Db2 CLI default: autocommit ON */
{
}

/**************************************************************************
 *  Function Name = Db2Connection::InitImpl
 *  Descriptive Name = Connect to IBM Db2 database
 *  Function = Allocates an SQL_HANDLE_DBC and connects via SQLDriverConnect.
 *  Input = parent — pointer to owning Db2Database instance
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Connection::InitImpl( void* parent )
{
    SQLRETURN rc = SQL_SUCCESS;

    database_ = reinterpret_cast<Db2Database*>( parent );
    if( database_ == nullptr )
    {
        return ( status::InvalidState( DB2ADBC_MSG_INIT_NULL_PARENT ) );
    }

    if( database_->GetHenv() == SQL_NULL_HENV )
    {
        return ( status::InvalidState( DB2ADBC_MSG_INIT_NULL_HENV ) );
    }

    /*
     *  Allocate the connection handle against the environment handle.
     */

    rc = SQLAllocHandle( SQL_HANDLE_DBC, database_->GetHenv(), &hdbc_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        hdbc_ = SQL_NULL_HDBC;
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_ENV,
                                database_->GetHenv(),
                                DB2ADBC_MSG_ALLOC_DBC_FAILED ) );
    }

    /*
     *  Connect using the URI stored in the database object.
     *  SQLDriverConnect parses the KEY=VALUE;... connection string directly.
     */

    std::string uri = database_->BuildConnStr();
    SQLCHAR* conn_str = reinterpret_cast<SQLCHAR*>( uri.data() );
    SQLSMALLINT conn_len = static_cast<SQLSMALLINT>( uri.size() );
    SQLCHAR out_buf[DB2ADBC_CONN_STR_BUF_LEN] = { 0 };
    SQLSMALLINT out_len = 0;

    rc = SQLDriverConnect( hdbc_,
                           nullptr,
                           conn_str,
                           conn_len,
                           out_buf,
                           static_cast<SQLSMALLINT>( sizeof( out_buf ) ),
                           &out_len,
                           SQL_DRIVER_NOPROMPT );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status err = Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_DRIVER_CONNECT_FAILED );
        SQLFreeHandle( SQL_HANDLE_DBC, hdbc_ );
        hdbc_ = SQL_NULL_HDBC;
        return ( err );
    }

    /*
     *  Create the shared connection control block.  Any result readers created
     *  later will receive a copy of this shared_ptr; they check control_->alive
     *  before calling SQLFreeHandle(STMT) in their destructor.
     */

    control_ = std::make_shared<Db2ConnControl>();
    {
        std::lock_guard<std::mutex> lock( control_->mu );
        control_->hdbc = hdbc_;
        control_->alive = true;
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Connection::ReleaseImpl
 *  Descriptive Name = Disconnect and free Db2 connection handle
 *  Function = Marks connection control block dead, disconnects from Db2,
 *             and frees the SQLHDBC handle.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok()
 **************************************************************************/
Status Db2Connection::ReleaseImpl()
{
    SQLHDBC dbc = SQL_NULL_HDBC;

    if( hdbc_ == SQL_NULL_HDBC )
    {
        return ( Status::Ok() );
    }

    /*
     *  Capture the handle and null the member so any re-entrant call bails early.
     */

    dbc = hdbc_;
    hdbc_ = SQL_NULL_HDBC;

    /*
     *  Mark the connection dead under the control mutex so that any result reader
     *  whose destructor runs concurrently (on another thread, or later during GC)
     *  will see alive=false and skip SQLFreeHandle(STMT).  SQLDisconnect +
     *  SQLFreeHandle(DBC) are called while holding the lock so the reader cannot
     *  slip in between the alive=false write and the handle reclaim.
     */

    if( control_ )
    {
        std::lock_guard<std::mutex> lock( control_->mu );
        control_->alive = false;
        control_->hdbc = SQL_NULL_HDBC;
        SQLDisconnect( dbc );
        SQLFreeHandle( SQL_HANDLE_DBC, dbc );
    }
    else
    {
        SQLDisconnect( dbc );
        SQLFreeHandle( SQL_HANDLE_DBC, dbc );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Connection::CancelImpl
 *  Descriptive Name = Cancel operations on connection
 *  Function = Cancels in-flight operations on the connection.
 *  Input = None
 *  Output = None
 *  Return Values = Status::NotImplemented
 **************************************************************************/
Status Db2Connection::CancelImpl()
{
    return ( status::NotImplemented( DB2ADBC_MSG_CANCEL_NOT_CONNECTED ) );
}

/**************************************************************************
 *  Function Name = Db2Connection::CommitImpl
 *  Descriptive Name = Commit active transaction
 *  Function = Commits transaction via SQLEndTran(SQL_COMMIT).
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Connection::CommitImpl()
{
    SQLRETURN rc = SQL_SUCCESS;

    if( autocommit_ )
    {
        return ( status::InvalidState(
            "[Db2] CommitImpl: cannot commit while autocommit is enabled" ) );
    }

    rc = SQLEndTran( SQL_HANDLE_DBC, hdbc_, SQL_COMMIT );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_COMMIT_FAILED ) );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Connection::RollbackImpl
 *  Descriptive Name = Rollback active transaction
 *  Function = Rolls back transaction via SQLEndTran(SQL_ROLLBACK).
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Connection::RollbackImpl()
{
    SQLRETURN rc = SQL_SUCCESS;

    if( autocommit_ )
    {
        return ( status::InvalidState(
            "[Db2] RollbackImpl: cannot rollback while autocommit is enabled" ) );
    }

    rc = SQLEndTran( SQL_HANDLE_DBC, hdbc_, SQL_ROLLBACK );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_ROLLBACK_FAILED ) );
    }

    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Connection::SetOptionImpl
 *  Descriptive Name = Set connection option
 *  Function = Handles connection options such as autocommit toggle.
 *  Input = key — option key string
 *          value — option value variant
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Connection::SetOptionImpl( std::string_view key, Option value )
{
    if( key == ADBC_CONNECTION_OPTION_AUTOCOMMIT )
    {
        bool enabled = false;
        SQLRETURN rc = SQL_SUCCESS;

        UNWRAP_RESULT( enabled, value.AsBool() );

        rc = SQLSetConnectAttr( hdbc_,
                                SQL_ATTR_AUTOCOMMIT,
                                enabled ? (SQLPOINTER)SQL_AUTOCOMMIT_ON
                                        : (SQLPOINTER)SQL_AUTOCOMMIT_OFF,
                                SQL_IS_UINTEGER );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_AUTOCOMMIT_BAD_VAL ) );
        }

        autocommit_ = enabled;
        return ( Status::Ok() );
    }

    return ( Base::SetOptionImpl( key, std::move( value ) ) );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetOption
 *  Descriptive Name = Read connection option
 *  Function = Reads catalog, schema, and autocommit from the live CLI handle.
 *  Input = key — option key string
 *  Output = None
 *  Return Values = Option value, or Status with CLI diagnostics on error
 **************************************************************************/
Result<Option> Db2Connection::GetOption( std::string_view key )
{
    if( key == ADBC_CONNECTION_OPTION_AUTOCOMMIT )
    {
        if( hdbc_ == SQL_NULL_HDBC )
        {
            return ( status::InvalidState(
                "[Db2] GetOption: connection is not initialized" ) );
        }
        SQLUINTEGER value = SQL_AUTOCOMMIT_ON;
        SQLRETURN rc = SQLGetConnectAttr(
            hdbc_, SQL_ATTR_AUTOCOMMIT, &value, sizeof( value ), nullptr );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_DBC,
                                    hdbc_,
                                    "[Db2] GetOption: read autocommit failed" ) );
        }
        return ( Option( value == SQL_AUTOCOMMIT_ON ? ADBC_OPTION_VALUE_ENABLED
                                                    : ADBC_OPTION_VALUE_DISABLED ) );
    }

    else if( key == ADBC_CONNECTION_OPTION_CURRENT_DB_SCHEMA )
    {
        if( hdbc_ == SQL_NULL_HDBC )
        {
            return ( status::InvalidState(
                "[Db2] GetOption: connection is not initialized" ) );
        }
        /* SQL_ATTR_CURRENT_SCHEMA can be empty when no explicit schema was set.
         * Query the special register to obtain the effective server value.
         * RTRIM removes the blank padding some servers add to the schema name. */
        SQLHSTMT stmt = SQL_NULL_HSTMT;
        SQLRETURN rc = SQLAllocHandle( SQL_HANDLE_STMT, hdbc_, &stmt );
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_DBC,
                                    hdbc_,
                                    "[Db2] GetOption: allocate schema query failed" ) );
        }
        SQLCHAR query[] = "VALUES RTRIM( CURRENT SCHEMA )";
        rc = SQLExecDirect( stmt, query, SQL_NTS );
        if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
        {
            rc = SQLFetch( stmt );
        }
        std::string schema_name;
        Status read_status;
        if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
        {
            do
            {
                SQLCHAR buffer[DB2ADBC_INFO_BUF_LEN] = { 0 };
                SQLLEN length = 0;
                rc = SQLGetData( stmt, 1, SQL_C_CHAR, buffer, sizeof( buffer ), &length );
                if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
                {
                    break;
                }
                if( length == SQL_NULL_DATA )
                {
                    read_status = status::IO( "[Db2] GetOption: current schema is NULL" );
                    break;
                }
                schema_name.append( reinterpret_cast<const char*>( buffer ) );
            } while( rc == SQL_SUCCESS_WITH_INFO );
        }
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            read_status = Db2MakeStatus( ADBC_STATUS_IO,
                                         SQL_HANDLE_STMT,
                                         stmt,
                                         "[Db2] GetOption: read current schema failed" );
        }
        SQLFreeHandle( SQL_HANDLE_STMT, stmt );
        UNWRAP_STATUS( read_status );
        return ( Option( std::move( schema_name ) ) );
    }

    else if( key == ADBC_CONNECTION_OPTION_CURRENT_CATALOG )
    {
        if( hdbc_ == SQL_NULL_HDBC )
        {
            return ( status::InvalidState(
                "[Db2] GetOption: connection is not initialized" ) );
        }
        std::vector<SQLCHAR> buffer( DB2ADBC_INFO_BUF_LEN );
        for( ;; )
        {
            SQLSMALLINT length = 0;
            SQLRETURN rc = SQLGetInfo( hdbc_,
                                       SQL_DATABASE_NAME,
                                       buffer.data(),
                                       static_cast<SQLSMALLINT>( buffer.size() ),
                                       &length );
            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_DBC,
                                        hdbc_,
                                        "[Db2] GetOption: read catalog failed" ) );
            }
            if( length < 0 || length == std::numeric_limits<SQLSMALLINT>::max() )
            {
                return (
                    status::IO( "[Db2] GetOption: invalid catalog length from CLI" ) );
            }
            if( static_cast<size_t>( length ) >= buffer.size() )
            {
                buffer.resize( static_cast<size_t>( length ) + 1 );
                continue;
            }
            return ( Option( std::string( reinterpret_cast<const char*>( buffer.data() ),
                                          static_cast<size_t>( length ) ) ) );
        }
    }
    else
    {
        return ( Base::GetOption( key ) );
    }
}

/**************************************************************************
 *  Function Name = Db2Connection::GetTableTypesImpl
 *  Descriptive Name = Get supported Db2 table types
 *  Function = Returns an ArrowArrayStream containing all supported Db2
 *             catalog table type strings.
 *  Input = None
 *  Output = out — ArrowArrayStream populated with table types
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Connection::GetTableTypesImpl( struct ArrowArrayStream* out )
{
    std::vector<std::string> table_types = { "ACCEL-ONLY TABLE",
                                             "ALIAS",
                                             "AUXILIARY TABLE",
                                             "GLOBAL TEMPORARY TABLE",
                                             "INOPERATIVE VIEW",
                                             "MATERIALIZED QUERY TABLE",
                                             "NICKNAME",
                                             "SYNONYM",
                                             "SYSTEM TABLE",
                                             "TABLE",
                                             "TYPED TABLE",
                                             "TYPED VIEW",
                                             "VIEW" };

    return ( adbc::driver::MakeTableTypesStream( table_types, out ) );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetInfoImpl
 *  Descriptive Name = Query driver and database metadata (ADBC GetInfo)
 *  Function = Returns requested driver/server metadata as an Arrow stream.
 *  Input = codes — vector of ADBC_INFO_* numeric codes to query
 *  Output = out — ArrowArrayStream populated with metadata
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Connection::GetInfoImpl( const std::vector<uint32_t> codes,
                                   struct ArrowArrayStream* out )
{
    using adbc::driver::InfoValue;
    using adbc::driver::MakeGetInfoStream;

    SQLCHAR buf[DB2ADBC_INFO_BUF_LEN] = { 0 };
    SQLSMALLINT buf_len = 0;
    SQLRETURN rc = SQL_SUCCESS;

    std::vector<uint32_t> all_codes;
    std::vector<InfoValue> infos;

    /*
     *  If the caller supplied no codes, expand to the full set we support.
     *  The ADBC spec requires returning all known values when codes is empty.
     */

    if( codes.empty() )
    {
        all_codes = { ADBC_INFO_VENDOR_NAME,
                      ADBC_INFO_VENDOR_VERSION,
                      ADBC_INFO_VENDOR_ARROW_VERSION,
                      ADBC_INFO_VENDOR_SQL,
                      ADBC_INFO_DRIVER_NAME,
                      ADBC_INFO_DRIVER_VERSION,
                      ADBC_INFO_DRIVER_ARROW_VERSION,
                      ADBC_INFO_DRIVER_ADBC_VERSION };
    }
    else
    {
        all_codes = codes;
    }

    /*
     *  Iterate over the requested codes and populate the result vector.
     */

    for( uint32_t code : all_codes )
    {
        switch( code )
        {

        case ADBC_INFO_VENDOR_NAME:
        {
            /*
             *  DBMS name from Db2 CLI (e.g. "DB2/LINUXX8664").
             *  Falls back to a hard-coded string if not connected.
             */
            if( hdbc_ != SQL_NULL_HDBC )
            {
                std::memset( buf, 0, sizeof( buf ) );
                buf_len = 0;
                rc = SQLGetInfo( hdbc_,
                                 SQL_DBMS_NAME,
                                 buf,
                                 static_cast<SQLSMALLINT>( sizeof( buf ) ),
                                 &buf_len );
                if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
                {
                    infos.emplace_back( code,
                                        std::string( reinterpret_cast<char*>( buf ) ) );
                    break;
                }
            }
            infos.emplace_back( code, std::string( "IBM Db2" ) );
            break;
        }

        case ADBC_INFO_VENDOR_VERSION:
        {
            /*
             *  DBMS version string from Db2 CLI (e.g. "12.01.0700").
             */
            if( hdbc_ != SQL_NULL_HDBC )
            {
                std::memset( buf, 0, sizeof( buf ) );
                buf_len = 0;
                rc = SQLGetInfo( hdbc_,
                                 SQL_DBMS_VER,
                                 buf,
                                 static_cast<SQLSMALLINT>( sizeof( buf ) ),
                                 &buf_len );
                if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
                {
                    infos.emplace_back( code,
                                        std::string( reinterpret_cast<char*>( buf ) ) );
                    break;
                }
            }
            infos.emplace_back( code, std::string( "unknown" ) );
            break;
        }

        case ADBC_INFO_VENDOR_ARROW_VERSION:
        {
            infos.emplace_back( code, std::string( DB2ADBC_ARROW_VERSION ) );
            break;
        }

        case ADBC_INFO_VENDOR_SQL:
        {
            /*
             *  Db2 supports SQL — report 1 (true).
             */
            infos.emplace_back( code, static_cast<int64_t>( 1 ) );
            break;
        }

        case ADBC_INFO_DRIVER_NAME:
        {
            infos.emplace_back( code, std::string( DB2ADBC_DRIVER_NAME ) );
            break;
        }

        case ADBC_INFO_DRIVER_VERSION:
        {
            infos.emplace_back( code, std::string( DB2ADBC_DRIVER_VERSION ) );
            break;
        }

        case ADBC_INFO_DRIVER_ARROW_VERSION:
        {
            infos.emplace_back( code, std::string( DB2ADBC_ARROW_VERSION ) );
            break;
        }

        case ADBC_INFO_DRIVER_ADBC_VERSION:
        {
            infos.emplace_back( code, static_cast<int64_t>( ADBC_VERSION_1_1_0 ) );
            break;
        }

        default:
        {
            /*
             *  Unknown code — skip silently.  The ADBC spec says unrecognised
             *  codes are omitted from the result, not treated as errors.
             */
            break;
        }

        } // end switch( code )
    }

    return ( MakeGetInfoStream( infos, out ) );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetTableSchemaImpl
 *  Descriptive Name = Retrieve Arrow schema for a Db2 table
 *  Function = Queries SQLColumns for table metadata and constructs an
 *             ArrowSchema describing table columns and data types.
 *  Input = catalog — optional database/catalog name filter
 *          db_schema — optional schema name filter
 *          table_name — table name
 *  Output = out — ArrowSchema structure initialized with table columns
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Connection::GetTableSchemaImpl( std::optional<std::string_view> catalog,
                                          std::optional<std::string_view> db_schema,
                                          std::string_view table_name,
                                          struct ArrowSchema* out )
{
    SQLHSTMT hstmt = SQL_NULL_HSTMT;
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR col_name_buf[DB2ADBC_CATALOG_BUF_LEN] = { 0 };
    SQLSMALLINT data_type = 0;
    SQLSMALLINT nullable = 0;
    SQLLEN col_name_ind = 0;
    SQLLEN data_type_ind = 0;
    SQLLEN nullable_ind = 0;
    SQLSMALLINT decimal_digits = 0;
    SQLLEN decimal_digits_ind = 0;
    int col_count = 0;
    ArrowError na_error;
    int na_rc = 0;

    /*
     *  Build std::string copies of the nullable filter arguments.
     *  SQLColumns accepts null pointers for catalog/schema to mean "any".
     */

    std::string cat_str =
        catalog.has_value() ? std::string( catalog.value() ) : std::string();
    std::string sch_str =
        db_schema.has_value() ? std::string( db_schema.value() ) : std::string();
    std::string tbl_str( table_name );

    SQLCHAR* cat_ptr =
        catalog.has_value() ? reinterpret_cast<SQLCHAR*>( cat_str.data() ) : nullptr;
    SQLSMALLINT cat_len = catalog.has_value() ? static_cast<SQLSMALLINT>( cat_str.size() )
                                              : static_cast<SQLSMALLINT>( 0 );

    SQLCHAR* sch_ptr =
        db_schema.has_value() ? reinterpret_cast<SQLCHAR*>( sch_str.data() ) : nullptr;
    SQLSMALLINT sch_len = db_schema.has_value()
                              ? static_cast<SQLSMALLINT>( sch_str.size() )
                              : static_cast<SQLSMALLINT>( 0 );

    /*
     *  Allocate a statement handle for the SQLColumns call.
     */

    rc = SQLAllocHandle( SQL_HANDLE_STMT, hdbc_, &hstmt );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_DBC,
                                hdbc_,
                                DB2ADBC_MSG_GET_TABLE_SCHEMA_STMT_FAILED ) );
    }

    /*
     *  Call SQLColumns for all columns (column pattern "%") of the named table.
     */

    rc = SQLColumns( hstmt,
                     cat_ptr,
                     cat_len,
                     sch_ptr,
                     sch_len,
                     reinterpret_cast<SQLCHAR*>( tbl_str.data() ),
                     static_cast<SQLSMALLINT>( tbl_str.size() ),
                     reinterpret_cast<SQLCHAR*>( const_cast<char*>( "%" ) ),
                     static_cast<SQLSMALLINT>( 1 ) );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status err = Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt,
                                    DB2ADBC_MSG_GET_TABLE_SCHEMA_COLS_FAILED );
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( err );
    }

    /*
     *  Bind COLUMN_NAME, DATA_TYPE, DECIMAL_DIGITS, and NULLABLE.
     */

    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 4 ),
                SQL_C_CHAR,
                col_name_buf,
                static_cast<SQLLEN>( sizeof( col_name_buf ) ),
                &col_name_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 5 ),
                SQL_C_SHORT,
                &data_type,
                static_cast<SQLLEN>( sizeof( data_type ) ),
                &data_type_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 11 ),
                SQL_C_SHORT,
                &nullable,
                static_cast<SQLLEN>( sizeof( nullable ) ),
                &nullable_ind );

    rc = SQLBindCol( hstmt,
                     9,
                     SQL_C_SHORT,
                     &decimal_digits,
                     static_cast<SQLLEN>( sizeof( decimal_digits ) ),
                     &decimal_digits_ind );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status err = Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt,
                                    "Could not bind SQLColumns.DECIMAL_DIGITS" );
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( err );
    }

    /*
     *  First pass: count the columns so we can allocate the schema children.
     *  Store (name, data_type, decimal_digits, nullable) tuples in a vector for the
     * second pass.
     */

    struct ColMeta
    {
        std::string name;
        SQLSMALLINT data_type;
        SQLSMALLINT decimal_digits;
        SQLSMALLINT nullable;
    };

    std::vector<ColMeta> col_meta;

    while( true )
    {
        rc = SQLFetch( hstmt );
        if( rc == SQL_NO_DATA )
        {
            break;
        }
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            Status err = Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt,
                                        DB2ADBC_MSG_GET_TABLE_SCHEMA_COLS_FAILED );
            SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
            return ( err );
        }

        ColMeta cm;
        cm.name = ( col_name_ind != SQL_NULL_DATA )
                      ? std::string( reinterpret_cast<char*>( col_name_buf ) )
                      : std::string();
        cm.data_type = ( data_type_ind != SQL_NULL_DATA ) ? data_type : SQL_UNKNOWN_TYPE;
        cm.decimal_digits = decimal_digits_ind == SQL_NULL_DATA ? -1 : decimal_digits;
        cm.nullable = ( nullable_ind != SQL_NULL_DATA )
                          ? nullable
                          : static_cast<SQLSMALLINT>( SQL_NULLABLE_UNKNOWN );
        col_meta.push_back( std::move( cm ) );
    }

    SQLFreeHandle( SQL_HANDLE_STMT, hstmt );

    /*
     *  If no rows were returned the table does not exist (or is not visible).
     */

    col_count = static_cast<int>( col_meta.size() );
    if( col_count == 0 )
    {
        return ( status::NotFound( DB2ADBC_MSG_GET_TABLE_SCHEMA_NOT_FOUND ) );
    }

    /*
     *  Initialise the top-level STRUCT schema and allocate one child per column.
     *  ArrowSchemaSetTypeStruct allocates and ArrowSchemaInit-s every child slot,
     *  ensuring format/name/metadata are zeroed before use.
     */

    ArrowSchemaInit( out );
    na_rc = ArrowSchemaSetTypeStruct( out, static_cast<int64_t>( col_count ) );
    if( na_rc != NANOARROW_OK )
    {
        return ( status::IO( DB2ADBC_MSG_GET_TABLE_SCHEMA_ALLOC_FAILED ) );
    }

    /*
     *  Second pass: set the Arrow type and name for each child schema.
     *  Reuses SqlTypeToArrowType / ArrowSchemaSetTypeDateTime from result_reader.
     */

    for( int i = 0; i < col_count; i++ )
    {
        const ColMeta& cm = col_meta[static_cast<size_t>( i )];
        ArrowType arrow_type = SqlTypeToArrowType( cm.data_type );

        /*
         *  TIMESTAMP and TIME32 have no format template in nanoarrow — use
         *  ArrowSchemaSetTypeDateTime directly (child already ArrowSchemaInit-ed
         *  by ArrowSchemaSetTypeStruct).  All other types use ArrowSchemaSetType.
         */
        if( arrow_type == NANOARROW_TYPE_TIMESTAMP )
        {
            auto unit = TimestampUnit( cm.decimal_digits );
            if( !unit.has_value() )
            {
                out->release( out );
                return ( std::move( unit ).status() );
            }
            na_rc = ArrowSchemaSetTypeDateTime(
                out->children[i], NANOARROW_TYPE_TIMESTAMP, unit.value(), nullptr );
            if( na_rc != NANOARROW_OK )
            {
                return ( status::IO( DB2ADBC_MSG_SCHEMA_DATETIME_FAILED ) );
            }
        }
        else if( arrow_type == NANOARROW_TYPE_TIME32 )
        {
            na_rc = ArrowSchemaSetTypeDateTime( out->children[i],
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
            na_rc = ArrowSchemaSetType( out->children[i], arrow_type );
            if( na_rc != NANOARROW_OK )
            {
                return ( status::IO( DB2ADBC_MSG_GET_TABLE_SCHEMA_ALLOC_FAILED ) );
            }
        }

        na_rc = ArrowSchemaSetName( out->children[i], cm.name.c_str() );
        if( na_rc != NANOARROW_OK )
        {
            return ( status::IO( DB2ADBC_MSG_GET_TABLE_SCHEMA_ALLOC_FAILED ) );
        }

        if( cm.nullable == SQL_NULLABLE || cm.nullable == SQL_NULLABLE_UNKNOWN )
        {
            out->children[i]->flags |= ARROW_FLAG_NULLABLE;
        }
    }

    (void)na_error;
    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetObjectsImpl
 *  Descriptive Name = Retrieve hierarchical database catalog metadata
 *  Function = Queries Db2 catalogs, schemas, tables, and columns up to
 *             specified depth, formatting them into an ADBC Arrow stream.
 *  Input = c_depth — ADBC_OBJECT_DEPTH_* enumeration
 *          catalog_filter — optional catalog filter
 *          schema_filter — optional schema filter
 *          table_filter — optional table filter
 *          column_filter — optional column filter
 *          table_types — list of table types to include
 *  Output = out — ArrowArrayStream with hierarchical catalog objects
 *  Return Values = Status::Ok() on success, or error status
 **************************************************************************/
Status Db2Connection::GetObjectsImpl( int c_depth,
                                      std::optional<std::string_view> catalog_filter,
                                      std::optional<std::string_view> schema_filter,
                                      std::optional<std::string_view> table_filter,
                                      std::optional<std::string_view> column_filter,
                                      const std::vector<std::string_view>& table_types,
                                      struct ArrowArrayStream* out )
{
    adbc::driver::GetObjectsDepth depth;
    Db2GetObjectsHelper helper( hdbc_ );

    switch( c_depth )
    {
    case ADBC_OBJECT_DEPTH_CATALOGS:
    {
        depth = adbc::driver::GetObjectsDepth::kCatalogs;
        break;
    }
    case ADBC_OBJECT_DEPTH_DB_SCHEMAS:
    {
        depth = adbc::driver::GetObjectsDepth::kSchemas;
        break;
    }
    case ADBC_OBJECT_DEPTH_TABLES:
    {
        depth = adbc::driver::GetObjectsDepth::kTables;
        break;
    }
    case ADBC_OBJECT_DEPTH_COLUMNS:
    default:
    {
        depth = adbc::driver::GetObjectsDepth::kColumns;
        break;
    }
    } // end switch( c_depth )

    return ( adbc::driver::BuildGetObjects( &helper,
                                            depth,
                                            catalog_filter,
                                            schema_filter,
                                            table_filter,
                                            column_filter,
                                            table_types,
                                            out ) );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetHdbc
 *  Descriptive Name = Get connection handle
 *  Function = Returns the active SQLHDBC handle.
 *  Input = None
 *  Output = None
 *  Return Values = SQLHDBC handle
 **************************************************************************/
SQLHDBC Db2Connection::GetHdbc() const
{
    return ( hdbc_ );
}

/**************************************************************************
 *  Function Name = Db2Connection::GetControl
 *  Descriptive Name = Get connection lifecycle control block
 *  Function = Returns the shared_ptr to the connection control block.
 *  Input = None
 *  Output = None
 *  Return Values = std::shared_ptr<Db2ConnControl>
 **************************************************************************/
std::shared_ptr<Db2ConnControl> Db2Connection::GetControl() const
{
    return ( control_ );
}

} // end namespace adbc::db2
