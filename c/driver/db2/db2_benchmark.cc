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

#include <algorithm>
#include <cstring>
#include <string>

#include <benchmark/benchmark.h>
#include <nanoarrow/nanoarrow.hpp>

#include "validation/adbc_validation_util.h"
#include <arrow-adbc/adbc.h>

/*
 *  Number of "zero" rows and "one" rows ingested by BM_Db2Execute.
 *  Total row count = DB2BM_EXEC_ZEROS + DB2BM_EXEC_ONES.
 */
#define DB2BM_EXEC_ZEROS 1000
#define DB2BM_EXEC_ONES 1000

/*
 *  Number of rows ingested / read back by the decimal benchmarks.
 */
#define DB2BM_DECIMAL_ROWS 1000

/*
 *  Number of DECIMAL columns in BM_Db2DecimalWrite / BM_Db2DecimalRead.
 */
#define DB2BM_DECIMAL_COLS 5

/*
 *  DECIMAL precision and scale used for all decimal benchmark columns.
 *  DECIMAL(31,8) is the widest fixed-point type supported by Db2.
 */
#define DB2BM_DECIMAL_PRECISION 31
#define DB2BM_DECIMAL_SCALE 8
#define DB2BM_DECIMAL_BITWIDTH 128

/*
 *  Output connection string buffer length for SQLDriverConnect.
 */
#define DB2BM_CONN_OUT_BUF_LEN 1024

/*
 *  Name of the table created and dropped by each benchmark.
 */
static const char DB2BM_TABLE_NAME[] = "adbc_db2_bench";

/*
 *  DROP TABLE statement used for cleanup.
 */
static const char DB2BM_DROP_TABLE[] = "DROP TABLE IF EXISTS \"adbc_db2_bench\"";

/*
 *  Macro: skip the benchmark with an error message if EXPR is non-zero.
 *  Used to propagate ADBC status codes inside benchmark functions.
 */
#define DB2BM_RETURN_NOT_OK( EXPR )                                                      \
    do                                                                                   \
    {                                                                                    \
        const int _rc = ( EXPR );                                                        \
        if( _rc )                                                                        \
        {                                                                                \
            state.SkipWithError( error.message );                                        \
            error.release( &error );                                                     \
            return;                                                                      \
        }                                                                                \
    } while( 0 )

namespace
{

/*
 *  DropBenchmarkTable
 *
 *  Drops DB2BM_TABLE_NAME if it exists.  Errors are silently ignored —
 *  the table may not exist on the first run.
 */
static void DropBenchmarkTable( struct AdbcStatement* stmt )
{
    struct AdbcError error = {};

    if( AdbcStatementSetSqlQuery( stmt, DB2BM_DROP_TABLE, &error ) == ADBC_STATUS_OK )
    {
        AdbcStatementExecuteQuery( stmt, nullptr, nullptr, &error );
    }

    if( error.release )
    {
        error.release( &error );
    }
}

/*
 *  ClearError
 *
 *  Releases and zeroes an AdbcError.
 */
static void ClearError( struct AdbcError* error )
{
    if( error->release )
    {
        error->release( error );
    }
    std::memset( error, 0, sizeof( *error ) );
}

/*
 *  RelinquishArrowOwnership
 *
 *  Nulls out the release pointer of an ArrowArray and ArrowSchema after
 *  AdbcStatementBind has taken ownership, to prevent a double-release when
 *  the RAII handles go out of scope.
 */
static void RelinquishArrowOwnership( struct ArrowArray* array,
                                      struct ArrowSchema* schema )
{
    if( array != nullptr )
    {
        array->release = nullptr;
    }
    if( schema != nullptr )
    {
        schema->release = nullptr;
    }
}

} /* anonymous namespace */

/*
 *  BM_Db2Execute
 *
 *  Benchmarks bulk ingest of 2000 rows (DB2BM_EXEC_ZEROS zeros followed by
 *  DB2BM_EXEC_ONES ones) across six mixed numeric columns:
 *    bools   SMALLINT  (Arrow BOOL)
 *    int16s  SMALLINT  (Arrow INT16)
 *    int32s  INTEGER   (Arrow INT32)
 *    int64s  BIGINT    (Arrow INT64)
 *    floats  REAL      (Arrow FLOAT)
 *    doubles DOUBLE    (Arrow DOUBLE)
 *
 *  The table is created before the benchmark loop and dropped after.
 *  AdbcStatementBind consumes the array on each iteration; because this
 *  benchmark runs for a single iteration the array is built once and
 *  ownership is relinquished after the bind call.
 */
