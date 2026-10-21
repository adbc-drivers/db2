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

#ifndef ADBC_DRIVER_DB2_DB2_CONN_CONTROL_H
#define ADBC_DRIVER_DB2_DB2_CONN_CONTROL_H

#include <mutex>

#include "db2_odbc.h"

namespace adbc::db2
{

/*
 *  Db2ConnControl — shared lifetime token
 *
 *  One instance is created per Db2Connection in InitImpl and stored in a
 *  shared_ptr.  The same shared_ptr is copied into every Db2ResultReader
 *  created on that connection.
 *
 *  Protocol:
 *    Connection::ReleaseImpl   — acquires mu, sets alive=false, then calls
 *                                SQLDisconnect + SQLFreeHandle(DBC).
 *    ResultReader::~           — acquires mu, checks alive before calling
 *                                SQLFreeHandle(STMT).  If !alive the DBC
 *                                release has already reclaimed the child
 *                                handle; skip the free to avoid HY010.
 */

struct Db2ConnControl
{
    std::mutex  mu;
    SQLHDBC     hdbc;
    bool        alive;

    Db2ConnControl() :
        hdbc( SQL_NULL_HDBC ),
        alive( false )
    {
    }
};

}  // end namespace adbc::db2

#endif  // ADBC_DRIVER_DB2_DB2_CONN_CONTROL_H
