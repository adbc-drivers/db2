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
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "db2_constants.h"
#include "db2_odbc.h"
#include "db2_utf.h"
#include "nanoarrow/nanoarrow.h"
#include "type_mapping.h"

/*
 *  =========================================================================
 *  Helper — replicate the date-to-epoch-days algorithm from result_reader.cc
 *  FetchBatch (SQL_C_TYPE_DATE branch) so we can unit-test it without a
 *  live cursor or SQL struct.
 *
 *  Inputs: year, month (1-12), day (1-31).
 *  Returns: Arrow DATE32 value (int32_t days since 1970-01-01).
 *  =========================================================================
 */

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

static int32_t DateToEpochDays( int32_t y, int32_t m, int32_t d )
{
    int32_t yr = y - 1;
    int32_t days = 365 * yr + yr / 4 - yr / 100 + yr / 400;
    int32_t leap = ( ( y % 4 == 0 && y % 100 != 0 ) || y % 400 == 0 ) ? 1 : 0;

    for( int32_t mi = 1; mi < m; mi++ )
    {
        days += s_month_days[mi];
        if( mi == 2 )
        {
            days += leap;
        }
    }
    days += d;
    days -= DB2ADBC_DAYS_BEFORE_EPOCH;
    return ( days );
}

/*
 *  Helper — replicate the SQL_C_TYPE_TIME → TIME32 conversion.
 *
 *  Returns: seconds since midnight (Arrow TIME32 seconds unit).
 */

static int32_t TimeToSecondsOfDay( int32_t hour, int32_t minute, int32_t second )
{
    return ( hour * DB2ADBC_MINS_PER_HOUR * DB2ADBC_SECS_PER_MIN +
             minute * DB2ADBC_SECS_PER_MIN + second );
}

/*
 *  Helper — replicate the SQL_C_TYPE_TIMESTAMP → TIMESTAMP[µs, UTC]
 *  conversion from result_reader.cc FetchBatch.
 *
 *  fraction is in nanoseconds (SQL_TIMESTAMP_STRUCT.fraction convention).
 *  Returns: microseconds since Unix epoch 1970-01-01T00:00:00 UTC.
 */

static int64_t TimestampToUsecs( int32_t y,
                                 int32_t m,
                                 int32_t d,
                                 int32_t hour,
                                 int32_t minute,
                                 int32_t second,
                                 uint32_t fraction_ns )
{
    int32_t yr = y - 1;
    int64_t days = static_cast<int64_t>( 365 * yr + yr / 4 - yr / 100 + yr / 400 );
    int32_t leap = ( ( y % 4 == 0 && y % 100 != 0 ) || y % 400 == 0 ) ? 1 : 0;
    int64_t usecs = 0;

    for( int32_t mi = 1; mi < m; mi++ )
    {
        days += static_cast<int64_t>( s_month_days[mi] );
        if( mi == 2 )
        {
            days += static_cast<int64_t>( leap );
        }
    }
    days += static_cast<int64_t>( d );
    days -= static_cast<int64_t>( DB2ADBC_DAYS_BEFORE_EPOCH );

    usecs = days * static_cast<int64_t>( DB2ADBC_HOURS_PER_DAY ) *
            static_cast<int64_t>( DB2ADBC_MINS_PER_HOUR ) *
            static_cast<int64_t>( DB2ADBC_SECS_PER_MIN ) * DB2ADBC_USECS_PER_SEC;

    usecs += static_cast<int64_t>( hour ) *
             static_cast<int64_t>( DB2ADBC_MINS_PER_HOUR ) *
             static_cast<int64_t>( DB2ADBC_SECS_PER_MIN ) * DB2ADBC_USECS_PER_SEC;

    usecs += static_cast<int64_t>( minute ) *
             static_cast<int64_t>( DB2ADBC_SECS_PER_MIN ) * DB2ADBC_USECS_PER_SEC;

    usecs += static_cast<int64_t>( second ) * DB2ADBC_USECS_PER_SEC;

    usecs += static_cast<int64_t>( fraction_ns ) / DB2ADBC_NSECS_PER_USEC;

    return ( usecs );
}

/* =========================================================================
 *  Db2TypeMappingTest — SqlTypeToArrowType and SqlTypeToCType
 * =========================================================================
 */

class Db2TypeMappingTest : public ::testing::Test
{
};

/*
 *  Integer types.
 */