static void BM_Db2Execute( benchmark::State& state )
{
    const char* uri = std::getenv( "ADBC_DB2_TEST_URI" );
    adbc_validation::Handle<struct AdbcDatabase> database;
    adbc_validation::Handle<struct AdbcConnection> connection;
    adbc_validation::Handle<struct AdbcStatement> stmt;
    adbc_validation::Handle<struct AdbcStatement> insert_stmt;
    adbc_validation::Handle<struct ArrowSchema> schema;
    adbc_validation::Handle<struct ArrowArray> array;
    struct AdbcError error = {};
    struct ArrowError na_error = {};
    size_t i = 0;

    if( !uri || std::strncmp( uri, "", 1 ) == 0 )
    {
        state.SkipWithError( "ADBC_DB2_TEST_URI not set" );
        return;
    }

    DB2BM_RETURN_NOT_OK( AdbcDatabaseNew( &database.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseSetOption( &database.value, "uri", uri, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseInit( &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcConnectionNew( &connection.value, &error ) );
    DB2BM_RETURN_NOT_OK(
        AdbcConnectionInit( &connection.value, &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcStatementNew( &connection.value, &stmt.value, &error ) );

    DropBenchmarkTable( &stmt.value );

    DB2BM_RETURN_NOT_OK(
        adbc_validation::MakeSchema( &schema.value,
                                     {
                                         { "bools", NANOARROW_TYPE_BOOL },
                                         { "int16s", NANOARROW_TYPE_INT16 },
                                         { "int32s", NANOARROW_TYPE_INT32 },
                                         { "int64s", NANOARROW_TYPE_INT64 },
                                         { "floats", NANOARROW_TYPE_FLOAT },
                                         { "doubles", NANOARROW_TYPE_DOUBLE },
                                     } ) );

    /*
     *  Note: we use ADBC_INGEST_OPTION_MODE_CREATE so the driver issues both
     *  CREATE TABLE and INSERT in one ingest call.  This avoids a case-folding
     *  mismatch: the driver quotes the table name in the INSERT ("adbc_db2_bench")
     *  which would not match a table pre-created with an unquoted name
     *  (stored as ADBC_DB2_BENCH in Db2's system catalog).
     */

    if( ArrowArrayInitFromSchema( &array.value, &schema.value, &na_error ) !=
        NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayInitFromSchema failed" );
        return;
    }
    if( ArrowArrayStartAppending( &array.value ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayStartAppending failed" );
        return;
    }

    for( i = 0; i < DB2BM_EXEC_ZEROS; i++ )
    {
        ArrowBufferAppendInt8( ArrowArrayBuffer( array.value.children[0], 1 ), 0 );
        ArrowBufferAppendInt16( ArrowArrayBuffer( array.value.children[1], 1 ), 0 );
        ArrowBufferAppendInt32( ArrowArrayBuffer( array.value.children[2], 1 ), 0 );
        ArrowBufferAppendInt64( ArrowArrayBuffer( array.value.children[3], 1 ), 0 );
        ArrowBufferAppendFloat( ArrowArrayBuffer( array.value.children[4], 1 ), 0.0f );
        ArrowBufferAppendDouble( ArrowArrayBuffer( array.value.children[5], 1 ), 0.0 );
    }
    for( i = 0; i < DB2BM_EXEC_ONES; i++ )
    {
        ArrowBufferAppendInt8( ArrowArrayBuffer( array.value.children[0], 1 ), 1 );
        ArrowBufferAppendInt16( ArrowArrayBuffer( array.value.children[1], 1 ), 1 );
        ArrowBufferAppendInt32( ArrowArrayBuffer( array.value.children[2], 1 ), 1 );
        ArrowBufferAppendInt64( ArrowArrayBuffer( array.value.children[3], 1 ), 1 );
        ArrowBufferAppendFloat( ArrowArrayBuffer( array.value.children[4], 1 ), 1.0f );
        ArrowBufferAppendDouble( ArrowArrayBuffer( array.value.children[5], 1 ), 1.0 );
    }

    for( int64_t c = 0; c < array.value.n_children; c++ )
    {
        array.value.children[c]->length =
            static_cast<int64_t>( DB2BM_EXEC_ZEROS + DB2BM_EXEC_ONES );
    }
    array.value.length = static_cast<int64_t>( DB2BM_EXEC_ZEROS + DB2BM_EXEC_ONES );

    if( ArrowArrayFinishBuildingDefault( &array.value, &na_error ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayFinishBuildingDefault failed" );
        return;
    }

    DB2BM_RETURN_NOT_OK(
        AdbcStatementNew( &connection.value, &insert_stmt.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption(
        &insert_stmt.value, ADBC_INGEST_OPTION_TARGET_TABLE, DB2BM_TABLE_NAME, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption( &insert_stmt.value,
                                                 ADBC_INGEST_OPTION_MODE,
                                                 ADBC_INGEST_OPTION_MODE_CREATE,
                                                 &error ) );

    for( auto _ : state )
    {
        DB2BM_RETURN_NOT_OK( AdbcStatementBind(
            &insert_stmt.value, &array.value, &schema.value, &error ) );
        DB2BM_RETURN_NOT_OK(
            AdbcStatementExecuteQuery( &insert_stmt.value, nullptr, nullptr, &error ) );
        RelinquishArrowOwnership( &array.value, &schema.value );
    }

    DropBenchmarkTable( &stmt.value );
    ClearError( &error );
}

/*
 *  BM_Db2DecimalWrite
 *
 *  Benchmarks bulk ingest of DB2BM_DECIMAL_ROWS rows across
 *  DB2BM_DECIMAL_COLS DECIMAL(31,8) columns.  Runs for one iteration
 *  because AdbcStatementBind transfers array ownership.
 */
static void BM_Db2DecimalWrite( benchmark::State& state )
{
    const char* uri = std::getenv( "ADBC_DB2_TEST_URI" );
    adbc_validation::Handle<struct AdbcDatabase> database;
    adbc_validation::Handle<struct AdbcConnection> connection;
    adbc_validation::Handle<struct AdbcStatement> stmt;
    adbc_validation::Handle<struct AdbcStatement> insert_stmt;
    adbc_validation::Handle<struct ArrowSchema> schema;
    adbc_validation::Handle<struct ArrowArray> array;
    struct AdbcError error = {};
    struct ArrowError na_error = {};
    struct ArrowDecimal dec;
    int64_t i = 0;
    int64_t j = 0;

    if( !uri || std::strncmp( uri, "", 1 ) == 0 )
    {
        state.SkipWithError( "ADBC_DB2_TEST_URI not set" );
        return;
    }

    DB2BM_RETURN_NOT_OK( AdbcDatabaseNew( &database.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseSetOption( &database.value, "uri", uri, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseInit( &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcConnectionNew( &connection.value, &error ) );
    DB2BM_RETURN_NOT_OK(
        AdbcConnectionInit( &connection.value, &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcStatementNew( &connection.value, &stmt.value, &error ) );

    DropBenchmarkTable( &stmt.value );

    ArrowSchemaInit( &schema.value );
    ArrowSchemaSetTypeStruct( &schema.value, DB2BM_DECIMAL_COLS );
    for( int64_t c = 0; c < DB2BM_DECIMAL_COLS; c++ )
    {
        std::string col_name = "col" + std::to_string( c );
        ArrowSchemaSetTypeDecimal( schema.value.children[c],
                                   NANOARROW_TYPE_DECIMAL128,
                                   DB2BM_DECIMAL_PRECISION,
                                   DB2BM_DECIMAL_SCALE );
        ArrowSchemaSetName( schema.value.children[c], col_name.c_str() );
    }

    if( ArrowArrayInitFromSchema( &array.value, &schema.value, &na_error ) !=
        NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayInitFromSchema failed" );
        return;
    }
    if( ArrowArrayStartAppending( &array.value ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayStartAppending failed" );
        return;
    }

    ArrowDecimalInit(
        &dec, DB2BM_DECIMAL_BITWIDTH, DB2BM_DECIMAL_PRECISION, DB2BM_DECIMAL_SCALE );

    for( i = 0; i < DB2BM_DECIMAL_ROWS; i++ )
    {
        for( j = 0; j < DB2BM_DECIMAL_COLS; j++ )
        {
            ArrowDecimalSetInt( &dec, static_cast<int64_t>( i + j ) );
            if( ArrowArrayAppendDecimal( array.value.children[j], &dec ) != NANOARROW_OK )
            {
                state.SkipWithError( "ArrowArrayAppendDecimal failed" );
                return;
            }
        }
    }

    array.value.length = static_cast<int64_t>( DB2BM_DECIMAL_ROWS );

    if( ArrowArrayFinishBuildingDefault( &array.value, &na_error ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayFinishBuildingDefault failed" );
        return;
    }

    DB2BM_RETURN_NOT_OK(
        AdbcStatementNew( &connection.value, &insert_stmt.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption(
        &insert_stmt.value, ADBC_INGEST_OPTION_TARGET_TABLE, DB2BM_TABLE_NAME, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption( &insert_stmt.value,
                                                 ADBC_INGEST_OPTION_MODE,
                                                 ADBC_INGEST_OPTION_MODE_CREATE,
                                                 &error ) );

    for( auto _ : state )
    {
        DB2BM_RETURN_NOT_OK( AdbcStatementBind(
            &insert_stmt.value, &array.value, &schema.value, &error ) );
        DB2BM_RETURN_NOT_OK(
            AdbcStatementExecuteQuery( &insert_stmt.value, nullptr, nullptr, &error ) );
        RelinquishArrowOwnership( &array.value, &schema.value );
    }

    DropBenchmarkTable( &stmt.value );
    ClearError( &error );
}

/*
 *  BM_Db2DecimalRead
 *
 *  Benchmarks SELECT * from a pre-populated decimal table of
 *  DB2BM_DECIMAL_ROWS rows and DB2BM_DECIMAL_COLS DECIMAL(31,8) columns.
 *  The table is ingested once before the benchmark loop, and the query
 *  stream is read and drained on each iteration.
 */
static void BM_Db2DecimalRead( benchmark::State& state )
{
    const char* uri = std::getenv( "ADBC_DB2_TEST_URI" );
    adbc_validation::Handle<struct AdbcDatabase> database;
    adbc_validation::Handle<struct AdbcConnection> connection;
    adbc_validation::Handle<struct AdbcStatement> stmt;
    adbc_validation::Handle<struct AdbcStatement> insert_stmt;
    adbc_validation::Handle<struct ArrowSchema> schema;
    adbc_validation::Handle<struct ArrowArray> array;
    struct AdbcError error = {};
    struct ArrowError na_error = {};
    struct ArrowDecimal dec;
    int64_t i = 0;
    int64_t j = 0;

    if( !uri || std::strncmp( uri, "", 1 ) == 0 )
    {
        state.SkipWithError( "ADBC_DB2_TEST_URI not set" );
        return;
    }

    DB2BM_RETURN_NOT_OK( AdbcDatabaseNew( &database.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseSetOption( &database.value, "uri", uri, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcDatabaseInit( &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcConnectionNew( &connection.value, &error ) );
    DB2BM_RETURN_NOT_OK(
        AdbcConnectionInit( &connection.value, &database.value, &error ) );

    DB2BM_RETURN_NOT_OK( AdbcStatementNew( &connection.value, &stmt.value, &error ) );

    DropBenchmarkTable( &stmt.value );

    ArrowSchemaInit( &schema.value );
    ArrowSchemaSetTypeStruct( &schema.value, DB2BM_DECIMAL_COLS );
    for( int64_t c = 0; c < DB2BM_DECIMAL_COLS; c++ )
    {
        std::string col_name = "col" + std::to_string( c );
        ArrowSchemaSetTypeDecimal( schema.value.children[c],
                                   NANOARROW_TYPE_DECIMAL128,
                                   DB2BM_DECIMAL_PRECISION,
                                   DB2BM_DECIMAL_SCALE );
        ArrowSchemaSetName( schema.value.children[c], col_name.c_str() );
    }

    if( ArrowArrayInitFromSchema( &array.value, &schema.value, &na_error ) !=
        NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayInitFromSchema failed" );
        return;
    }
    if( ArrowArrayStartAppending( &array.value ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayStartAppending failed" );
        return;
    }

    ArrowDecimalInit(
        &dec, DB2BM_DECIMAL_BITWIDTH, DB2BM_DECIMAL_PRECISION, DB2BM_DECIMAL_SCALE );

    for( i = 0; i < DB2BM_DECIMAL_ROWS; i++ )
    {
        for( j = 0; j < DB2BM_DECIMAL_COLS; j++ )
        {
            ArrowDecimalSetInt( &dec, static_cast<int64_t>( i + j ) );
            if( ArrowArrayAppendDecimal( array.value.children[j], &dec ) != NANOARROW_OK )
            {
                state.SkipWithError( "ArrowArrayAppendDecimal failed" );
                return;
            }
        }
    }

    array.value.length = static_cast<int64_t>( DB2BM_DECIMAL_ROWS );

    if( ArrowArrayFinishBuildingDefault( &array.value, &na_error ) != NANOARROW_OK )
    {
        state.SkipWithError( "ArrowArrayFinishBuildingDefault failed" );
        return;
    }

    DB2BM_RETURN_NOT_OK(
        AdbcStatementNew( &connection.value, &insert_stmt.value, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption(
        &insert_stmt.value, ADBC_INGEST_OPTION_TARGET_TABLE, DB2BM_TABLE_NAME, &error ) );
    DB2BM_RETURN_NOT_OK( AdbcStatementSetOption( &insert_stmt.value,
                                                 ADBC_INGEST_OPTION_MODE,
                                                 ADBC_INGEST_OPTION_MODE_CREATE,
                                                 &error ) );

    DB2BM_RETURN_NOT_OK(
        AdbcStatementBind( &insert_stmt.value, &array.value, &schema.value, &error ) );
    DB2BM_RETURN_NOT_OK(
        AdbcStatementExecuteQuery( &insert_stmt.value, nullptr, nullptr, &error ) );
    RelinquishArrowOwnership( &array.value, &schema.value );

    for( auto _ : state )
    {
        adbc_validation::Handle<struct AdbcStatement> query_stmt;
        adbc_validation::Handle<struct ArrowArrayStream> stream;
        struct ArrowArray batch = {};
        int64_t rows_read = 0;

        DB2BM_RETURN_NOT_OK(
            AdbcStatementNew( &connection.value, &query_stmt.value, &error ) );
        DB2BM_RETURN_NOT_OK( AdbcStatementSetSqlQuery(
            &query_stmt.value, "SELECT * FROM \"adbc_db2_bench\"", &error ) );
        DB2BM_RETURN_NOT_OK( AdbcStatementExecuteQuery(
            &query_stmt.value, &stream.value, nullptr, &error ) );

        while( true )
        {
            if( stream.value.get_next( &stream.value, &batch ) != 0 )
            {
                state.SkipWithError( "stream get_next failed" );
                break;
            }
            if( batch.release == nullptr )
            {
                break;
            }
            rows_read += batch.length;
            batch.release( &batch );
        }
        benchmark::DoNotOptimize( rows_read );
    }

    DropBenchmarkTable( &stmt.value );
    ClearError( &error );
}

/*
 *  BM_Db2Execute and BM_Db2DecimalWrite run for a single iteration because
 *  AdbcStatementBind transfers ownership of the ArrowArray; the array cannot
 *  be reused across iterations without rebuilding it.
 *  BM_Db2DecimalRead can run for the default number of iterations because
 *  it only reads and does not consume the array.
 */
BENCHMARK( BM_Db2Execute )->Iterations( 1 );
BENCHMARK( BM_Db2DecimalWrite )->Iterations( 1 );
BENCHMARK( BM_Db2DecimalRead );
BENCHMARK_MAIN();
