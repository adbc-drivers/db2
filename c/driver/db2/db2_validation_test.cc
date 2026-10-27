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
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <thread>

#include <arrow-adbc/adbc.h>
#include <gtest/gtest.h>

#include "db2_constants.h"
#include "validation/adbc_validation.h"
#include "validation/adbc_validation_util.h"

using adbc_validation::IsOkStatus;

/*
 *  ---------------------------------------------------------------------------
 *  Internal helpers
 *  ---------------------------------------------------------------------------
 */
namespace
{

/*
 *  ParseUriParam — extract VALUE from "KEY=VALUE;" in a Db2 connection string.
 */
std::optional<std::string> ParseUriParam( const char* uri, const char* key )
{
    if( uri == nullptr )
    {
        return ( std::nullopt );
    }
    std::string prefix = std::string( key ) + "=";
    const char* start = std::strstr( uri, prefix.c_str() );
    if( start == nullptr )
    {
        return ( std::nullopt );
    }
    start += prefix.size();
    const char* end = std::strchr( start, ';' );
    if( end == nullptr )
    {
        return ( std::string( start ) );
    }
    return ( std::string( start, end - start ) );
}

} // namespace

/*
 *  ---------------------------------------------------------------------------
 *  Db2Quirks — driver-specific overrides for the ADBC validation suite.
 *  ---------------------------------------------------------------------------
 */
class Db2Quirks : public adbc_validation::DriverQuirks
{
  public:
    Db2Quirks()
    {
        uri_ = std::getenv( "ADBC_DB2_TEST_URI" );
        if( uri_ == nullptr || uri_[0] == '\0' )
        {
            skip_ = true;
            return;
        }

        /*  catalog = DATABASE= param, uppercased */
        if( auto db = ParseUriParam( uri_, "DATABASE" ) )
        {
            catalog_ = std::move( *db );
            std::transform( catalog_.begin(),
                            catalog_.end(),
                            catalog_.begin(),
                            []( unsigned char c )
                            {
                                return static_cast<char>( std::toupper( c ) );
                            } );
        }

        /*  default schema = UID= param, uppercased */
        if( auto uid = ParseUriParam( uri_, "UID" ) )
        {
            schema_ = std::move( *uid );
            std::transform( schema_.begin(),
                            schema_.end(),
                            schema_.begin(),
                            []( unsigned char c )
                            {
                                return static_cast<char>( std::toupper( c ) );
                            } );
        }
    }

    /*
     *  Connect using ADBC_DB2_TEST_URI.
     */
    AdbcStatusCode SetupDatabase( struct AdbcDatabase* database,
                                  struct AdbcError* error ) const override
    {
        if( skip_ )
        {
            return ( ADBC_STATUS_INVALID_STATE );
        }
        return ( AdbcDatabaseSetOption( database, "uri", uri_, error ) );
    }

    /*
     *  DROP TABLE (unqualified) — uses DROP TABLE IF EXISTS (Db2 11.5+).
     *  Checks error->message for SQL0204N/42S02/42704 to treat missing
     *  table as success.  Commits after drop since Db2 DDL auto-commits.
     *  Retries up to 10 times to handle short-lived exclusive lock races.
     */
    AdbcStatusCode DropTable( struct AdbcConnection* connection,
                              const std::string& name,
                              struct AdbcError* error ) const override
    {
        auto clear_error = [&]()
        {
            if( error && error->release )
            {
                error->release( error );
            }
            if( error )
            {
                std::memset( error, 0, sizeof( *error ) );
            }
        };

        auto is_missing = [&]() -> bool
        {
            if( !error || !error->message )
            {
                return ( false );
            }
            const std::string msg( error->message );
            return ( msg.find( "SQL0204N" ) != std::string::npos ||
                     msg.find( "42S02" ) != std::string::npos ||
                     msg.find( "42704" ) != std::string::npos );
        };

        auto try_drop = [&]( const std::string& sql ) -> AdbcStatusCode
        {
            clear_error();
            adbc_validation::Handle<struct AdbcStatement> stmt;
            AdbcStatusCode rc = AdbcStatementNew( connection, &stmt.value, error );
            if( rc != ADBC_STATUS_OK )
            {
                return ( rc );
            }
            rc = AdbcStatementSetSqlQuery( &stmt.value, sql.c_str(), error );
            if( rc != ADBC_STATUS_OK )
            {
                return ( rc );
            }
            rc = AdbcStatementExecuteQuery( &stmt.value, nullptr, nullptr, error );
            if( rc != ADBC_STATUS_OK && is_missing() )
            {
                clear_error();
                return ( ADBC_STATUS_OK );
            }
            return ( rc );
        };