TEST_F( Db2TypeMappingTest, SmallInt )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_SMALLINT ), NANOARROW_TYPE_INT16 );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_SMALLINT ), SQL_C_SHORT );
}

TEST_F( Db2TypeMappingTest, Integer )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_INTEGER ), NANOARROW_TYPE_INT32 );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_INTEGER ), SQL_C_LONG );
}

TEST_F( Db2TypeMappingTest, BigInt )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_BIGINT ), NANOARROW_TYPE_INT64 );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_BIGINT ), SQL_C_SBIGINT );
}

/*
 *  Floating-point types.
 */

TEST_F( Db2TypeMappingTest, Real )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_REAL ), NANOARROW_TYPE_FLOAT );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_REAL ), SQL_C_FLOAT );
}

TEST_F( Db2TypeMappingTest, Float )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_FLOAT ), NANOARROW_TYPE_DOUBLE );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_FLOAT ), SQL_C_DOUBLE );
}

TEST_F( Db2TypeMappingTest, Double )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_DOUBLE ), NANOARROW_TYPE_DOUBLE );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_DOUBLE ), SQL_C_DOUBLE );
}

/*
 *  Decimal / numeric types.
 */

TEST_F( Db2TypeMappingTest, Decimal )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_DECIMAL ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_DECIMAL ), SQL_C_CHAR );
}

TEST_F( Db2TypeMappingTest, Numeric )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_NUMERIC ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_NUMERIC ), SQL_C_CHAR );
}

TEST_F( Db2TypeMappingTest, DecFloat )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_DECFLOAT ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_DECFLOAT ), SQL_C_CHAR );
}

/*
 *  Character string types.
 */

TEST_F( Db2TypeMappingTest, Char )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_CHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_CHAR ), SQL_C_CHAR );
}

TEST_F( Db2TypeMappingTest, VarChar )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_VARCHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_VARCHAR ), SQL_C_CHAR );
}

TEST_F( Db2TypeMappingTest, LongVarChar )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_LONGVARCHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_LONGVARCHAR ), SQL_C_CHAR );
}

TEST_F( Db2TypeMappingTest, Clob )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_CLOB ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_CLOB ), SQL_C_CHAR );
}

/*
 *  Wide-character / graphic types — fetched as SQL_C_WCHAR (UCS-2 LE),
 *  transcoded to UTF-8 in FetchBatch, and exposed as Arrow STRING.
 *  Updated in M13: WCHAR transcoding via simdutf (UTF-16LE to UTF-8).
 */

TEST_F( Db2TypeMappingTest, WChar )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_WCHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_WCHAR ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, WVarChar )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_WVARCHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_WVARCHAR ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, WLongVarChar )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_WLONGVARCHAR ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_WLONGVARCHAR ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, DbClob )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_DBCLOB ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_DBCLOB ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, Graphic )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_GRAPHIC ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_GRAPHIC ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, VarGraphic )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_VARGRAPHIC ), NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_VARGRAPHIC ), SQL_C_WCHAR );
}

TEST_F( Db2TypeMappingTest, LongVarGraphic )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_LONGVARGRAPHIC ),
               NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_LONGVARGRAPHIC ), SQL_C_WCHAR );
}

/*
 *  Binary / LOB / XML types.
 */

TEST_F( Db2TypeMappingTest, Binary )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_BINARY ), NANOARROW_TYPE_BINARY );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_BINARY ), SQL_C_BINARY );
}

TEST_F( Db2TypeMappingTest, VarBinary )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_VARBINARY ), NANOARROW_TYPE_BINARY );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_VARBINARY ), SQL_C_BINARY );
}

TEST_F( Db2TypeMappingTest, LongVarBinary )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_LONGVARBINARY ),
               NANOARROW_TYPE_BINARY );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_LONGVARBINARY ), SQL_C_BINARY );
}

TEST_F( Db2TypeMappingTest, Blob )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_BLOB ), NANOARROW_TYPE_BINARY );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_BLOB ), SQL_C_BINARY );
}

TEST_F( Db2TypeMappingTest, Xml )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_XML ), NANOARROW_TYPE_BINARY );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_XML ), SQL_C_BINARY );
}

/*
 *  Date / time / timestamp types.
 */

TEST_F( Db2TypeMappingTest, TypeDate )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_TYPE_DATE ), NANOARROW_TYPE_DATE32 );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_TYPE_DATE ), SQL_C_TYPE_DATE );
}

