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

#include "get_objects.h"

#include <cstring>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"
#include "error.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::Db2GetObjectsHelper
 *  Descriptive Name = Construct Db2GetObjectsHelper instance
 *  Function = Initializes catalog helper state with active connection handle.
 *  Input = hdbc — active Db2 connection handle
 *  Output = None
 *  Return Values = None
 **************************************************************************/
Db2GetObjectsHelper::Db2GetObjectsHelper( SQLHDBC hdbc )
    : hdbc_( hdbc ), catalog_idx_( 0 ), schema_idx_( 0 ), table_idx_( 0 ),
      column_idx_( 0 )
{
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::Load
 *  Descriptive Name = Prepare object query parameters
 *  Function = Framework hook called before querying catalogs/schemas.
 *  Input = depth — depth of catalog hierarchy requested
 *          catalog_filter — optional catalog filter
 *          schema_filter — optional schema filter
 *          table_filter — optional table filter
 *          column_filter — optional column filter
 *          table_types — list of table types
 *  Output = None
 *  Return Values = Status::Ok()
 **************************************************************************/
Status Db2GetObjectsHelper::Load( adbc::driver::GetObjectsDepth depth,
                                  std::optional<std::string_view> catalog_filter,
                                  std::optional<std::string_view> schema_filter,
                                  std::optional<std::string_view> table_filter,
                                  std::optional<std::string_view> column_filter,
                                  const std::vector<std::string_view>& table_types )
{
    (void)depth;
    (void)catalog_filter;
    (void)schema_filter;
    (void)table_filter;
    (void)column_filter;
    (void)table_types;
    return ( Status::Ok() );
}

/*
 * -------------------------------------------------------------------------
 *  Catalog level — Db2 has exactly one catalog per connection (the
 *  connected database).  SQLGetInfo(SQL_DATABASE_NAME) is more reliable
 *  than SQLTables with a "%" catalog pattern on Db2 CLI.
 * -------------------------------------------------------------------------
 */

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::LoadCatalogs
 *  Descriptive Name = Load Db2 database catalog name
 *  Function = Queries SQLGetInfo(SQL_DATABASE_NAME) to discover current
 *             database catalog and applies catalog filtering.
 *  Input = catalog_filter — optional catalog name filter
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2GetObjectsHelper::LoadCatalogs( std::optional<std::string_view> catalog_filter )
{
    SQLCHAR buf[DB2ADBC_INFO_BUF_LEN] = { 0 };
    SQLSMALLINT buf_len = 0;
    SQLRETURN rc = SQL_SUCCESS;

    catalogs_.clear();
    catalog_idx_ = 0;

    std::memset( buf, 0, sizeof( buf ) );

    rc = SQLGetInfo( hdbc_,
                     SQL_DATABASE_NAME,
                     buf,
                     static_cast<SQLSMALLINT>( sizeof( buf ) ),
                     &buf_len );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_GET_DB_NAME_FAILED ) );
    }

    std::string db_name( reinterpret_cast<char*>( buf ) );

    /*
     *  Apply the caller's catalog filter (exact match — Db2 database names
     *  are always upper-case so a simple string comparison is sufficient).
     */

    if( catalog_filter.has_value() )
    {
        std::string filter( catalog_filter.value() );
        if( db_name != filter )
        {
            return ( Status::Ok() );
        }
    }

    catalogs_.push_back( std::move( db_name ) );
    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::NextCatalog
 *  Descriptive Name = Retrieve next catalog entry
 *  Function = Yields the next catalog name in the iteration.
 *  Input = None
 *  Output = None
 *  Return Values = Optional string_view of next catalog, or nullopt
 **************************************************************************/
adbc::driver::Result<std::optional<std::string_view>> Db2GetObjectsHelper::NextCatalog()
{
    if( catalog_idx_ >= catalogs_.size() )
    {
        return ( std::optional<std::string_view>( std::nullopt ) );
    }
    return ( std::optional<std::string_view>( catalogs_[catalog_idx_++] ) );
}