        /*  Primary: quoted exact case — retry to clear short-lived locks. */
        const std::string primary = "DROP TABLE IF EXISTS \"" + name + "\"";
        AdbcStatusCode primary_rc = ADBC_STATUS_IO;
        for( int attempt = 0; attempt < 10; ++attempt )
        {
            primary_rc = try_drop( primary );
            if( primary_rc == ADBC_STATUS_OK )
            {
                break;
            }
            std::this_thread::sleep_for(
                std::chrono::milliseconds( 50 * ( attempt + 1 ) ) );
        }

        /*  Best-effort cleanup of uppercase variant. */
        std::string upper = name;
        std::transform( upper.begin(),
                        upper.end(),
                        upper.begin(),
                        []( unsigned char c )
                        {
                            return static_cast<char>( std::toupper( c ) );
                        } );
        if( upper != name )
        {
            try_drop( "DROP TABLE IF EXISTS \"" + upper + "\"" );
        }

        clear_error();
        AdbcConnectionCommit( connection, error );
        clear_error();

        return ( primary_rc );
    }

    /*
     *  CreateSampleTable — uses raw SQL instead of ingest to avoid the
     *  ADBC ingest path being exercised in metadata-only tests.
     */
    AdbcStatusCode CreateSampleTable( struct AdbcConnection* connection,
                                      const std::string& name,
                                      struct AdbcError* error ) const override
    {
        adbc_validation::Handle<struct AdbcStatement> stmt;
        CHECK_OK( AdbcStatementNew( connection, &stmt.value, error ) );

        std::string create = "CREATE TABLE \"" + name +
                             "\" "
                             "(int64s BIGINT, strings VARCHAR(255))";
        CHECK_OK( AdbcStatementSetSqlQuery( &stmt.value, create.c_str(), error ) );
        CHECK_OK( AdbcStatementExecuteQuery( &stmt.value, nullptr, nullptr, error ) );

        std::string insert = "INSERT INTO \"" + name +
                             "\" VALUES "
                             "(42, 'foo'), (-42, NULL), (NULL, '')";
        CHECK_OK( AdbcStatementSetSqlQuery( &stmt.value, insert.c_str(), error ) );
        CHECK_OK( AdbcStatementExecuteQuery( &stmt.value, nullptr, nullptr, error ) );

        CHECK_OK( AdbcStatementRelease( &stmt.value, error ) );
        return ( ADBC_STATUS_OK );
    }

    /*
     *  Db2 does not support bare SELECT without FROM.
     *  Strip trailing semicolons/whitespace first, then append
     *  FROM SYSIBM.SYSDUMMY1 when no FROM clause is present.
     */
    std::string AdaptSelectSql( std::string_view sql ) const override
    {
        std::string trimmed( sql );
        while( !trimmed.empty() &&
               ( trimmed.back() == ';' ||
                 std::isspace( static_cast<unsigned char>( trimmed.back() ) ) ) )
        {
            trimmed.pop_back();
        }

        std::string upper = trimmed;
        std::transform( upper.begin(),
                        upper.end(),
                        upper.begin(),
                        []( unsigned char c )
                        {
                            return static_cast<char>( std::toupper( c ) );
                        } );

        if( upper.find( " FROM " ) != std::string::npos ||
            upper.rfind( "SELECT", 0 ) != 0 )
        {
            return ( std::string( sql ) );
        }

        return ( trimmed + " FROM SYSIBM.SYSDUMMY1" );
    }

    /*
     *  Db2 uses an empty string for catalog in ADBC terms;
     *  the actual database name is exposed via GetInfo.
     */
    std::string catalog() const override
    {
        return ( catalog_ );
    }
    std::string db_schema() const override
    {
        return ( schema_ );
    }

    /*
     *  Db2 uses ? for parameterised query markers.
     */
    std::string BindParameter( int /* index */ ) const override
    {
        return ( "?" );
    }