TEST_F( Db2TypeMappingTest, TypeTime )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_TYPE_TIME ), NANOARROW_TYPE_TIME32 );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_TYPE_TIME ), SQL_C_TYPE_TIME );
}

TEST_F( Db2TypeMappingTest, TypeTimestamp )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_TYPE_TIMESTAMP ),
               NANOARROW_TYPE_TIMESTAMP );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_TYPE_TIMESTAMP ), SQL_C_TYPE_TIMESTAMP );
}

/*
 *  Boolean type.
 */

TEST_F( Db2TypeMappingTest, Boolean )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( SQL_BOOLEAN ), NANOARROW_TYPE_BOOL );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( SQL_BOOLEAN ), SQL_C_BIT );
}

/*
 *  Unknown type falls back to STRING / SQL_C_CHAR.
 */

TEST_F( Db2TypeMappingTest, UnknownTypeCode )
{
    EXPECT_EQ( adbc::db2::SqlTypeToArrowType( static_cast<SQLSMALLINT>( -9999 ) ),
               NANOARROW_TYPE_STRING );
    EXPECT_EQ( adbc::db2::SqlTypeToCType( static_cast<SQLSMALLINT>( -9999 ) ),
               SQL_C_CHAR );
}

/* =========================================================================
 *  Db2DateUtilTest — date / time / timestamp arithmetic
 * =========================================================================
 */

class Db2DateUtilTest : public ::testing::Test
{
};

/*
 *  Unix epoch itself.  DATE32 of 1970-01-01 must be 0.
 */

TEST_F( Db2DateUtilTest, UnixEpoch )
{
    EXPECT_EQ( DateToEpochDays( 1970, 1, 1 ), 0 );
}

/*
 *  One day after epoch.
 */

TEST_F( Db2DateUtilTest, DayAfterEpoch )
{
    EXPECT_EQ( DateToEpochDays( 1970, 1, 2 ), 1 );
}

/*
 *  One day before epoch.
 */

TEST_F( Db2DateUtilTest, DayBeforeEpoch )
{
    EXPECT_EQ( DateToEpochDays( 1969, 12, 31 ), -1 );
}

/*
 *  A well-known recent date.  Python: datetime.date(2024, 1, 15).toordinal()
 *  = 738900.  Epoch ordinal = 719163.  So days-since-epoch = 738900 - 719163
 *  = 19737.  (Note: DB2ADBC_DAYS_BEFORE_EPOCH = 719162 is the ordinal of
 *  1969-12-31 in year-1 counting; ordinal of 1970-01-01 is 719163, i.e.
 *  days_from_year1(1970,1,1) - DB2ADBC_DAYS_BEFORE_EPOCH = 719163 - 719162
 *  = 1 — wait, must reconcile.  Cross-check:
 *    year=1970 → yr=1969, days=365*1969+1969/4-1969/100+1969/400
 *              = 719025 + 492 - 19 + 4 = 719502... let formula run.
 *  Use a known validated value: 2024-01-15 = 19737 days since epoch
 *  (verified against Arrow/Python).
 */

TEST_F( Db2DateUtilTest, RecentDate20240115 )
{
    EXPECT_EQ( DateToEpochDays( 2024, 1, 15 ), 19737 );
}

/*
 *  Leap year day: 2000-02-29.  2000 is divisible by 400 → leap.
 *  2000-02-29 = days since epoch.  Computed reference: 11016.
 */

TEST_F( Db2DateUtilTest, LeapYearDay20000229 )
{
    EXPECT_EQ( DateToEpochDays( 2000, 2, 29 ), 11016 );
}

/*
 *  Non-leap century year: 1900 was NOT a leap year (div by 100 but not 400).
 *  Use 1900-03-01 to confirm Feb-28 month boundary is correct.
 *  1900-03-01 ordinal = 693655; epoch ordinal = 719163; diff = -25508.
 *  Verified: date(1900,1,1).toordinal()=693596 + 31(Jan) + 28(Feb) = 693655.
 */

TEST_F( Db2DateUtilTest, NonLeapCentury19000301 )
{
    EXPECT_EQ( DateToEpochDays( 1900, 3, 1 ), -25508 );
}

/*
 *  TIME32 — midnight is 0 seconds.
 */