/*
 * -------------------------------------------------------------------------
 *  Schema level — SQLTables with schema LIKE pattern, null table name,
 *  null table type.  Deduplicate via std::set because SQLTables returns
 *  one row per table and the same schema name repeats.
 * -------------------------------------------------------------------------
 */

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::LoadSchemas
 *  Descriptive Name = Load database schemas from Db2
 *  Function = Queries SQLTables to fetch all unique schema names matching
 *             the specified schema filter.
 *  Input = catalog — catalog name
 *          schema_filter — optional schema name filter pattern
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2GetObjectsHelper::LoadSchemas( std::string_view catalog,
                                         std::optional<std::string_view> schema_filter )
{
    SQLHSTMT hstmt = SQL_NULL_HSTMT;
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR schema_buf[DB2ADBC_CATALOG_BUF_LEN] = { 0 };
    SQLLEN schema_ind = 0;

    schemas_.clear();
    schema_idx_ = 0;

    rc = SQLAllocHandle( SQL_HANDLE_STMT, hdbc_, &hstmt );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_DBC,
                                hdbc_,
                                DB2ADBC_MSG_ALLOC_CATALOG_STMT_FAILED ) );
    }

    /*
     *  Use "%" when no filter given, otherwise use the filter as a LIKE pattern.
     */

    std::string schema_pat = schema_filter.has_value()
                                 ? std::string( schema_filter.value() )
                                 : std::string( "%" );

    std::string cat_str( catalog );
    SQLCHAR* cat_ptr = reinterpret_cast<SQLCHAR*>( cat_str.data() );
    SQLSMALLINT cat_len = static_cast<SQLSMALLINT>( cat_str.size() );
    SQLCHAR* sch_ptr = reinterpret_cast<SQLCHAR*>( schema_pat.data() );
    SQLSMALLINT sch_len = static_cast<SQLSMALLINT>( schema_pat.size() );

    rc = SQLTables( hstmt,
                    cat_ptr,
                    cat_len,
                    sch_ptr,
                    sch_len,
                    reinterpret_cast<SQLCHAR*>( const_cast<char*>( "%" ) ),
                    static_cast<SQLSMALLINT>( 1 ),
                    nullptr,
                    static_cast<SQLSMALLINT>( 0 ) );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_SQL_TABLES_FAILED ) );
    }

    /*
     *  Bind column 2 (TABLE_SCHEM) and fetch all rows into a set to deduplicate.
     */

    rc = SQLBindCol( hstmt,
                     static_cast<SQLUSMALLINT>( 2 ),
                     SQL_C_CHAR,
                     schema_buf,
                     static_cast<SQLLEN>( sizeof( schema_buf ) ),
                     &schema_ind );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt, DB2ADBC_MSG_SQL_TABLES_FAILED ) );
    }

    {
        std::set<std::string> seen;

        while( true )
        {
            rc = SQLFetch( hstmt );
            if( rc == SQL_NO_DATA )
            {
                break;
            }
            if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
            {
                SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
                return ( Db2MakeStatus( ADBC_STATUS_IO,
                                        SQL_HANDLE_STMT,
                                        hstmt,
                                        DB2ADBC_MSG_SQL_TABLES_FAILED ) );
            }

            if( schema_ind == SQL_NULL_DATA )
            {
                continue;
            }

            std::string name( reinterpret_cast<char*>( schema_buf ) );
            if( seen.find( name ) == seen.end() )
            {
                seen.insert( name );
                schemas_.push_back( std::move( name ) );
            }
        }
    }

    SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::NextSchema
 *  Descriptive Name = Retrieve next schema entry
 *  Function = Yields the next schema name in the iteration.
 *  Input = None
 *  Output = None
 *  Return Values = Optional string_view of next schema, or nullopt
 **************************************************************************/
adbc::driver::Result<std::optional<std::string_view>> Db2GetObjectsHelper::NextSchema()
{
    if( schema_idx_ >= schemas_.size() )
    {
        return ( std::optional<std::string_view>( std::nullopt ) );
    }
    return ( std::optional<std::string_view>( schemas_[schema_idx_++] ) );
}

