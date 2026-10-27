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

#include "type_mapping.h"
#include "db2_constants.h"

namespace adbc::db2
{

/**************************************************************************
 *  Map decimal digits to the smallest Arrow unit that retains every digit.
 *  Typed precision above nanoseconds is unsupported; string mappings bypass
 *  this helper and retain the CLI's original representation.
 **************************************************************************/
adbc::driver::Result<ArrowTimeUnit> TimestampUnit( SQLSMALLINT precision )
{
    if( precision < 0 || precision > 9 )
    {
        return ( adbc::driver::Status::NotImplemented(
            "Unsupported typed Db2 timestamp precision ",
            precision,
            "; expected precision 0–9" ) );
    }
    if( precision == 0 )
    {
        return ( NANOARROW_TIME_UNIT_SECOND );
    }
    if( precision <= 3 )
    {
        return ( NANOARROW_TIME_UNIT_MILLI );
    }
    if( precision <= 6 )
    {
        return ( NANOARROW_TIME_UNIT_MICRO );
    }
    return ( NANOARROW_TIME_UNIT_NANO );
}

/**************************************************************************
 *  Function Name = SqlTypeToArrowType
 *  Descriptive Name = Map Db2 SQL type code to Arrow data type
 *  Function = Translates a Db2 CLI SQL type identifier (e.g. SQL_INTEGER,
 *             SQL_VARCHAR, SQL_TYPE_TIMESTAMP) to the corresponding nanoarrow
 *             ArrowType enum value.
 *  Input = sql_type — Db2 CLI SQL type code
 *  Output = None
 *  Return Values = ArrowType enum value
 **************************************************************************/
ArrowType SqlTypeToArrowType( SQLSMALLINT sql_type )
{
    switch( sql_type )
    {

        /*
         *  Exact integer types.
         */

    case SQL_SMALLINT:
    {
        return ( NANOARROW_TYPE_INT16 );
    }
    case SQL_INTEGER:
    {
        return ( NANOARROW_TYPE_INT32 );
    }
    case SQL_BIGINT:
    {
        return ( NANOARROW_TYPE_INT64 );
    }

        /*
         *  Floating-point types.
         */

    case SQL_REAL:
    {
        return ( NANOARROW_TYPE_FLOAT );
    }
    case SQL_FLOAT:
    case SQL_DOUBLE:
    {
        return ( NANOARROW_TYPE_DOUBLE );
    }

        /*
         *  Decimal / numeric types — returned as strings to preserve precision.
         */

    case SQL_DECIMAL:
    case SQL_NUMERIC:
    case SQL_DECFLOAT:
    {
        return ( NANOARROW_TYPE_STRING );
    }

        /*
         *  Character string types.
         */

    case SQL_CHAR:
    case SQL_VARCHAR:
    case SQL_LONGVARCHAR:
    case SQL_CLOB:
    {
        return ( NANOARROW_TYPE_STRING );
    }

        /*
         *  Wide-character / graphic types — fetched as UCS-2 via SQL_C_WCHAR,
         *  transcoded to UTF-8 by simdutf in FetchBatch (M13).
         */

    case SQL_WCHAR:
    case SQL_WVARCHAR:
    case SQL_WLONGVARCHAR:
    case SQL_DBCLOB:
    case SQL_GRAPHIC:
    case SQL_VARGRAPHIC:
    case SQL_LONGVARGRAPHIC:
    {
        return ( NANOARROW_TYPE_STRING );
    }

        /*
         *  Binary / LOB / XML types.
         */

    case SQL_BINARY:
    case SQL_VARBINARY:
    case SQL_LONGVARBINARY:
    case SQL_BLOB:
    case SQL_XML:
    {
        return ( NANOARROW_TYPE_BINARY );
    }

        /*
         *  Date / time / timestamp types.
         */

    case SQL_TYPE_DATE:
    {
        return ( NANOARROW_TYPE_DATE32 );
    }
    case SQL_TYPE_TIME:
    {
        return ( NANOARROW_TYPE_TIME32 );
    }
    case SQL_TYPE_TIMESTAMP:
    {
        return ( NANOARROW_TYPE_TIMESTAMP );
    }

        /*
         *  Boolean type.
         */

    case SQL_BIT:
    case SQL_BOOLEAN:
    {
        return ( NANOARROW_TYPE_BOOL );
    }

        /*
         *  Unknown / unsupported type — fall back to string so no data is lost.
         */

    default:
    {
        return ( NANOARROW_TYPE_STRING );
    }

    } // end switch( sql_type )
}

/**************************************************************************
 *  Function Name = SqlTypeToCType
 *  Descriptive Name = Map Db2 SQL type code to Db2 CLI C data type
 *  Function = Determines the appropriate C data type (e.g. SQL_C_LONG,
 *             SQL_C_CHAR, SQL_C_TYPE_TIMESTAMP) for SQLBindCol / SQLGetData.
 *  Input = sql_type — Db2 CLI SQL type code
 *  Output = None
 *  Return Values = Db2 CLI C data type identifier
 **************************************************************************/
SQLSMALLINT SqlTypeToCType( SQLSMALLINT sql_type )
{
    switch( sql_type )
    {

        /*
         *  Integer types — fetch directly as native integer width.
         */

    case SQL_SMALLINT:
    {
        return ( SQL_C_SHORT );
    }
    case SQL_INTEGER:
    {
        return ( SQL_C_LONG );
    }
    case SQL_BIGINT:
    {
        return ( SQL_C_SBIGINT );
    }

        /*
         *  Floating-point types.
         */

    case SQL_REAL:
    {
        return ( SQL_C_FLOAT );
    }
    case SQL_FLOAT:
    case SQL_DOUBLE:
    {
        return ( SQL_C_DOUBLE );
    }

        /*
         *  Decimal / numeric — fetch as char to preserve precision.
         */

    case SQL_DECIMAL:
    case SQL_NUMERIC:
    case SQL_DECFLOAT:
    {
        return ( SQL_C_CHAR );
    }

        /*
         *  Character string types.
         */

    case SQL_CHAR:
    case SQL_VARCHAR:
    case SQL_LONGVARCHAR:
    case SQL_CLOB:
    {
        return ( SQL_C_CHAR );
    }

        /*
         *  Wide-character / graphic types — fetch as UCS-2; FetchBatch transcodes
         *  to UTF-8 via simdutf (M13).
         */

    case SQL_WCHAR:
    case SQL_WVARCHAR:
    case SQL_WLONGVARCHAR:
    case SQL_DBCLOB:
    case SQL_GRAPHIC:
    case SQL_VARGRAPHIC:
    case SQL_LONGVARGRAPHIC:
    {
        return ( SQL_C_WCHAR );
    }

        /*
         *  Binary / LOB / XML types.
         */

    case SQL_BINARY:
    case SQL_VARBINARY:
    case SQL_LONGVARBINARY:
    case SQL_BLOB:
    case SQL_XML:
    {
        return ( SQL_C_BINARY );
    }

        /*
         *  Date / time / timestamp types.
         */

    case SQL_TYPE_DATE:
    {
        return ( SQL_C_TYPE_DATE );
    }
    case SQL_TYPE_TIME:
    {
        return ( SQL_C_TYPE_TIME );
    }
    case SQL_TYPE_TIMESTAMP:
    {
        return ( SQL_C_TYPE_TIMESTAMP );
    }

        /*
         *  Boolean type.
         */

    case SQL_BIT:
    case SQL_BOOLEAN:
    {
        return ( SQL_C_BIT );
    }

        /*
         *  Unknown / unsupported type — fall back to char.
         */

    default:
    {
        return ( SQL_C_CHAR );
    }

    } // end switch( sql_type )
}

/*
 *  Helper macros — stringify DB2ADBC_INGEST_VARCHAR_SIZE and
 *  DB2ADBC_INGEST_VARBINARY_SIZE into the static DDL string literals.
 *  Two-level stringification is required so the macro value is expanded
 *  before the # operator turns it into a string.
 */
#define DB2ADBC_STR_EXPAND( x ) #x
#define DB2ADBC_STR( x ) DB2ADBC_STR_EXPAND( x )

/**************************************************************************
 *  Function Name = ArrowTypeToDdlType
 *  Descriptive Name = Map Arrow type to Db2 DDL SQL type name
 *  Function = Generates the SQL type string used in CREATE TABLE statements
 *             during bulk table ingestion based on Arrow column types.
 *  Input = arrow_type — nanoarrow ArrowType enum value
 *  Output = None
 *  Return Values = Static C-string containing Db2 SQL type definition
 **************************************************************************/
const char* ArrowTypeToDdlType( ArrowType arrow_type )
{
    switch( arrow_type )
    {

        /*
         *  Integer types.
         */

    case NANOARROW_TYPE_INT8:
    case NANOARROW_TYPE_INT16:
    case NANOARROW_TYPE_UINT8:
    {
        return ( "SMALLINT" );
    }
    case NANOARROW_TYPE_INT32:
    case NANOARROW_TYPE_UINT16:
    {
        return ( "INTEGER" );
    }
    case NANOARROW_TYPE_INT64:
    case NANOARROW_TYPE_UINT32:
    case NANOARROW_TYPE_UINT64:
    {
        return ( "BIGINT" );
    }

        /*
         *  Floating-point types.
         */

    case NANOARROW_TYPE_FLOAT:
    {
        return ( "REAL" );
    }
    case NANOARROW_TYPE_DOUBLE:
    {
        return ( "DOUBLE" );
    }

        /*
         *  String type — sized VARCHAR.
         */

    case NANOARROW_TYPE_STRING:
    case NANOARROW_TYPE_LARGE_STRING:
    {
        return ( "VARCHAR(" DB2ADBC_STR( DB2ADBC_INGEST_VARCHAR_SIZE ) ")" );
    }

        /*
         *  Binary type — sized VARBINARY.
         */

    case NANOARROW_TYPE_BINARY:
    case NANOARROW_TYPE_LARGE_BINARY:
    case NANOARROW_TYPE_FIXED_SIZE_BINARY:
    case NANOARROW_TYPE_BINARY_VIEW:
    {
        return ( "VARBINARY(" DB2ADBC_STR( DB2ADBC_INGEST_VARBINARY_SIZE ) ")" );
    }

        /*
         *  Boolean type — stored as SMALLINT (0/1) for Db2 compatibility.
         */

    case NANOARROW_TYPE_BOOL:
    {
        return ( "SMALLINT" );
    }

        /*
         *  Date / time / timestamp types.
         */

    case NANOARROW_TYPE_DATE32:
    {
        return ( "DATE" );
    }
    case NANOARROW_TYPE_TIME32:
    case NANOARROW_TYPE_TIME64:
    {
        return ( "TIME" );
    }
    case NANOARROW_TYPE_TIMESTAMP:
    {
        return ( "TIMESTAMP" );
    }

        /*
         *  Decimal fixed-point type.
         */

    case NANOARROW_TYPE_DECIMAL128:
    {
        return ( "DECIMAL(31, 8)" );
    }

        /*
         *  Unknown / unsupported type — fall back to VARCHAR so no column is lost.
         */

    default:
    {
        return ( "VARCHAR(" DB2ADBC_STR( DB2ADBC_INGEST_VARCHAR_SIZE ) ")" );
    }

    } // end switch( arrow_type )
}

#undef DB2ADBC_STR_EXPAND
#undef DB2ADBC_STR

} // end namespace adbc::db2