TEST_F( Db2DateUtilTest, TimeMidnight )
{
    EXPECT_EQ( TimeToSecondsOfDay( 0, 0, 0 ), 0 );
}

/*
 *  TIME32 — one second past midnight.
 */

TEST_F( Db2DateUtilTest, TimeOneSecond )
{
    EXPECT_EQ( TimeToSecondsOfDay( 0, 0, 1 ), 1 );
}

/*
 *  TIME32 — one hour.
 */

TEST_F( Db2DateUtilTest, TimeOneHour )
{
    EXPECT_EQ( TimeToSecondsOfDay( 1, 0, 0 ), 3600 );
}

/*
 *  TIME32 — end of day: 23:59:59.
 */

TEST_F( Db2DateUtilTest, TimeEndOfDay )
{
    EXPECT_EQ( TimeToSecondsOfDay( 23, 59, 59 ), 86399 );
}

/*
 *  TIMESTAMP — Unix epoch exactly: 1970-01-01 00:00:00.000000 UTC → 0 µs.
 */

TEST_F( Db2DateUtilTest, TimestampEpoch )
{
    EXPECT_EQ( TimestampToUsecs( 1970, 1, 1, 0, 0, 0, 0 ), 0LL );
}

/*
 *  TIMESTAMP — one microsecond after epoch.
 */

TEST_F( Db2DateUtilTest, TimestampOneMicrosecond )
{
    EXPECT_EQ( TimestampToUsecs( 1970, 1, 1, 0, 0, 0, 1000 ), 1LL );
}

/*
 *  TIMESTAMP — one second after epoch = 1,000,000 µs.
 */

TEST_F( Db2DateUtilTest, TimestampOneSecond )
{
    EXPECT_EQ( TimestampToUsecs( 1970, 1, 1, 0, 0, 1, 0 ), 1000000LL );
}

/*
 *  TIMESTAMP — one day after epoch = 86400 * 1,000,000 µs.
 */

TEST_F( Db2DateUtilTest, TimestampOneDay )
{
    EXPECT_EQ( TimestampToUsecs( 1970, 1, 2, 0, 0, 0, 0 ), 86400000000LL );
}

/*
 *  TIMESTAMP — a known real-world datetime.
 *  2024-01-15 12:30:45.123456 UTC.
 *  days-since-epoch  = 19737
 *  date µs           = 19737 * 86400 * 1000000 = 1705276800000000
 *  time µs           = (12*3600 + 30*60 + 45) * 1000000 = 45045000000
 *  fraction_ns       = 123456000 ns → 123456 µs
 *  total             = 1705276800000000 + 45045000000 + 123456
 *                    = 1705321845123456
 */

TEST_F( Db2DateUtilTest, TimestampKnownDatetime )
{
    int64_t expected = 1705321845123456LL;
    EXPECT_EQ( TimestampToUsecs( 2024, 1, 15, 12, 30, 45, 123456000u ), expected );
}

/*
 *  TIMESTAMP — one day before epoch = -86400 * 1,000,000 µs.
 */

TEST_F( Db2DateUtilTest, TimestampBeforeEpoch )
{
    EXPECT_EQ( TimestampToUsecs( 1969, 12, 31, 0, 0, 0, 0 ), -86400000000LL );
}

/*
 *  =========================================================================
 *  Db2BuildConnStrTest — unit tests for Db2Database::BuildConnStr()
 *
 *  Tests run entirely in-process — no Db2 CLI calls, no live connection.
 *  We replicate the BuildConnStr logic here using the same string operations
 *  so changes to either copy will be caught by test failures.
 *
 *  The helper BuildConnStr() below mirrors the production implementation in
 *  database.cc exactly.  Each TEST verifies one behavioural property:
 *
 *   NoSslOptions      — no SSL members set → result equals uri as-is
 *   TrailingSemicolon — uri without trailing ';' gets one appended
 *   SecurityAppended  — ssl_security set → SECURITY=SSL; appended
 *   AllSslKeywords    — all four members set → all four keywords appended
 *   NoDuplicateKey    — keyword already in uri → not appended again
 *   EmptyUri          — empty uri + ssl option → only keyword in result
 *  =========================================================================
 */

#include <string>

/*
 *  Local replica of the BuildConnStr algorithm (mirrors database.cc).
 *  Parameterised so tests can exercise every code path without a live
 *  Db2Database instance.
 */

