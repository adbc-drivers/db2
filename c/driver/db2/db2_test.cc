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

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <arrow-adbc/adbc.h>
#include <gtest/gtest.h>

#include "driver/framework/utility.h"
#include "nanoarrow/nanoarrow.h"

using adbc::driver::MakeArrayStream;

/*
 *  ---------------------------------------------------------------------------
 *  Test helpers
 *  ---------------------------------------------------------------------------
 */

/*
 *  AdbcError RAII wrapper — zeroes on construction, releases on destruction.
 */
struct ScopedError
{
    AdbcError err;

    ScopedError()
    {
        std::memset( &err, 0, sizeof( err ) );
        err.vendor_code = ADBC_ERROR_VENDOR_CODE_PRIVATE_DATA;
    }

    ~ScopedError()
    {
        if( err.release )
        {
            err.release( &err );
        }
    }

    const char* message() const
    {
        return ( err.message ? err.message : "(no message)" );
    }
};

/*
 *  ArrowArrayStream RAII wrapper.
 */
struct ScopedStream
{
    ArrowArrayStream stream;

    ScopedStream()
    {
        std::memset( &stream, 0, sizeof( stream ) );
    }

    ~ScopedStream()
    {
        if( stream.release )
        {
            stream.release( &stream );
        }
    }
};

/*
 *  ArrowSchema RAII wrapper.
 */
struct ScopedSchema
{
    ArrowSchema schema;

    ScopedSchema()
    {
        std::memset( &schema, 0, sizeof( schema ) );
    }

    ~ScopedSchema()
    {
        if( schema.release )
        {
            schema.release( &schema );
        }
    }
};

/*
 *  ArrowArray RAII wrapper.
 */
struct ScopedArray
{
    ArrowArray array;

    ScopedArray()
    {
        std::memset( &array, 0, sizeof( array ) );
    }

    ~ScopedArray()
    {
        if( array.release )
        {
            array.release( &array );
        }
    }
};

/*
 *  Read the ADBC_DB2_TEST_URI env var.  Returns empty string if not set.
 */
static std::string GetTestUri()
{
    const char* uri = std::getenv( "ADBC_DB2_TEST_URI" );
    if( uri == nullptr )
    {
        return ( "" );
    }
    return ( std::string( uri ) );
}

/*
 *  Skip a test if ADBC_DB2_TEST_URI is not set.
 */
#define SKIP_IF_NO_URI()                                                                 \
    do                                                                                   \
    {                                                                                    \
        if( GetTestUri().empty() )                                                       \
        {                                                                                \
            GTEST_SKIP() << "ADBC_DB2_TEST_URI not set — skipping";                      \
        }                                                                                \
    } while( 0 )

/*
 *  ---------------------------------------------------------------------------
 *  Db2LiveFixture — base fixture that opens a database + connection for each
 *  test and closes them on teardown.
 *  ---------------------------------------------------------------------------
 */
class Db2LiveFixture : public ::testing::Test
{
  protected:
    AdbcDatabase db_;
    AdbcConnection conn_;
    bool db_open_;
    bool conn_open_;

    Db2LiveFixture() : db_open_( false ), conn_open_( false )
    {
        std::memset( &db_, 0, sizeof( db_ ) );
        std::memset( &conn_, 0, sizeof( conn_ ) );
    }

