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

#include "database.h"

#include <string>
#include <string_view>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"
#include "error.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2Database::InitImpl
 *  Descriptive Name = Initialise Db2 CLI environment handle
 *  Function = Allocates an SQL_HANDLE_ENV and sets ODBC version to ODBC 3.x.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok() on success, or Db2MakeStatus on error
 **************************************************************************/
Status Db2Database::InitImpl()
{
    SQLRETURN  rc = SQL_SUCCESS;

    rc = SQLAllocHandle( SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv_ );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        henv_ = SQL_NULL_HENV;
        return( Db2MakeStatus(
                    ADBC_STATUS_IO,
                    SQL_HANDLE_ENV,
                    SQL_NULL_HANDLE,
                    DB2ADBC_MSG_ALLOC_ENV_FAILED ) );
    }

    rc = SQLSetEnvAttr(
             henv_,
             SQL_ATTR_ODBC_VERSION,
             (SQLPOINTER) SQL_OV_ODBC3,
             DB2ADBC_ATTR_LEN_IGNORED );
    if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
    {
        Status  err = Db2MakeStatus(
                          ADBC_STATUS_IO,
                          SQL_HANDLE_ENV,
                          henv_,
                          DB2ADBC_MSG_SET_ODBC_VER_FAILED );
        SQLFreeHandle( SQL_HANDLE_ENV, henv_ );
        henv_ = SQL_NULL_HENV;
        return( err );
    }

    return( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Database::ReleaseImpl
 *  Descriptive Name = Release Db2 CLI environment handle
 *  Function = Frees the SQL_HANDLE_ENV allocated during InitImpl.
 *  Input = None
 *  Output = None
 *  Return Values = Status::Ok()
 **************************************************************************/
Status Db2Database::ReleaseImpl()
{
    if( henv_ == SQL_NULL_HENV )
    {
        return( Status::Ok() );
    }

/*
 *  Free the environment handle.  Ignore the return code: if a connection
 *  handle was still allocated against this ENV when the caller invoked
 *  AdbcDatabaseRelease (e.g. Python GC releases objects in non-deterministic
 *  order), Db2 CLI returns SQL_ERROR / HY010 but the ENV is reclaimed by
 *  the OS regardless.  Returning an error here crashes Python's conn.close()
 *  even though the database is effectively shut down.
 */

    SQLFreeHandle( SQL_HANDLE_ENV, henv_ );
    henv_ = SQL_NULL_HENV;

    return( Status::Ok() );
}

/**************************************************************************
 *  Function Name = Db2Database::SetOptionImpl
 *  Descriptive Name = Set database connection option
 *  Function = Stores recognised per-database options (URI, SSL parameters).
 *             Unrecognised keys are forwarded to the framework base class.
 *  Input = key — option key name
 *          value — option value variant
 *  Output = None
 *  Return Values = Status::Ok() on success, or framework error
 **************************************************************************/
Status Db2Database::SetOptionImpl(
    std::string_view key,
    Option value )
{

    std::string_view  sv;

    if( key == "uri" )
    {
        UNWRAP_RESULT( sv, value.AsString() );
        uri_ = std::string( sv );
        return( Status::Ok() );
    }

    if( key == DB2ADBC_OPT_SSL_SECURITY )
    {
        UNWRAP_RESULT( sv, value.AsString() );
        ssl_security_ = std::string( sv );
        return( Status::Ok() );
    }

    if( key == DB2ADBC_OPT_SSL_KEYSTOREDB )
    {
        UNWRAP_RESULT( sv, value.AsString() );
        ssl_keystoredb_ = std::string( sv );
        return( Status::Ok() );
    }

    if( key == DB2ADBC_OPT_SSL_KEYSTASH )
    {
        UNWRAP_RESULT( sv, value.AsString() );
        ssl_keystash_ = std::string( sv );
        return( Status::Ok() );
    }

    if( key == DB2ADBC_OPT_SSL_SERVER_CERT )
    {
        UNWRAP_RESULT( sv, value.AsString() );
        ssl_server_cert_ = std::string( sv );
        return( Status::Ok() );
    }

    return( Base::SetOptionImpl( key, std::move( value ) ) );
}

/**************************************************************************
 *  Function Name = Db2Database::GetHenv
 *  Descriptive Name = Get environment handle
 *  Function = Returns the active SQLHENV allocated during InitImpl.
 *  Input = None
 *  Output = None
 *  Return Values = SQLHENV handle
 **************************************************************************/
SQLHENV Db2Database::GetHenv() const
{
    return( henv_ );
}

/**************************************************************************
 *  Function Name = Db2Database::BuildConnStr
 *  Descriptive Name = Build final connection string with SSL parameters
 *  Function = Assembles the complete Db2 CLI DSN connection string by
 *             starting from uri_ and appending SSL keyword=value pairs.
 *  Input = None
 *  Output = None
 *  Return Values = Formatted connection string
 **************************************************************************/
std::string Db2Database::BuildConnStr() const
{

    std::string  conn;
    conn.reserve( DB2ADBC_SSL_CONN_STR_BUF_LEN );
    conn = uri_;

/*
 *  Ensure the base URI ends with ';' so appended keywords are valid.
 */

    if( !conn.empty() && conn.back() != ';' )
    {
        conn += ';';
    }

/*
 *  Helper lambda: append "KEYWORD=value;" only when KEYWORD= is absent.
 */

    auto append_if_absent = [&conn](
        const char*        keyword,
        const std::string& val )
    {
        if( val.empty() )
        {
            return;
        }

        std::string  token( keyword );
        token += '=';

        if( conn.find( token ) == std::string::npos )
        {
            conn += token;
            conn += val;
            conn += ';';
        }
    };

    append_if_absent( DB2ADBC_DSN_KW_SECURITY,    ssl_security_    );
    append_if_absent( DB2ADBC_DSN_KW_KEYSTOREDB,  ssl_keystoredb_  );
    append_if_absent( DB2ADBC_DSN_KW_KEYSTASH,    ssl_keystash_    );
    append_if_absent( DB2ADBC_DSN_KW_SERVER_CERT, ssl_server_cert_ );

    return( conn );
}

}  // end namespace adbc::db2