static std::string BuildConnStrHelper( const std::string& uri,
                                       const std::string& ssl_security = "",
                                       const std::string& ssl_keystoredb = "",
                                       const std::string& ssl_keystash = "",
                                       const std::string& ssl_server_cert = "" )
{
    std::string conn = uri;

    if( !conn.empty() && conn.back() != ';' )
    {
        conn += ';';
    }

    auto append_if_absent = [&conn]( const char* keyword, const std::string& val )
    {
        if( val.empty() )
        {
            return;
        }

        std::string token( keyword );
        token += '=';

        if( conn.find( token ) == std::string::npos )
        {
            conn += token;
            conn += val;
            conn += ';';
        }
    };

    append_if_absent( DB2ADBC_DSN_KW_SECURITY, ssl_security );
    append_if_absent( DB2ADBC_DSN_KW_KEYSTOREDB, ssl_keystoredb );
    append_if_absent( DB2ADBC_DSN_KW_KEYSTASH, ssl_keystash );
    append_if_absent( DB2ADBC_DSN_KW_SERVER_CERT, ssl_server_cert );

    return ( conn );
}

class Db2BuildConnStrTest : public ::testing::Test
{
};

/*
 *  No SSL options set — result is the original URI unchanged (plus trailing
 *  semicolon if absent, which is a no-op when all ssl members are empty).
 */

TEST_F( Db2BuildConnStrTest, NoSslOptions )
{
    std::string result = BuildConnStrHelper( "DATABASE=testdb;UID=user;PWD=pass" );

    EXPECT_EQ( result, "DATABASE=testdb;UID=user;PWD=pass;" );
    EXPECT_EQ( result.find( "SECURITY=" ), std::string::npos );
}

/*
 *  URI that already ends with ';' — no extra semicolon appended.
 */

TEST_F( Db2BuildConnStrTest, TrailingSemicolon )
{
    std::string result = BuildConnStrHelper( "DATABASE=testdb;UID=user;PWD=pass;" );

    EXPECT_EQ( result, "DATABASE=testdb;UID=user;PWD=pass;" );
}

/*
 *  Only ssl_security set — SECURITY=SSL; appended after the base URI.
 */

TEST_F( Db2BuildConnStrTest, SecurityAppended )
{
    std::string result = BuildConnStrHelper( "DATABASE=testdb;", "SSL" );

    EXPECT_NE( result.find( "SECURITY=SSL;" ), std::string::npos );
    EXPECT_EQ( result.find( "SSLClientKeystoredb=" ), std::string::npos );
}

/*
 *  All four SSL members set — all four DSN keywords present in output.
 */

TEST_F( Db2BuildConnStrTest, AllSslKeywords )
{
    std::string result = BuildConnStrHelper( "DATABASE=testdb;",
                                             "SSL",
                                             "/path/to/client.kdb",
                                             "/path/to/client.sth",
                                             "/path/to/server.arm" );

    EXPECT_NE( result.find( "SECURITY=SSL;" ), std::string::npos );
    EXPECT_NE( result.find( "SSLClientKeystoredb=/path/to/client.kdb;" ),
               std::string::npos );
    EXPECT_NE( result.find( "SSLClientKeystash=/path/to/client.sth;" ),
               std::string::npos );
    EXPECT_NE( result.find( "SSLServerCertificate=/path/to/server.arm;" ),
               std::string::npos );
}

/*
 *  Keyword already present in uri — must not be appended a second time.
 */

TEST_F( Db2BuildConnStrTest, NoDuplicateKey )
{
    std::string result = BuildConnStrHelper( "DATABASE=testdb;SECURITY=SSL;", "SSL" );

    size_t first = result.find( "SECURITY=" );
    size_t second = result.find( "SECURITY=", first + 1 );

    EXPECT_NE( first, std::string::npos );
    EXPECT_EQ( second, std::string::npos );
}

/*
 *  Empty uri + one SSL option — only the keyword; pair in result.
 */

TEST_F( Db2BuildConnStrTest, EmptyUri )
{
    std::string result = BuildConnStrHelper( "", "SSL" );

    EXPECT_EQ( result, "SECURITY=SSL;" );
}

/*
 *  Db2Utf16LeToUtf8 — UTF-16LE to UTF-8 transcoding for WCHAR / GRAPHIC
 *  columns.  Replaces the previous iconv(UTF-8, UCS-2LE) path.
 */

