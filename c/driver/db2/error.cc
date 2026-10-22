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

#include "error.h"

#include <cstring>
#include <string>

#include <arrow-adbc/adbc.h>

#include "driver/framework/status.h"

#include "db2_constants.h"
#include "db2_errmsg.h"
#include "db2_odbc.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2MakeStatus
 *  Descriptive Name = Construct ADBC Status from Db2 CLI diagnostics
 *  Function = Queries SQLGetDiagRec for all diagnostic records associated
 *             with the handle, formats them with SQLSTATE and native error
 *             codes, and returns an ADBC Status object with SQLSTATE set.
 *  Input = code — ADBC status code (e.g. ADBC_STATUS_IO)
 *          handle_type — SQL_HANDLE_ENV, SQL_HANDLE_DBC, or SQL_HANDLE_STMT
 *          handle — active Db2 CLI handle
 *          fallback_msg — contextual failure message prefix
 *  Output = None
 *  Return Values = Status with diagnostic details and SQLSTATE attached
 **************************************************************************/
Status Db2MakeStatus( AdbcStatusCode code,
                      SQLSMALLINT handle_type,
                      SQLHANDLE handle,
                      const char* fallback_msg )
{
    SQLCHAR sql_state[DB2ADBC_DIAG_STATE_LEN] = { 0 };
    SQLINTEGER native_err = 0;
    SQLCHAR msg_buf[DB2ADBC_DIAG_MSG_BUF_LEN] = { 0 };
    SQLSMALLINT msg_len = 0;
    SQLRETURN rc = SQL_SUCCESS;
    SQLSMALLINT rec_num = 1;
    std::string full_msg;
    std::string first_state;
    bool got_any = false;

    /*
     *  Guard: if the handle is null there is nothing to query.
     */

    if( handle == SQL_NULL_HANDLE )
    {
        return ( Status( code, fallback_msg ) );
    }

    /*
     *  Prepend the fallback message as context so the caller's label
     *  (e.g. "SQLDriverConnect failed") always appears first.
     */

    full_msg = fallback_msg;
    full_msg += " —";

    /*
     *  Loop over all diagnostic records.  SQLGetDiagRec returns SQL_NO_DATA
     *  when there are no more records for this handle.
     */

    for( rec_num = 1;; rec_num++ )
    {
        std::memset( sql_state, 0, sizeof( sql_state ) );
        std::memset( msg_buf, 0, sizeof( msg_buf ) );
        msg_len = 0;
        native_err = 0;

        rc = SQLGetDiagRec( handle_type,
                            handle,
                            rec_num,
                            sql_state,
                            &native_err,
                            msg_buf,
                            static_cast<SQLSMALLINT>( sizeof( msg_buf ) ),
                            &msg_len );

        if( rc == SQL_NO_DATA )
        {
            break;
        }

        if( rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO )
        {
            break;
        }

        got_any = true;

        /*
         *  Save the SQLSTATE from the first record — it is the primary one.
         */

        if( rec_num == 1 )
        {
            first_state = reinterpret_cast<const char*>( sql_state );
        }

        /*
         *  Append " [SQLSTATE] native_code: message text" to the full message.
         */

        full_msg += " [";
        full_msg += reinterpret_cast<const char*>( sql_state );
        full_msg += "] ";
        full_msg += std::to_string( native_err );
        full_msg += ": ";
        full_msg += reinterpret_cast<const char*>( msg_buf );

        /*
         *  Separate multiple records with a semicolon.
         */

        full_msg += ";";

    } // end for( rec_num )

    if( !got_any )
    {
        full_msg += " ";
        full_msg += DB2ADBC_MSG_NO_DIAG;
    }

    /*
     *  Build the Status and attach the primary SQLSTATE.
     */

    Status result( code, full_msg );

    if( !first_state.empty() )
    {
        result.SetSqlState( first_state );
    }

    return ( result );
}

} // end namespace adbc::db2