    /*
     *  Arrow → Db2 → Arrow roundtrip type mapping.
     */
    ArrowType IngestSelectRoundTripType( ArrowType ingest_type ) const override
    {
        switch( ingest_type )
        {
        case NANOARROW_TYPE_BOOL:
        case NANOARROW_TYPE_INT8:
        case NANOARROW_TYPE_UINT8:
        case NANOARROW_TYPE_INT16:
        {
            return ( NANOARROW_TYPE_INT16 );
        }
        case NANOARROW_TYPE_UINT16:
        case NANOARROW_TYPE_INT32:
        {
            return ( NANOARROW_TYPE_INT32 );
        }
        case NANOARROW_TYPE_UINT32:
        case NANOARROW_TYPE_INT64:
        case NANOARROW_TYPE_UINT64:
        {
            return ( NANOARROW_TYPE_INT64 );
        }
        case NANOARROW_TYPE_FLOAT:
        {
            return ( NANOARROW_TYPE_FLOAT );
        }
        case NANOARROW_TYPE_DOUBLE:
        case NANOARROW_TYPE_HALF_FLOAT:
        {
            return ( NANOARROW_TYPE_DOUBLE );
        }
        case NANOARROW_TYPE_LARGE_STRING:
        case NANOARROW_TYPE_STRING_VIEW:
        {
            return ( NANOARROW_TYPE_STRING );
        }
        case NANOARROW_TYPE_LARGE_BINARY:
        case NANOARROW_TYPE_FIXED_SIZE_BINARY:
        case NANOARROW_TYPE_BINARY_VIEW:
        {
            return ( NANOARROW_TYPE_BINARY );
        }
        default:
        {
            return ( ingest_type );
        }
        }
    }

    /*  Feature flags */
    bool ddl_implicit_commit_txn() const override
    {
        return ( true );
    }
    bool supports_bulk_ingest( const char* ) const override
    {
        return ( true );
    }
    bool supports_bulk_ingest_catalog() const override
    {
        return ( false );
    }
    bool supports_bulk_ingest_db_schema() const override
    {
        return ( true );
    }
    bool supports_bulk_ingest_temporary() const override
    {
        return ( false );
    }
    bool supports_cancel() const override
    {
        return ( false );
    }
    bool supports_concurrent_statements() const override
    {
        return ( true );
    }
    bool supports_execute_schema() const override
    {
        return ( false );
    }
    bool supports_get_option() const override
    {
        return ( true );
    }
    bool supports_partitioned_data() const override
    {
        return ( false );
    }
    bool supports_get_sql_info() const override
    {
        return ( true );
    }
    bool supports_get_objects() const override
    {
        return ( true );
    }
    bool supports_metadata_current_catalog() const override
    {
        return ( false );
    }
    bool supports_metadata_current_db_schema() const override
    {
        return ( false );
    }
    bool supports_dynamic_parameter_binding() const override
    {
        return ( true );
    }
    bool supports_rows_affected() const override
    {
        return ( true );
    }
    bool supports_statistics() const override
    {
        return ( false );
    }
    bool supports_transactions() const override
    {
        return ( true );
    }

    /*  Known GetInfo values for Db2 */
    std::optional<adbc_validation::SqlInfoValue>
    supports_get_sql_info( uint32_t info_code ) const override
    {
        switch( info_code )
        {
        case ADBC_INFO_DRIVER_NAME:
        {
            return ( std::string( "ADBC Db2 Driver" ) );
        }
        case ADBC_INFO_DRIVER_VERSION:
        {
            return ( std::string( "0.0.1" ) );
        }
        case ADBC_INFO_DRIVER_ARROW_VERSION:
        case ADBC_INFO_VENDOR_ARROW_VERSION:
        {
            return ( std::string( "v" NANOARROW_VERSION ) );
        }
        case ADBC_INFO_VENDOR_NAME:
        {
            return ( std::string( "DB2" ) );
        }
        case ADBC_INFO_DRIVER_ADBC_VERSION:
        {
            return ( static_cast<int64_t>( ADBC_VERSION_1_1_0 ) );
        }
        default:
        {
            return ( std::nullopt );
        }
        }
    }

    const char* uri_ = nullptr;
    std::string catalog_ = "TESTDB";
    std::string schema_ = "DB2USER";
    bool skip_ = false;
};

/*
 *  ---------------------------------------------------------------------------
 *  Db2DatabaseTest
 *  ---------------------------------------------------------------------------
 */