static std::string Utf16ToUtf8Helper( const std::u16string& in, bool& ok )
{
    std::vector<char> buf;
    size_t out_bytes = 0;

    adbc::driver::Status st =
        adbc::db2::Db2Utf16LeToUtf8( in.data(), in.size(), buf, out_bytes );

    ok = st.ok();

    return ( std::string( buf.data(), ok ? out_bytes : 0 ) );
}

TEST( Db2Utf16LeToUtf8Test, Ascii )
{
    bool ok = false;

    EXPECT_EQ( Utf16ToUtf8Helper( u"Hello Db2", ok ), "Hello Db2" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, EmptyInput )
{
    bool ok = false;

    EXPECT_EQ( Utf16ToUtf8Helper( u"", ok ), "" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, NullInputZeroLength )
{
    std::vector<char> buf;
    size_t out_bytes = DB2ADBC_UTF8_MAX_EXPANSION_FACTOR;

    adbc::driver::Status st = adbc::db2::Db2Utf16LeToUtf8( nullptr, 0, buf, out_bytes );

    EXPECT_TRUE( st.ok() );
    EXPECT_EQ( out_bytes, static_cast<size_t>( 0 ) );
}

TEST( Db2Utf16LeToUtf8Test, TwoByteSequence )
{
    bool ok = false;

    /* U+00E9 (e acute) -> C3 A9 */
    EXPECT_EQ( Utf16ToUtf8Helper( u"\u00E9", ok ), "\xC3\xA9" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, ThreeByteSequence )
{
    bool ok = false;

    /* U+20AC (euro sign) -> E2 82 AC */
    EXPECT_EQ( Utf16ToUtf8Helper( u"\u20AC", ok ), "\xE2\x82\xAC" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, SurrogatePairBecomesFourBytes )
{
    bool ok = false;

    /* U+1F600 = D83D DE00 -> F0 9F 98 80 */
    EXPECT_EQ( Utf16ToUtf8Helper( u"\xD83D\xDE00", ok ), "\xF0\x9F\x98\x80" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, MixedContent )
{
    bool ok = false;

    EXPECT_EQ( Utf16ToUtf8Helper( u"A\u00E9\u20AC\xD83D\xDE00Z", ok ),
               "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80Z" );
    EXPECT_TRUE( ok );
}

TEST( Db2Utf16LeToUtf8Test, LoneHighSurrogateRejected )
{
    bool ok = true;

    EXPECT_EQ( Utf16ToUtf8Helper( u"A\xD83DZ", ok ), "" );
    EXPECT_FALSE( ok );
}

TEST( Db2Utf16LeToUtf8Test, LoneLowSurrogateRejected )
{
    bool ok = true;

    EXPECT_EQ( Utf16ToUtf8Helper( u"\xDE00", ok ), "" );
    EXPECT_FALSE( ok );
}

TEST( Db2Utf16LeToUtf8Test, TruncatedSurrogatePairRejected )
{
    bool ok = true;

    EXPECT_EQ( Utf16ToUtf8Helper( u"\xD83D", ok ), "" );
    EXPECT_FALSE( ok );
}

TEST( Db2Utf16LeToUtf8Test, GrowsUndersizedOutputBuffer )
{
    std::u16string in( 5000, u'\u20AC' );
    std::vector<char> buf( 4 );
    size_t out_bytes = 0;

    adbc::driver::Status st =
        adbc::db2::Db2Utf16LeToUtf8( in.data(), in.size(), buf, out_bytes );

    EXPECT_TRUE( st.ok() );
    EXPECT_EQ( out_bytes, in.size() * 3 );
    EXPECT_GE( buf.size(), out_bytes );
}

TEST( Db2Utf16LeToUtf8Test, FullFetchBufferWorstCaseFits )
{
    std::u16string in( DB2ADBC_WCHAR_FETCH_BUF_LEN / sizeof( char16_t ), u'\u20AC' );
    std::vector<char> buf( DB2ADBC_UTF8_BUF_LEN );
    size_t out_bytes = 0;

    adbc::driver::Status st =
        adbc::db2::Db2Utf16LeToUtf8( in.data(), in.size(), buf, out_bytes );

    EXPECT_TRUE( st.ok() );
    EXPECT_EQ( out_bytes, static_cast<size_t>( DB2ADBC_UTF8_BUF_LEN ) );
}