    void SetUp() override
    {
        ScopedError err;
        AdbcStatusCode rc = ADBC_STATUS_OK;

        SKIP_IF_NO_URI();

        rc = AdbcDatabaseNew( &db_, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

        rc = AdbcDatabaseSetOption( &db_, "uri", GetTestUri().c_str(), &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

        rc = AdbcDatabaseInit( &db_, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
        db_open_ = true;

        rc = AdbcConnectionNew( &conn_, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

        rc = AdbcConnectionInit( &conn_, &db_, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
        conn_open_ = true;

        EnsureSalesSourceTable();
    }

    void TearDown() override
    {
        ScopedError err;

        if( conn_open_ )
        {
            AdbcConnectionRelease( &conn_, &err.err );
            conn_open_ = false;
        }
        if( db_open_ )
        {
            AdbcDatabaseRelease( &db_, &err.err );
            db_open_ = false;
        }
    }

    /*
     *  Execute a DML statement (no result set) and return the row count.
     *  Returns -2 on error; sets gtest failure.
     */
    int64_t ExecUpdate( const char* sql )
    {
        AdbcStatement stmt;
        ScopedError err;
        AdbcStatusCode rc = ADBC_STATUS_OK;
        int64_t rows = -2;

        std::memset( &stmt, 0, sizeof( stmt ) );

        rc = AdbcStatementNew( &conn_, &stmt, &err.err );
        if( rc != ADBC_STATUS_OK )
        {
            ADD_FAILURE() << "AdbcStatementNew: " << err.message();
            return ( -2 );
        }

        rc = AdbcStatementSetSqlQuery( &stmt, sql, &err.err );
        if( rc != ADBC_STATUS_OK )
        {
            ADD_FAILURE() << "SetSqlQuery: " << err.message();
            AdbcStatementRelease( &stmt, nullptr );
            return ( -2 );
        }

        rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
        if( rc != ADBC_STATUS_OK )
        {
            ADD_FAILURE() << "ExecuteQuery(DML): " << err.message();
            AdbcStatementRelease( &stmt, nullptr );
            return ( -2 );
        }

        AdbcStatementRelease( &stmt, nullptr );
        return ( rows );
    }

    /*
     *  Execute a DML statement, silently ignoring any error.
     *  Used for best-effort cleanup (e.g. DROP TABLE that may not exist).
     */
    void ExecUpdateIgnore( const char* sql )
    {
        AdbcStatement stmt;
        ScopedError err;
        AdbcStatusCode rc = ADBC_STATUS_OK;
        int64_t rows = 0;

        std::memset( &stmt, 0, sizeof( stmt ) );

        rc = AdbcStatementNew( &conn_, &stmt, &err.err );
        if( rc != ADBC_STATUS_OK )
        {
            return;
        }

        rc = AdbcStatementSetSqlQuery( &stmt, sql, &err.err );
        if( rc != ADBC_STATUS_OK )
        {
            AdbcStatementRelease( &stmt, nullptr );
            return;
        }

        AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
        AdbcStatementRelease( &stmt, nullptr );
    }

    /*
     *  Ensure the test fixture table ARROW_ADBC.SALES_SOURCE (21 rows) exists.
     */
    void EnsureSalesSourceTable()
    {
        AdbcStatement stmt;
        ScopedStream stream;
        ScopedError err;
        int64_t rows = 0;
        std::memset( &stmt, 0, sizeof( stmt ) );

        if( AdbcStatementNew( &conn_, &stmt, &err.err ) == ADBC_STATUS_OK )
        {
            if( AdbcStatementSetSqlQuery(
                    &stmt,
                    "SELECT ID FROM ARROW_ADBC.SALES_SOURCE FETCH FIRST 1 ROWS ONLY",
                    &err.err ) == ADBC_STATUS_OK )
            {
                if( AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err ) ==
                    ADBC_STATUS_OK )
                {
                    AdbcStatementRelease( &stmt, nullptr );
                    return;
                }
            }
            AdbcStatementRelease( &stmt, nullptr );
        }

        ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.SALES_SOURCE" );
        ExecUpdate( "CREATE TABLE ARROW_ADBC.SALES_SOURCE ("
                    "  ID INTEGER NOT NULL,"
                    "  CUSTOMER_NAME VARCHAR(100),"
                    "  AMOUNT DOUBLE,"
                    "  UPDATED_AT TIMESTAMP"
                    ")" );

        for( int i = 1; i <= 21; i++ )
        {
            char sql[256];
            std::snprintf( sql,
                           sizeof( sql ),
                           "INSERT INTO ARROW_ADBC.SALES_SOURCE VALUES (%d, "
                           "'Customer_%d', %f, CURRENT TIMESTAMP)",
                           i,
                           i,
                           static_cast<double>( i * 10.5 ) );
            ExecUpdate( sql );
        }
    }
};

/*
 *  ===========================================================================
 *  Db2ConnectionTest — connect / disconnect / transaction control
 *  ===========================================================================
 */

TEST( Db2ConnectionTest, ConnectAndDisconnect )
{
    SKIP_IF_NO_URI();

    AdbcDatabase db;
    AdbcConnection conn;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    std::memset( &db, 0, sizeof( db ) );
    std::memset( &conn, 0, sizeof( conn ) );

    rc = AdbcDatabaseNew( &db, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcDatabaseSetOption( &db, "uri", GetTestUri().c_str(), &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcDatabaseInit( &db, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcConnectionNew( &conn, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcConnectionInit( &conn, &db, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcConnectionRelease( &conn, &err.err );
    EXPECT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcDatabaseRelease( &db, &err.err );
    EXPECT_EQ( rc, ADBC_STATUS_OK ) << err.message();
}

TEST_F( Db2LiveFixture, CommitSucceeds )
{
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    rc = AdbcConnectionSetOption(
        &conn_, ADBC_CONNECTION_OPTION_AUTOCOMMIT, ADBC_OPTION_VALUE_DISABLED, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcConnectionCommit( &conn_, &err.err );
    EXPECT_EQ( rc, ADBC_STATUS_OK ) << err.message();
}

TEST_F( Db2LiveFixture, RollbackSucceeds )
{
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    rc = AdbcConnectionSetOption(
        &conn_, ADBC_CONNECTION_OPTION_AUTOCOMMIT, ADBC_OPTION_VALUE_DISABLED, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcConnectionRollback( &conn_, &err.err );
    EXPECT_EQ( rc, ADBC_STATUS_OK ) << err.message();
}

/*
 *  ===========================================================================
 *  Db2GetInfoTest — AdbcConnectionGetInfo
 *  ===========================================================================
 */

TEST_F( Db2LiveFixture, GetInfoAllCodes )
{
    ScopedStream stream;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    /*
     *  Request all 8 known info codes explicitly.
     *  The ADBC spec allows nullptr/0 to mean "all", but the framework builds a
     *  std::vector from the pointer range — passing nullptr is undefined behaviour.
     *  Explicit codes are always safe and test the same code path.
     */

    static const uint32_t k_codes[] = { ADBC_INFO_VENDOR_NAME,
                                        ADBC_INFO_VENDOR_VERSION,
                                        ADBC_INFO_VENDOR_ARROW_VERSION,
                                        ADBC_INFO_VENDOR_SQL,
                                        ADBC_INFO_DRIVER_NAME,
                                        ADBC_INFO_DRIVER_VERSION,
                                        ADBC_INFO_DRIVER_ARROW_VERSION,
                                        ADBC_INFO_DRIVER_ADBC_VERSION };
    static const size_t k_n_codes = sizeof( k_codes ) / sizeof( k_codes[0] );

    rc = AdbcConnectionGetInfo( &conn_, k_codes, k_n_codes, &stream.stream, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
    ASSERT_NE( stream.stream.release, nullptr );

    /*
     *  Drain the stream and count entries — expect exactly 8 info values.
     */

    ScopedSchema schema;
    int na_rc = 0;
    int info_count = 0;

    na_rc = stream.stream.get_schema( &stream.stream, &schema.schema );
    ASSERT_EQ( na_rc, 0 );

    while( true )
    {
        ScopedArray batch;
        na_rc = stream.stream.get_next( &stream.stream, &batch.array );
        ASSERT_EQ( na_rc, 0 );
        if( batch.array.release == nullptr )
        {
            break;
        }
        info_count += static_cast<int>( batch.array.length );
    }

    EXPECT_EQ( info_count, 8 );
}

/*
 *  ===========================================================================
 *  Db2StatementTest — SELECT, INSERT, UPDATE, DELETE
 *  ===========================================================================
 */

TEST_F( Db2LiveFixture, SelectSalesSource )
{
    AdbcStatement stmt;
    ScopedStream stream;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetSqlQuery(
        &stmt, "SELECT * FROM ARROW_ADBC.SALES_SOURCE", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
    ASSERT_NE( stream.stream.release, nullptr );

    /*
     *  Read schema — must have 4 columns.
     */

    ScopedSchema schema;
    int na_rc = 0;

    na_rc = stream.stream.get_schema( &stream.stream, &schema.schema );
    ASSERT_EQ( na_rc, 0 );
    EXPECT_EQ( schema.schema.n_children, 4 );

    /*
     *  Drain all batches and count rows.
     */

    int64_t total_rows = 0;
    while( true )
    {
        ScopedArray batch;
        na_rc = stream.stream.get_next( &stream.stream, &batch.array );
        ASSERT_EQ( na_rc, 0 );
        if( batch.array.release == nullptr )
        {
            break;
        }
        total_rows += batch.array.length;
    }

    EXPECT_EQ( total_rows, 21 );

    AdbcStatementRelease( &stmt, nullptr );
}

TEST_F( Db2LiveFixture, ReuseStatementForDifferentQuery )
{
    AdbcStatement stmt;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;
    const char* queries[2] = { "SELECT 1 FROM SYSIBM.SYSDUMMY1",
                               "SELECT 2 FROM SYSIBM.SYSDUMMY1" };

    std::memset( &stmt, 0, sizeof( stmt ) );

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    /*
     *  Run two different queries on the same statement.  The first execute
     *  hands the statement handle to its result stream, so the second Prepare
     *  must allocate a fresh handle instead of using a null one.
     */

    for( int i = 0; i < 2; i++ )
    {
        ScopedStream stream;
        ScopedSchema schema;
        int na_rc = 0;
        int64_t total_rows = 0;

        rc = AdbcStatementSetSqlQuery( &stmt, queries[i], &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

        rc = AdbcStatementPrepare( &stmt, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << "query " << i << ": " << err.message();

        rc = AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err );
        ASSERT_EQ( rc, ADBC_STATUS_OK ) << "query " << i << ": " << err.message();
        ASSERT_NE( stream.stream.release, nullptr );

        na_rc = stream.stream.get_schema( &stream.stream, &schema.schema );
        ASSERT_EQ( na_rc, 0 );
        EXPECT_EQ( schema.schema.n_children, 1 );

        while( true )
        {
            ScopedArray batch;
            na_rc = stream.stream.get_next( &stream.stream, &batch.array );
            ASSERT_EQ( na_rc, 0 );
            if( batch.array.release == nullptr )
            {
                break;
            }
            total_rows += batch.array.length;
        }

        EXPECT_EQ( total_rows, 1 );
    }

    AdbcStatementRelease( &stmt, nullptr );
}

TEST_F( Db2LiveFixture, InsertUpdateDeleteRowCount )
{
    ScopedError err;
    int64_t rows = 0;

    /*
     *  Create a temporary test table.
     */

    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_TEST_TMP "
                "( ID INTEGER, NAME VARCHAR(64) )" );

    /*
     *  INSERT one row — expect 1 affected.
     */

    rows = ExecUpdate( "INSERT INTO ARROW_ADBC.ADBC_TEST_TMP VALUES ( 1, 'test' )" );
    EXPECT_EQ( rows, 1 );

    /*
     *  UPDATE the row — expect 1 affected.
     */

    rows =
        ExecUpdate( "UPDATE ARROW_ADBC.ADBC_TEST_TMP SET NAME = 'updated' WHERE ID = 1" );
    EXPECT_EQ( rows, 1 );

    /*
     *  DELETE the row — expect 1 affected.
     */

    rows = ExecUpdate( "DELETE FROM ARROW_ADBC.ADBC_TEST_TMP WHERE ID = 1" );
    EXPECT_EQ( rows, 1 );

    /*
     *  Drop the table — cleanup.
     */

    ExecUpdate( "DROP TABLE ARROW_ADBC.ADBC_TEST_TMP" );
}

/*
 *  ===========================================================================
 *  Db2BindParamTest — parameterised INSERT with ? markers
 *  ===========================================================================
 */

TEST_F( Db2LiveFixture, BindParamInsertString )
{
    ScopedError err;
    AdbcStatement stmt;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    /*
     *  Create a fresh test table.
     */

    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_BIND_TMP "
                "( ID INTEGER, NAME VARCHAR(64) )" );

    /*
     *  Build a 2-row Arrow array to bind as parameters.
     *  Schema: struct< p1: int32, p2: string >
     */

    ArrowSchema param_schema;
    ArrowArray param_array;
    ArrowError na_err;
    int na_rc = 0;

    std::memset( &param_schema, 0, sizeof( param_schema ) );
    std::memset( &param_array, 0, sizeof( param_array ) );

    ArrowSchemaInit( &param_schema );
    na_rc = ArrowSchemaSetTypeStruct( &param_schema, 2 );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowSchemaSetType( param_schema.children[0], NANOARROW_TYPE_INT32 );
    ASSERT_EQ( na_rc, 0 );
    ArrowSchemaSetName( param_schema.children[0], "p1" );
    na_rc = ArrowSchemaSetType( param_schema.children[1], NANOARROW_TYPE_STRING );
    ASSERT_EQ( na_rc, 0 );
    ArrowSchemaSetName( param_schema.children[1], "p2" );

    na_rc = ArrowArrayInitFromSchema( &param_array, &param_schema, &na_err );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayStartAppending( &param_array );
    ASSERT_EQ( na_rc, 0 );

    na_rc = ArrowArrayAppendInt( param_array.children[0], 10 );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayAppendString( param_array.children[1], ArrowCharView( "Alice" ) );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayFinishElement( &param_array );
    ASSERT_EQ( na_rc, 0 );

    na_rc = ArrowArrayAppendInt( param_array.children[0], 20 );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayAppendString( param_array.children[1], ArrowCharView( "Bob" ) );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayFinishElement( &param_array );
    ASSERT_EQ( na_rc, 0 );

    na_rc = ArrowArrayFinishBuildingDefault( &param_array, &na_err );
    ASSERT_EQ( na_rc, 0 );

    /*
     *  Bind and execute the parameterised INSERT.
     */

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetSqlQuery(
        &stmt, "INSERT INTO ARROW_ADBC.ADBC_BIND_TMP VALUES ( ?, ? )", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementBind( &stmt, &param_array, &param_schema, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    /*
     *  2 rows bound → 2 INSERT executions → 2 affected rows total.
     */

    EXPECT_EQ( rows, 2 );

    AdbcStatementRelease( &stmt, nullptr );

    /*
     *  Verify the rows are actually in the table.
     */

    AdbcStatement sel_stmt;
    ScopedStream sel_stream;
    int64_t sel_rows = 0;

    std::memset( &sel_stmt, 0, sizeof( sel_stmt ) );

    rc = AdbcStatementNew( &conn_, &sel_stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK );
    rc = AdbcStatementSetSqlQuery(
        &sel_stmt, "SELECT COUNT(*) FROM ARROW_ADBC.ADBC_BIND_TMP", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK );
    rc = AdbcStatementExecuteQuery( &sel_stmt, &sel_stream.stream, &sel_rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    ScopedSchema sel_schema;
    sel_stream.stream.get_schema( &sel_stream.stream, &sel_schema.schema );
    ScopedArray sel_batch;
    sel_stream.stream.get_next( &sel_stream.stream, &sel_batch.array );
    ASSERT_NE( sel_batch.array.release, nullptr );

    ArrowArrayView view;
    ArrowArrayViewInitFromSchema( &view, &sel_schema.schema, nullptr );
    ArrowArrayViewSetArray( &view, &sel_batch.array, nullptr );
    int64_t count = ArrowArrayViewGetIntUnsafe( view.children[0], 0 );
    ArrowArrayViewReset( &view );
    EXPECT_EQ( count, 2 );

    AdbcStatementRelease( &sel_stmt, nullptr );

    /*
     *  Cleanup.
     */

    ExecUpdate( "DROP TABLE ARROW_ADBC.ADBC_BIND_TMP" );
}

/*
 *  ===========================================================================
 *  Db2QueryParamTest — parameterised SELECT through ExecuteQuery
 *  ===========================================================================
 */

/*
 *  Builds a struct< p1: int32, p2: string > parameter array holding n_rows rows.
 */
static void MakeIntStringParams( ArrowSchema* schema,
                                 ArrowArray* array,
                                 int n_rows,
                                 int first_id,
                                 const char* text )
{
    ArrowError na_err;

    std::memset( schema, 0, sizeof( *schema ) );
    std::memset( array, 0, sizeof( *array ) );

    ArrowSchemaInit( schema );
    ASSERT_EQ( ArrowSchemaSetTypeStruct( schema, 2 ), 0 );
    ASSERT_EQ( ArrowSchemaSetType( schema->children[0], NANOARROW_TYPE_INT32 ), 0 );
    ArrowSchemaSetName( schema->children[0], "p1" );
    ASSERT_EQ( ArrowSchemaSetType( schema->children[1], NANOARROW_TYPE_STRING ), 0 );
    ArrowSchemaSetName( schema->children[1], "p2" );

    ASSERT_EQ( ArrowArrayInitFromSchema( array, schema, &na_err ), 0 );
    ASSERT_EQ( ArrowArrayStartAppending( array ), 0 );
    for( int i = 0; i < n_rows; i++ )
    {
        ASSERT_EQ( ArrowArrayAppendInt( array->children[0], first_id + i ), 0 );
        ASSERT_EQ( ArrowArrayAppendString( array->children[1], ArrowCharView( text ) ),
                   0 );
        ASSERT_EQ( ArrowArrayFinishElement( array ), 0 );
    }
    ASSERT_EQ( ArrowArrayFinishBuildingDefault( array, &na_err ), 0 );
}

/*
 *  Runs "SELECT ?, ? FROM SYSIBM.SYSDUMMY1"-style queries with one bound row and
 *  checks the single returned row.  prepare_first selects the PreparedState path.
 */
static void RunParamSelect( AdbcConnection* conn, bool prepare_first )
{
    AdbcStatement stmt;
    ScopedError err;
    ScopedStream stream;
    ScopedSchema schema;
    ArrowSchema param_schema;
    ArrowArray param_array;
    int64_t rows = 0;
    int64_t total_rows = 0;
    int na_rc = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    MakeIntStringParams( &param_schema, &param_array, 1, 42, "hello" );

    ASSERT_EQ( AdbcStatementNew( conn, &stmt, &err.err ), ADBC_STATUS_OK )
        << err.message();
    ASSERT_EQ( AdbcStatementSetSqlQuery(
                   &stmt,
                   "SELECT CAST( ? AS INTEGER ) AS A, CAST( ? AS VARCHAR(20) ) AS B "
                   "FROM SYSIBM.SYSDUMMY1",
                   &err.err ),
               ADBC_STATUS_OK )
        << err.message();
    if( prepare_first )
    {
        ASSERT_EQ( AdbcStatementPrepare( &stmt, &err.err ), ADBC_STATUS_OK )
            << err.message();
    }
    ASSERT_EQ( AdbcStatementBind( &stmt, &param_array, &param_schema, &err.err ),
               ADBC_STATUS_OK )
        << err.message();
    ASSERT_EQ( AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err ),
               ADBC_STATUS_OK )
        << err.message();

    ASSERT_EQ( stream.stream.get_schema( &stream.stream, &schema.schema ), 0 );
    EXPECT_EQ( schema.schema.n_children, 2 );

    while( true )
    {
        ScopedArray batch;
        ArrowArrayView view;
        ArrowStringView sv;

        na_rc = stream.stream.get_next( &stream.stream, &batch.array );
        ASSERT_EQ( na_rc, 0 );
        if( batch.array.release == nullptr )
        {
            break;
        }
        ArrowArrayViewInitFromSchema( &view, &schema.schema, nullptr );
        ArrowArrayViewSetArray( &view, &batch.array, nullptr );
        EXPECT_EQ( ArrowArrayViewGetIntUnsafe( view.children[0], 0 ), 42 );
        sv = ArrowArrayViewGetStringUnsafe( view.children[1], 0 );
        EXPECT_EQ( std::string( sv.data, static_cast<size_t>( sv.size_bytes ) ),
                   "hello" );
        ArrowArrayViewReset( &view );
        total_rows += batch.array.length;
    }
    EXPECT_EQ( total_rows, 1 );

    AdbcStatementRelease( &stmt, nullptr );
}

TEST_F( Db2LiveFixture, QueryWithBoundParameters )
{
    RunParamSelect( &conn_, false );
}

TEST_F( Db2LiveFixture, PreparedQueryWithBoundParameters )
{
    RunParamSelect( &conn_, true );
}

/*
 *  Binds n_rows rows (ids first_id, first_id + 1, ...) to a query and runs it.
 *  Returns the ADBC status; on success *ids holds column 0 of every batch.
 *  get_next_rc receives the first non-zero get_next result, or 0.
 *  max_batches limits how many batches are read (0 = read to the end).
 */
static AdbcStatusCode RunMultiRowQuery( AdbcConnection* conn,
                                        const char* sql,
                                        bool prepare_first,
                                        int n_rows,
                                        int first_id,
                                        int max_batches,
                                        std::vector<int64_t>* ids,
                                        int* get_next_rc )
{
    AdbcStatement stmt;
    ScopedError err;
    ScopedStream stream;
    ScopedSchema schema;
    ArrowSchema param_schema;
    ArrowArray param_array;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;
    int batches = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );
    *get_next_rc = 0;

    MakeIntStringParams( &param_schema, &param_array, n_rows, first_id, "x" );

    rc = AdbcStatementNew( conn, &stmt, &err.err );
    if( rc != ADBC_STATUS_OK )
    {
        return ( rc );
    }
    rc = AdbcStatementSetSqlQuery( &stmt, sql, &err.err );
    if( rc == ADBC_STATUS_OK && prepare_first )
    {
        rc = AdbcStatementPrepare( &stmt, &err.err );
    }
    if( rc == ADBC_STATUS_OK )
    {
        rc = AdbcStatementBind( &stmt, &param_array, &param_schema, &err.err );
    }
    if( rc == ADBC_STATUS_OK )
    {
        rc = AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err );
    }
    if( rc == ADBC_STATUS_OK )
    {
        stream.stream.get_schema( &stream.stream, &schema.schema );
        while( max_batches == 0 || batches < max_batches )
        {
            ScopedArray batch;
            ArrowArrayView view;
            int na_rc = stream.stream.get_next( &stream.stream, &batch.array );

            if( na_rc != 0 )
            {
                *get_next_rc = na_rc;
                break;
            }
            if( batch.array.release == nullptr )
            {
                break;
            }
            ArrowArrayViewInitFromSchema( &view, &schema.schema, nullptr );
            ArrowArrayViewSetArray( &view, &batch.array, nullptr );
            for( int64_t i = 0; i < batch.array.length; i++ )
            {
                ids->push_back( ArrowArrayViewGetIntUnsafe( view.children[0], i ) );
            }
            ArrowArrayViewReset( &view );
            batches++;
        }
    }

    /*  Release the stream before the statement, as a caller may do either. */
    if( stream.stream.release != nullptr )
    {
        stream.stream.release( &stream.stream );
    }
    AdbcStatementRelease( &stmt, nullptr );

    return ( rc );
}

static const char kMultiRowSql[] =
    "SELECT CAST( ? AS INTEGER ) AS A, CAST( ? AS VARCHAR(20) ) AS B "
    "FROM SYSIBM.SYSDUMMY1";

/*
 *  Several bound rows on an ad-hoc query return one stream holding the result
 *  of every execution, in bind order.
 */
TEST_F( Db2LiveFixture, QueryWithMultipleParameterRowsConcatenates )
{
    std::vector<int64_t> ids;
    int get_next_rc = 0;

    ASSERT_EQ(
        RunMultiRowQuery( &conn_, kMultiRowSql, false, 3, 10, 0, &ids, &get_next_rc ),
        ADBC_STATUS_OK );
    EXPECT_EQ( get_next_rc, 0 );
    EXPECT_EQ( ids, ( std::vector<int64_t>{ 10, 11, 12 } ) );
}

/*
 *  Same for a prepared statement, which re-runs with SQLExecute.
 */
TEST_F( Db2LiveFixture, PreparedQueryWithMultipleParameterRowsConcatenates )
{
    std::vector<int64_t> ids;
    int get_next_rc = 0;

    ASSERT_EQ(
        RunMultiRowQuery( &conn_, kMultiRowSql, true, 4, 1, 0, &ids, &get_next_rc ),
        ADBC_STATUS_OK );
    EXPECT_EQ( get_next_rc, 0 );
    EXPECT_EQ( ids, ( std::vector<int64_t>{ 1, 2, 3, 4 } ) );
}

/*
 *  An execution that fails after the first row surfaces from get_next as an
 *  error and must not crash or leak the statement handle.
 */
TEST_F( Db2LiveFixture, QueryWithFailingLaterParameterRow )
{
    std::vector<int64_t> ids;
    int get_next_rc = 0;

    /*  ids 1,2,3 -> 10 / ( id - 2 ): fine, then division by zero, then fine. */
    ASSERT_EQ( RunMultiRowQuery( &conn_,
                                 "SELECT 10 / ( CAST( ? AS INTEGER ) - 2 ) AS A, "
                                 "CAST( ? AS VARCHAR(20) ) AS B "
                                 "FROM SYSIBM.SYSDUMMY1",
                                 true,
                                 3,
                                 1,
                                 0,
                                 &ids,
                                 &get_next_rc ),
               ADBC_STATUS_OK );
    EXPECT_NE( get_next_rc, 0 );
    EXPECT_EQ( ids, ( std::vector<int64_t>{ -10 } ) );
}

/*
 *  Releasing the stream before it is drained must free the statement handle
 *  and leave the connection usable.
 */
TEST_F( Db2LiveFixture, ReleaseMultiRowQueryStreamEarly )
{
    std::vector<int64_t> ids;
    int get_next_rc = 0;
    std::vector<int64_t> again;

    ASSERT_EQ(
        RunMultiRowQuery( &conn_, kMultiRowSql, false, 3, 1, 1, &ids, &get_next_rc ),
        ADBC_STATUS_OK );
    EXPECT_EQ( ids.size(), 1u );

    ASSERT_EQ(
        RunMultiRowQuery( &conn_, kMultiRowSql, false, 1, 7, 0, &again, &get_next_rc ),
        ADBC_STATUS_OK );
    EXPECT_EQ( again, ( std::vector<int64_t>{ 7 } ) );
}

/*
 *  Regression: after a bound DML execute (update path, no result stream), the
 *  bind stream must be released so a later plain query on the same statement
 *  does not fail with "bound parameters contain no rows".
 */
TEST_F( Db2LiveFixture, PlainQueryAfterBoundDmlSucceeds )
{
    AdbcStatement stmt;
    ScopedError err;
    ArrowSchema param_schema;
    ArrowArray param_array;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_BIND_STALE_TMP "
                "( ID INTEGER, NAME VARCHAR(64) )" );

    MakeIntStringParams( &param_schema, &param_array, 2, 1, "x" );

    ASSERT_EQ( AdbcStatementNew( &conn_, &stmt, &err.err ), ADBC_STATUS_OK )
        << err.message();
    ASSERT_EQ( AdbcStatementSetSqlQuery(
                   &stmt,
                   "INSERT INTO ARROW_ADBC.ADBC_BIND_STALE_TMP VALUES ( ?, ? )",
                   &err.err ),
               ADBC_STATUS_OK )
        << err.message();
    ASSERT_EQ( AdbcStatementBind( &stmt, &param_array, &param_schema, &err.err ),
               ADBC_STATUS_OK )
        << err.message();
    ASSERT_EQ( AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err ),
               ADBC_STATUS_OK )
        << err.message();
    EXPECT_EQ( rows, 2 );

    ASSERT_EQ(
        AdbcStatementSetSqlQuery(
            &stmt, "SELECT COUNT(*) FROM ARROW_ADBC.ADBC_BIND_STALE_TMP", &err.err ),
        ADBC_STATUS_OK )
        << err.message();
    {
        ScopedStream stream;

        EXPECT_EQ( AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err ),
                   ADBC_STATUS_OK )
            << err.message();
    }

    AdbcStatementRelease( &stmt, nullptr );
    ExecUpdate( "DROP TABLE ARROW_ADBC.ADBC_BIND_STALE_TMP" );
}

/*
 *  ===========================================================================
 *  Db2GetObjectsTest — AdbcConnectionGetObjects
 *  ===========================================================================
 */

TEST_F( Db2LiveFixture, GetObjectsReturnsSchema )
{
    ScopedStream stream;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    rc = AdbcConnectionGetObjects( &conn_,
                                   ADBC_OBJECT_DEPTH_TABLES,
                                   nullptr,
                                   "ARROW_ADBC",
                                   nullptr,
                                   nullptr,
                                   0,
                                   &stream.stream,
                                   &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
    ASSERT_NE( stream.stream.release, nullptr );

    ScopedSchema schema;
    int na_rc = 0;
    int64_t row_count = 0;

    na_rc = stream.stream.get_schema( &stream.stream, &schema.schema );
    ASSERT_EQ( na_rc, 0 );

    while( true )
    {
        ScopedArray batch;
        na_rc = stream.stream.get_next( &stream.stream, &batch.array );
        ASSERT_EQ( na_rc, 0 );
        if( batch.array.release == nullptr )
        {
            break;
        }
        row_count += batch.array.length;
    }

    /*
     *  At least one catalog row must be returned for the ARROW_ADBC schema filter.
     */

    EXPECT_GE( row_count, 1 );
}

/*
 *  ===========================================================================
 *  Db2GetTableSchemaTest — AdbcConnectionGetTableSchema
 *  ===========================================================================
 */

TEST_F( Db2LiveFixture, GetTableSchemaForSalesSource )
{
    ScopedSchema schema;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    rc = AdbcConnectionGetTableSchema(
        &conn_, nullptr, "ARROW_ADBC", "SALES_SOURCE", &schema.schema, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();
    ASSERT_NE( schema.schema.release, nullptr );

    /*
     *  SALES_SOURCE has 4 columns: ID, CUSTOMER_NAME, AMOUNT, UPDATED_AT.
     */

    EXPECT_EQ( schema.schema.n_children, 4 );

    /*
     *  Verify column names.
     */

    ASSERT_NE( schema.schema.children[0]->name, nullptr );
    EXPECT_STREQ( schema.schema.children[0]->name, "ID" );
    ASSERT_NE( schema.schema.children[1]->name, nullptr );
    EXPECT_STREQ( schema.schema.children[1]->name, "CUSTOMER_NAME" );
    ASSERT_NE( schema.schema.children[2]->name, nullptr );
    EXPECT_STREQ( schema.schema.children[2]->name, "AMOUNT" );
    ASSERT_NE( schema.schema.children[3]->name, nullptr );
    EXPECT_STREQ( schema.schema.children[3]->name, "UPDATED_AT" );
}

TEST_F( Db2LiveFixture, GetTableSchemaUnknownTableFails )
{
    ScopedSchema schema;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;

    rc = AdbcConnectionGetTableSchema(
        &conn_, nullptr, "ARROW_ADBC", "NO_SUCH_TABLE_XYZ", &schema.schema, &err.err );

    EXPECT_NE( rc, ADBC_STATUS_OK );
}

/*
 *  ===========================================================================
 *  Db2IngestTest — bulk ingestion via AdbcStatementSetOption + BindStream
 *  ===========================================================================
 */

/*
 *  Helper: build a 2-column (ID INTEGER, NAME VARCHAR) ArrowArrayStream
 *  with the given row data and return it via out_stream.
 *
 *  Caller is responsible for releasing *out_stream when done.
 */
static void BuildIngestStream( const std::vector<int32_t>& ids,
                               const std::vector<std::string>& names,
                               ArrowArrayStream* out_stream )
{
    ArrowSchema schema;
    ArrowArray array;
    ArrowError ae;
    int na_rc = 0;

    std::memset( &schema, 0, sizeof( schema ) );
    std::memset( &array, 0, sizeof( array ) );

    ArrowSchemaInit( &schema );
    na_rc = ArrowSchemaSetTypeStruct( &schema, 2 );
    ASSERT_EQ( na_rc, 0 );

    na_rc = ArrowSchemaSetType( schema.children[0], NANOARROW_TYPE_INT32 );
    ASSERT_EQ( na_rc, 0 );
    ArrowSchemaSetName( schema.children[0], "ID" );

    na_rc = ArrowSchemaSetType( schema.children[1], NANOARROW_TYPE_STRING );
    ASSERT_EQ( na_rc, 0 );
    ArrowSchemaSetName( schema.children[1], "NAME" );

    na_rc = ArrowArrayInitFromSchema( &array, &schema, &ae );
    ASSERT_EQ( na_rc, 0 );
    na_rc = ArrowArrayStartAppending( &array );
    ASSERT_EQ( na_rc, 0 );

    for( size_t i = 0; i < ids.size(); i++ )
    {
        na_rc = ArrowArrayAppendInt( array.children[0], static_cast<int64_t>( ids[i] ) );
        ASSERT_EQ( na_rc, 0 );
        na_rc = ArrowArrayAppendString( array.children[1],
                                        ArrowCharView( names[i].c_str() ) );
        ASSERT_EQ( na_rc, 0 );
        na_rc = ArrowArrayFinishElement( &array );
        ASSERT_EQ( na_rc, 0 );
    }

    na_rc = ArrowArrayFinishBuildingDefault( &array, &ae );
    ASSERT_EQ( na_rc, 0 );

    MakeArrayStream( &schema, &array, out_stream );
}

/*
 *  Helper: count rows in a table via SELECT COUNT(*).
 *  Returns -1 on any ADBC/nanoarrow error.
 */
static int64_t CountRows( AdbcConnection* conn, const char* table )
{
    AdbcStatement stmt;
    ScopedStream stream;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;
    int64_t count = -1;
    char sql[256] = { 0 };
    int na_rc = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );
    std::snprintf( sql, sizeof( sql ), "SELECT COUNT(*) FROM %s", table );

    rc = AdbcStatementNew( conn, &stmt, &err.err );
    if( rc != ADBC_STATUS_OK )
    {
        return ( -1 );
    }

    rc = AdbcStatementSetSqlQuery( &stmt, sql, &err.err );
    if( rc != ADBC_STATUS_OK )
    {
        AdbcStatementRelease( &stmt, nullptr );
        return ( -1 );
    }

    rc = AdbcStatementExecuteQuery( &stmt, &stream.stream, &rows, &err.err );
    if( rc != ADBC_STATUS_OK )
    {
        AdbcStatementRelease( &stmt, nullptr );
        return ( -1 );
    }

    ScopedSchema schema;
    na_rc = stream.stream.get_schema( &stream.stream, &schema.schema );
    if( na_rc != NANOARROW_OK )
    {
        AdbcStatementRelease( &stmt, nullptr );
        return ( -1 );
    }

    ScopedArray batch;
    na_rc = stream.stream.get_next( &stream.stream, &batch.array );
    if( na_rc != NANOARROW_OK || batch.array.release == nullptr )
    {
        AdbcStatementRelease( &stmt, nullptr );
        return ( -1 );
    }

    ArrowArrayView view;
    ArrowArrayViewInitFromSchema( &view, &schema.schema, nullptr );
    ArrowArrayViewSetArray( &view, &batch.array, nullptr );
    count = ArrowArrayViewGetIntUnsafe( view.children[0], 0 );
    ArrowArrayViewReset( &view );

    AdbcStatementRelease( &stmt, nullptr );
    return ( count );
}

/*
 *  Test 1 — mode=create: creates a new table and inserts 3 rows.
 */
TEST_F( Db2LiveFixture, IngestCreateAndInsert )
{
    AdbcStatement stmt;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    /*
     *  Ensure the target table does not exist before the test.
     */

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );

    /*
     *  Build a 3-row stream: ID=1/2/3, NAME=Alice/Bob/Carol.
     */

    ArrowArrayStream bind_stream;
    std::memset( &bind_stream, 0, sizeof( bind_stream ) );

    BuildIngestStream( { 1, 2, 3 }, { "Alice", "Bob", "Carol" }, &bind_stream );

    /*
     *  Set up the ingest statement.
     */

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_DB_SCHEMA, "ARROW_ADBC", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_TABLE, "ADBC_INGEST_TMP", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_MODE, ADBC_INGEST_OPTION_MODE_CREATE, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementBindStream( &stmt, &bind_stream, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    EXPECT_EQ( rows, 3 );

    AdbcStatementRelease( &stmt, nullptr );

    /*
     *  Verify 3 rows exist in the new table.
     */

    EXPECT_EQ( CountRows( &conn_, "ARROW_ADBC.ADBC_INGEST_TMP" ), 3 );

    /*
     *  Cleanup.
     */

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
}

/*
 *  Test 2 — mode=append: appends 2 more rows to an existing table.
 */
TEST_F( Db2LiveFixture, IngestAppend )
{
    AdbcStatement stmt;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    /*
     *  Create the table with 1 existing row.
     */

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_INGEST_TMP "
                "( ID INTEGER, NAME VARCHAR(512) )" );
    ExecUpdate( "INSERT INTO ARROW_ADBC.ADBC_INGEST_TMP VALUES ( 0, 'Existing' )" );

    /*
     *  Append 2 rows via ingest.
     */

    ArrowArrayStream bind_stream;
    std::memset( &bind_stream, 0, sizeof( bind_stream ) );
    BuildIngestStream( { 1, 2 }, { "Alice", "Bob" }, &bind_stream );

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_DB_SCHEMA, "ARROW_ADBC", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_TABLE, "ADBC_INGEST_TMP", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_MODE, ADBC_INGEST_OPTION_MODE_APPEND, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementBindStream( &stmt, &bind_stream, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    EXPECT_EQ( rows, 2 );

    AdbcStatementRelease( &stmt, nullptr );

    /*
     *  Total must be 1 (existing) + 2 (appended) = 3.
     */

    EXPECT_EQ( CountRows( &conn_, "ARROW_ADBC.ADBC_INGEST_TMP" ), 3 );

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
}

/*
 *  Test 3 — mode=replace: drops and recreates, old rows disappear.
 */
TEST_F( Db2LiveFixture, IngestReplace )
{
    AdbcStatement stmt;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    /*
     *  Create the table with 5 existing rows.
     */

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_INGEST_TMP "
                "( ID INTEGER, NAME VARCHAR(512) )" );
    ExecUpdate( "INSERT INTO ARROW_ADBC.ADBC_INGEST_TMP "
                "VALUES ( 99, 'OldRow1' )" );
    ExecUpdate( "INSERT INTO ARROW_ADBC.ADBC_INGEST_TMP "
                "VALUES ( 100, 'OldRow2' )" );

    /*
     *  Replace with 1 new row.
     */

    ArrowArrayStream bind_stream;
    std::memset( &bind_stream, 0, sizeof( bind_stream ) );
    BuildIngestStream( { 1 }, { "NewRow" }, &bind_stream );

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_DB_SCHEMA, "ARROW_ADBC", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_TABLE, "ADBC_INGEST_TMP", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_MODE, ADBC_INGEST_OPTION_MODE_REPLACE, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementBindStream( &stmt, &bind_stream, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    EXPECT_EQ( rows, 1 );

    AdbcStatementRelease( &stmt, nullptr );

    /*
     *  Only 1 row should remain — old rows dropped by replace.
     */

    EXPECT_EQ( CountRows( &conn_, "ARROW_ADBC.ADBC_INGEST_TMP" ), 1 );

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
}

/*
 *  Test 4 — mode=create on an existing table returns ADBC_STATUS_ALREADY_EXISTS.
 */
TEST_F( Db2LiveFixture, IngestCreateFailsIfTableExists )
{
    AdbcStatement stmt;
    ScopedError err;
    AdbcStatusCode rc = ADBC_STATUS_OK;
    int64_t rows = 0;

    std::memset( &stmt, 0, sizeof( stmt ) );

    /*
     *  Create the table upfront so mode=create must fail.
     */

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
    ExecUpdate( "CREATE TABLE ARROW_ADBC.ADBC_INGEST_TMP "
                "( ID INTEGER, NAME VARCHAR(512) )" );

    ArrowArrayStream bind_stream;
    std::memset( &bind_stream, 0, sizeof( bind_stream ) );
    BuildIngestStream( { 1 }, { "Alice" }, &bind_stream );

    rc = AdbcStatementNew( &conn_, &stmt, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_DB_SCHEMA, "ARROW_ADBC", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_TARGET_TABLE, "ADBC_INGEST_TMP", &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementSetOption(
        &stmt, ADBC_INGEST_OPTION_MODE, ADBC_INGEST_OPTION_MODE_CREATE, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementBindStream( &stmt, &bind_stream, &err.err );
    ASSERT_EQ( rc, ADBC_STATUS_OK ) << err.message();

    rc = AdbcStatementExecuteQuery( &stmt, nullptr, &rows, &err.err );

    /*
     *  ADBC spec §5.1.1.2: mode=create on existing table → ADBC_STATUS_ALREADY_EXISTS.
     */

    EXPECT_EQ( rc, ADBC_STATUS_ALREADY_EXISTS ) << err.message();

    AdbcStatementRelease( &stmt, nullptr );

    ExecUpdateIgnore( "DROP TABLE ARROW_ADBC.ADBC_INGEST_TMP" );
}