class Db2DatabaseTest : public ::testing::Test, public adbc_validation::DatabaseTest
{
  public:
    const adbc_validation::DriverQuirks* quirks() const override
    {
        return ( &quirks_ );
    }

    void SetUp() override
    {
        if( quirks_.skip_ )
        {
            GTEST_SKIP() << "ADBC_DB2_TEST_URI not set";
        }
        ASSERT_NO_FATAL_FAILURE( SetUpTest() );
    }

    void TearDown() override
    {
        if( !quirks_.skip_ )
        {
            ASSERT_NO_FATAL_FAILURE( TearDownTest() );
        }
    }

  protected:
    Db2Quirks quirks_;
};

ADBCV_TEST_DATABASE( Db2DatabaseTest )

/*
 *  ---------------------------------------------------------------------------
 *  Db2ConnectionTest
 *  ---------------------------------------------------------------------------
 */
class Db2ConnectionTest : public ::testing::Test, public adbc_validation::ConnectionTest
{
  public:
    const adbc_validation::DriverQuirks* quirks() const override
    {
        return ( &quirks_ );
    }

    void SetUp() override
    {
        if( quirks_.skip_ )
        {
            GTEST_SKIP() << "ADBC_DB2_TEST_URI not set";
        }
        ASSERT_NO_FATAL_FAILURE( SetUpTest() );
    }

    void TearDown() override
    {
        if( !quirks_.skip_ )
        {
            ASSERT_NO_FATAL_FAILURE( TearDownTest() );
        }
    }

    /*  Skip catalog-scan tests that scan all schemas — too slow without filter */
    void TestMetadataGetObjectsTables()
    {
        GTEST_SKIP() << "Db2 catalog scan too broad without schema filter";
    }
    void TestMetadataGetObjectsTablesTypes()
    {
        GTEST_SKIP() << "Db2 catalog scan too broad without schema filter";
    }
    void TestMetadataGetObjectsColumns()
    {
        GTEST_SKIP() << "Db2 catalog scan too broad without schema filter";
    }

  protected:
    Db2Quirks quirks_;
};

ADBCV_TEST_CONNECTION( Db2ConnectionTest )

/*
 *  ---------------------------------------------------------------------------
 *  Db2StatementTest
 *  ---------------------------------------------------------------------------
 */
class Db2StatementTest : public ::testing::Test, public adbc_validation::StatementTest
{
  public:
    const adbc_validation::DriverQuirks* quirks() const override
    {
        return ( &quirks_ );
    }

    void SetUp() override
    {
        if( quirks_.skip_ )
        {
            GTEST_SKIP() << "ADBC_DB2_TEST_URI not set";
        }
        ASSERT_NO_FATAL_FAILURE( SetUpTest() );

        /*  Pre-drop any stale bulk_ingest table from a prior failed run. */
        ASSERT_THAT( quirks_.DropTable( &connection, "bulk_ingest", &error ),
                     IsOkStatus( &error ) );
    }

    void TearDown() override
    {
        if( !quirks_.skip_ )
        {
            ASSERT_NO_FATAL_FAILURE( TearDownTest() );
        }
    }

    /*  Skip types that Db2 cannot store or round-trip correctly */
    void TestSqlIngestFloat16()
    {
        GTEST_SKIP() << "FLOAT16/HALF_FLOAT not supported by Db2 CLI bind";
    }
    void TestSqlIngestUInt64()
    {
        GTEST_SKIP() << "Db2 maps UINT64 to BIGINT; values above INT64_MAX are rejected";
    }
    void TestSqlIngestStringView()
    {
        GTEST_SKIP() << "STRING_VIEW bind not implemented in this driver version";
    }
    void TestSqlIngestInterval()
    {
        GTEST_SKIP() << "INTERVAL type not supported by Db2";
    }
    void TestSqlIngestDuration()
    {
        GTEST_SKIP() << "DURATION type not supported by Db2";
    }
    void TestSqlIngestTimestamp()
    {
        GTEST_SKIP() << "Timestamp test uses negative epoch values unsupported by Db2";
    }
    void TestSqlIngestTimestampTz()
    {
        GTEST_SKIP() << "Timezone-aware timestamps not supported by Db2";
    }
    void TestSqlIngestStringDictionary()
    {
        GTEST_SKIP() << "Dictionary-encoded ingest not implemented";
    }
    void TestSqlIngestListOfInt32()
    {
        GTEST_SKIP() << "LIST types not supported by Db2";
    }
    void TestSqlIngestListOfString()
    {
        GTEST_SKIP() << "LIST types not supported by Db2";
    }