/*
 * -------------------------------------------------------------------------
 *  Table level — SQLTables with schema, optional table LIKE filter, and
 *  optional comma-joined table-type filter.
 * -------------------------------------------------------------------------
 */

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::LoadTables
 *  Descriptive Name = Load table metadata from Db2
 *  Function = Queries SQLTables to fetch all tables in the specified schema
 *             matching the table name and table type filters.
 *  Input = catalog — catalog name
 *          schema — schema name
 *          table_filter — optional table name filter pattern
 *          table_types — list of table types to include
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2GetObjectsHelper::LoadTables( std::string_view catalog,
                                        std::string_view schema,
                                        std::optional<std::string_view> table_filter,
                                        const std::vector<std::string_view>& table_types )
{
    SQLHSTMT hstmt = SQL_NULL_HSTMT;
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR name_buf[DB2ADBC_CATALOG_BUF_LEN] = { 0 };
    SQLCHAR type_buf[DB2ADBC_TABTYPE_BUF_LEN] = { 0 };
    SQLLEN name_ind = 0;
    SQLLEN type_ind = 0;

    tables_.clear();
    table_idx_ = 0;

    rc = SQLAllocHandle( SQL_HANDLE_STMT, hdbc_, &hstmt );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_DBC,
                                hdbc_,
                                DB2ADBC_MSG_ALLOC_CATALOG_STMT_FAILED ) );
    }

    /*
     *  Build the optional table-type filter string ("TABLE,VIEW,...").
     *  Pass nullptr when no filter requested.
     */

    std::string type_filter_str;
    SQLCHAR* type_filter_ptr = nullptr;
    SQLSMALLINT type_filter_len = static_cast<SQLSMALLINT>( 0 );

    if( !table_types.empty() )
    {
        for( size_t i = 0; i < table_types.size(); i++ )
        {
            if( i > 0 )
            {
                type_filter_str += ",";
            }
            type_filter_str += std::string( table_types[i] );
        }
        type_filter_ptr = reinterpret_cast<SQLCHAR*>( type_filter_str.data() );
        type_filter_len = static_cast<SQLSMALLINT>( type_filter_str.size() );
    }

    std::string cat_str( catalog );
    std::string sch_str( schema );
    std::string tbl_pat = table_filter.has_value() ? std::string( table_filter.value() )
                                                   : std::string( "%" );

    rc = SQLTables( hstmt,
                    reinterpret_cast<SQLCHAR*>( cat_str.data() ),
                    static_cast<SQLSMALLINT>( cat_str.size() ),
                    reinterpret_cast<SQLCHAR*>( sch_str.data() ),
                    static_cast<SQLSMALLINT>( sch_str.size() ),
                    reinterpret_cast<SQLCHAR*>( tbl_pat.data() ),
                    static_cast<SQLSMALLINT>( tbl_pat.size() ),
                    type_filter_ptr,
                    type_filter_len );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_SQL_TABLES_FAILED ) );
    }

    /*
     *  Bind columns 3 (TABLE_NAME) and 4 (TABLE_TYPE) and fetch all rows.
     */

    rc = SQLBindCol( hstmt,
                     static_cast<SQLUSMALLINT>( 3 ),
                     SQL_C_CHAR,
                     name_buf,
                     static_cast<SQLLEN>( sizeof( name_buf ) ),
                     &name_ind );
    if( rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO )
    {
        rc = SQLBindCol( hstmt,
                         static_cast<SQLUSMALLINT>( 4 ),
                         SQL_C_CHAR,
                         type_buf,
                         static_cast<SQLLEN>( sizeof( type_buf ) ),
                         &type_ind );
    }
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt, DB2ADBC_MSG_SQL_TABLES_FAILED ) );
    }

    while( true )
    {
        rc = SQLFetch( hstmt );
        if( rc == SQL_NO_DATA )
        {
            break;
        }
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
            return ( Db2MakeStatus(
                ADBC_STATUS_IO, SQL_HANDLE_STMT, hstmt, DB2ADBC_MSG_SQL_TABLES_FAILED ) );
        }

        TableRow row;
        row.name = ( name_ind != SQL_NULL_DATA )
                       ? std::string( reinterpret_cast<char*>( name_buf ) )
                       : std::string();
        row.type = ( type_ind != SQL_NULL_DATA )
                       ? std::string( reinterpret_cast<char*>( type_buf ) )
                       : std::string( "TABLE" );
        tables_.push_back( std::move( row ) );
    }

    SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::NextTable
 *  Descriptive Name = Retrieve next table entry
 *  Function = Yields the next table metadata struct in the iteration.
 *  Input = None
 *  Output = None
 *  Return Values = Optional Table metadata struct, or nullopt
 **************************************************************************/
adbc::driver::Result<std::optional<adbc::driver::GetObjectsHelper::Table>>
Db2GetObjectsHelper::NextTable()
{
    if( table_idx_ >= tables_.size() )
    {
        return ( std::optional<Table>( std::nullopt ) );
    }
    const TableRow& row = tables_[table_idx_++];
    Table t;
    t.name = row.name;
    t.type = row.type;
    return ( std::optional<Table>( t ) );
}