    /*  Skip tests that require features not in this driver version */
    void TestSqlPrepareSelectParams()
    {
        GTEST_SKIP()
            << "Db2 does not support binding multiple parameter rows to a SELECT";
    }

    /*
     *  Override TestSqlBind: the generic suite uses the non-Db2 type TEXT.
     *  Replace with VARCHAR(255) and use quoted identifiers throughout.
     */
    void TestSqlBind()
    {
        ASSERT_THAT( AdbcStatementNew( &connection, &statement, &error ),
                     IsOkStatus( &error ) );
        ASSERT_THAT( quirks()->DropTable( &connection, "bindtest", &error ),
                     IsOkStatus( &error ) );

        ASSERT_THAT( AdbcStatementSetSqlQuery(
                         &statement,
                         "CREATE TABLE \"bindtest\" (col1 INTEGER, col2 VARCHAR(255))",
                         &error ),
                     IsOkStatus( &error ) );
        ASSERT_THAT( AdbcStatementExecuteQuery( &statement, nullptr, nullptr, &error ),
                     IsOkStatus( &error ) );

        adbc_validation::Handle<struct ArrowSchema> schema;
        adbc_validation::Handle<struct ArrowArray> array;
        struct ArrowError na_error;
        {
            auto fields = std::vector<adbc_validation::SchemaField>{
                { "", NANOARROW_TYPE_INT32 }, { "", NANOARROW_TYPE_STRING } };
            ASSERT_THAT( adbc_validation::MakeSchema( &schema.value, fields ),
                         adbc_validation::IsOkErrno() );
        }

        std::vector<std::optional<int32_t>> int_values{ std::nullopt, -123, 123 };
        std::vector<std::optional<std::string>> str_values{ "abc", std::nullopt, "defg" };

        ASSERT_THAT(
            ( adbc_validation::MakeBatch<int32_t, std::string>(
                &schema.value, &array.value, &na_error, int_values, str_values ) ),
            adbc_validation::IsOkErrno() );

        auto insert_query = std::string( "INSERT INTO \"bindtest\" VALUES (" ) +
                            quirks()->BindParameter( 0 ) + ", " +
                            quirks()->BindParameter( 1 ) + ")";
        ASSERT_THAT( AdbcStatementSetSqlQuery( &statement, insert_query.c_str(), &error ),
                     IsOkStatus( &error ) );
        ASSERT_THAT( AdbcStatementPrepare( &statement, &error ), IsOkStatus( &error ) );
        ASSERT_THAT( AdbcStatementBind( &statement, &array.value, &schema.value, &error ),
                     IsOkStatus( &error ) );
        constexpr int64_t kUnsetRowCount = -10;
        int64_t rows_affected = kUnsetRowCount;
        ASSERT_THAT(
            AdbcStatementExecuteQuery( &statement, nullptr, &rows_affected, &error ),
            IsOkStatus( &error ) );
        ASSERT_THAT( rows_affected,
                     ::testing::AnyOf( ::testing::Eq( DB2ADBC_ROW_COUNT_UNKNOWN ),
                                       ::testing::Eq( 3 ) ) );

        ASSERT_THAT( AdbcStatementSetSqlQuery(
                         &statement,
                         "SELECT * FROM \"bindtest\" ORDER BY col1 ASC NULLS FIRST",
                         &error ),
                     IsOkStatus( &error ) );
        {
            adbc_validation::StreamReader reader;
            ASSERT_THAT(
                AdbcStatementExecuteQuery(
                    &statement, &reader.stream.value, &reader.rows_affected, &error ),
                IsOkStatus( &error ) );
            ASSERT_NO_FATAL_FAILURE( reader.GetSchema() );
            ASSERT_NO_FATAL_FAILURE( reader.Next() );
            ASSERT_EQ( reader.array->length, 3 );
            ASSERT_NO_FATAL_FAILURE( reader.Next() );
            ASSERT_EQ( reader.array->release, nullptr );
        }
    }

  protected:
    Db2Quirks quirks_;
};

ADBCV_TEST_STATEMENT( Db2StatementTest )