/*
 * -------------------------------------------------------------------------
 *  Column level — SQLColumns returns one row per column.  Owned strings
 *  are stored in std::deque members (stable push_back addresses) so that
 *  the string_view fields in Column entries remain valid.
 * -------------------------------------------------------------------------
 */

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::LoadColumns
 *  Descriptive Name = Load column metadata from Db2
 *  Function = Queries SQLColumns to fetch column definitions and XDBC
 *             metadata for the specified table.
 *  Input = catalog — catalog name
 *          schema — schema name
 *          table — table name
 *          column_filter — optional column name filter pattern
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2GetObjectsHelper::LoadColumns( std::string_view catalog,
                                         std::string_view schema,
                                         std::string_view table,
                                         std::optional<std::string_view> column_filter )
{
    SQLHSTMT hstmt = SQL_NULL_HSTMT;
    SQLRETURN rc = SQL_SUCCESS;
    SQLCHAR col_name_buf[DB2ADBC_CATALOG_BUF_LEN] = { 0 };
    SQLCHAR type_name_buf[DB2ADBC_TYPENAME_BUF_LEN] = { 0 };
    SQLCHAR remarks_buf[DB2ADBC_CATALOG_BUF_LEN] = { 0 };
    SQLCHAR is_null_buf[4] = { 0 }; /* "YES" or "NO" + null */
    SQLSMALLINT data_type = 0;
    SQLINTEGER col_size = 0;
    SQLSMALLINT decimal_dig = 0;
    SQLSMALLINT nullable = 0;
    SQLINTEGER ordinal_pos = 0;
    SQLLEN col_name_ind = 0;
    SQLLEN type_name_ind = 0;
    SQLLEN remarks_ind = 0;
    SQLLEN is_null_ind = 0;
    SQLLEN data_type_ind = 0;
    SQLLEN col_size_ind = 0;
    SQLLEN dec_dig_ind = 0;
    SQLLEN nullable_ind = 0;
    SQLLEN ordinal_ind = 0;

    col_names_.clear();
    remarks_.clear();
    type_names_.clear();
    is_nullable_strs_.clear();
    columns_.clear();
    column_idx_ = 0;

    rc = SQLAllocHandle( SQL_HANDLE_STMT, hdbc_, &hstmt );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        return ( Db2MakeStatus( ADBC_STATUS_IO,
                                SQL_HANDLE_DBC,
                                hdbc_,
                                DB2ADBC_MSG_ALLOC_CATALOG_STMT_FAILED ) );
    }

    std::string cat_str( catalog );
    std::string sch_str( schema );
    std::string tbl_str( table );
    std::string col_pat = column_filter.has_value() ? std::string( column_filter.value() )
                                                    : std::string( "%" );

    rc = SQLColumns( hstmt,
                     reinterpret_cast<SQLCHAR*>( cat_str.data() ),
                     static_cast<SQLSMALLINT>( cat_str.size() ),
                     reinterpret_cast<SQLCHAR*>( sch_str.data() ),
                     static_cast<SQLSMALLINT>( sch_str.size() ),
                     reinterpret_cast<SQLCHAR*>( tbl_str.data() ),
                     static_cast<SQLSMALLINT>( tbl_str.size() ),
                     reinterpret_cast<SQLCHAR*>( col_pat.data() ),
                     static_cast<SQLSMALLINT>( col_pat.size() ) );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
        return ( Db2MakeStatus(
            ADBC_STATUS_IO, SQL_HANDLE_DBC, hdbc_, DB2ADBC_MSG_SQL_COLUMNS_FAILED ) );
    }

    /*
     *  Bind the columns we need:
     *    4  = COLUMN_NAME      (char)
     *    5  = DATA_TYPE        (smallint  — SQL type code)
     *    6  = TYPE_NAME        (char)
     *    7  = COLUMN_SIZE      (integer)
     *    9  = DECIMAL_DIGITS   (smallint)
     *   11  = NULLABLE         (smallint)
     *   12  = REMARKS          (char)
     *   17  = ORDINAL_POSITION (integer)
     *   18  = IS_NULLABLE      (char: "YES"/"NO")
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
                static_cast<SQLUSMALLINT>( 6 ),
                SQL_C_CHAR,
                type_name_buf,
                static_cast<SQLLEN>( sizeof( type_name_buf ) ),
                &type_name_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 7 ),
                SQL_C_LONG,
                &col_size,
                static_cast<SQLLEN>( sizeof( col_size ) ),
                &col_size_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 9 ),
                SQL_C_SHORT,
                &decimal_dig,
                static_cast<SQLLEN>( sizeof( decimal_dig ) ),
                &dec_dig_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 11 ),
                SQL_C_SHORT,
                &nullable,
                static_cast<SQLLEN>( sizeof( nullable ) ),
                &nullable_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 12 ),
                SQL_C_CHAR,
                remarks_buf,
                static_cast<SQLLEN>( sizeof( remarks_buf ) ),
                &remarks_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 17 ),
                SQL_C_LONG,
                &ordinal_pos,
                static_cast<SQLLEN>( sizeof( ordinal_pos ) ),
                &ordinal_ind );
    SQLBindCol( hstmt,
                static_cast<SQLUSMALLINT>( 18 ),
                SQL_C_CHAR,
                is_null_buf,
                static_cast<SQLLEN>( sizeof( is_null_buf ) ),
                &is_null_ind );

    while( true )
    {
        rc = SQLFetch( hstmt );
        if( rc == SQL_NO_DATA )
        {
            break;
        }
        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
            return ( Db2MakeStatus( ADBC_STATUS_IO,
                                    SQL_HANDLE_STMT,
                                    hstmt,
                                    DB2ADBC_MSG_SQL_COLUMNS_FAILED ) );
        }

        /*
         *  Store owned column name in deque (stable address), then build Column.
         */

        col_names_.push_back( ( col_name_ind != SQL_NULL_DATA )
                                  ? std::string( reinterpret_cast<char*>( col_name_buf ) )
                                  : std::string() );

        Column col;
        col.column_name = col_names_.back();
        col.ordinal_position = static_cast<int32_t>( ordinal_pos );

        if( remarks_ind != SQL_NULL_DATA && remarks_buf[0] != '\0' )
        {
            remarks_.push_back( std::string( reinterpret_cast<char*>( remarks_buf ) ) );
            col.remarks = remarks_.back();
        }

        /*
         *  Populate xdbc fields.
         */

        ColumnXdbc xdbc;

        xdbc.xdbc_data_type =
            ( data_type_ind != SQL_NULL_DATA )
                ? std::optional<int16_t>( static_cast<int16_t>( data_type ) )
                : std::nullopt;

        if( type_name_ind != SQL_NULL_DATA )
        {
            type_names_.push_back(
                std::string( reinterpret_cast<char*>( type_name_buf ) ) );
            xdbc.xdbc_type_name = type_names_.back();
        }

        xdbc.xdbc_column_size =
            ( col_size_ind != SQL_NULL_DATA )
                ? std::optional<int32_t>( static_cast<int32_t>( col_size ) )
                : std::nullopt;

        xdbc.xdbc_decimal_digits =
            ( dec_dig_ind != SQL_NULL_DATA )
                ? std::optional<int16_t>( static_cast<int16_t>( decimal_dig ) )
                : std::nullopt;

        xdbc.xdbc_nullable =
            ( nullable_ind != SQL_NULL_DATA )
                ? std::optional<int16_t>( static_cast<int16_t>( nullable ) )
                : std::nullopt;

        if( is_null_ind != SQL_NULL_DATA )
        {
            is_nullable_strs_.push_back(
                std::string( reinterpret_cast<char*>( is_null_buf ) ) );
            xdbc.xdbc_is_nullable = is_nullable_strs_.back();
        }

        col.xdbc = xdbc;
        columns_.push_back( col );
    }

    SQLFreeHandle( SQL_HANDLE_STMT, hstmt );
    return ( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::NextColumn
 *  Descriptive Name = Retrieve next column entry
 *  Function = Yields the next column metadata struct in the iteration.
 *  Input = None
 *  Output = None
 *  Return Values = Optional Column metadata struct, or nullopt
 **************************************************************************/
adbc::driver::Result<std::optional<adbc::driver::GetObjectsHelper::Column>>
Db2GetObjectsHelper::NextColumn()
{
    if( column_idx_ >= columns_.size() )
    {
        return ( std::optional<Column>( std::nullopt ) );
    }
    return ( std::optional<Column>( columns_[column_idx_++] ) );
}

/**************************************************************************
 *  Function Name = Db2GetObjectsHelper::NextConstraint
 *  Descriptive Name = Retrieve next table constraint entry
 *  Function = Yields table constraints (nullopt since constraints are not loaded).
 *  Input = None
 *  Output = None
 *  Return Values = std::nullopt
 **************************************************************************/
adbc::driver::Result<std::optional<adbc::driver::GetObjectsHelper::Constraint>>
Db2GetObjectsHelper::NextConstraint()
{
    return ( std::optional<Constraint>( std::nullopt ) );
}

} // end namespace adbc::db2
