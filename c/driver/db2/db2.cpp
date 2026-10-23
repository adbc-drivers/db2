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

#include <arrow-adbc/adbc.h>

#include "driver/framework/base_driver.h"

#include "connection.h"
#include "database.h"
#include "statement.h"

namespace adbc::db2
{
/*Take the generic Driver template from the framework, and stamp it with our three
 concrete classes. The result is a fully-specialised type called Db2Driver.
*/
using Db2Driver = adbc::driver::Driver<Db2Database, Db2Connection, Db2Statement>;

} // end namespace adbc::db2

// ---- ADBC C entry points ------------------------------------------------
//
// Each function is a thin wrapper that delegates to the CRTP Driver template.
// No logic lives here — all behaviour is in Db2Database, Db2Connection,
// and Db2Statement.

#if !defined( ADBC_NO_COMMON_ENTRYPOINTS )

// ---- Database -----------------------------------------------------------

/**************************************************************************
 *  Function Name = AdbcDatabaseNew
 *  Descriptive Name = Allocate and initialize an uninitialized AdbcDatabase
 *  Function = C entry point for creating a new Db2 database instance.
 *  Input = database — pointer to AdbcDatabase struct to initialize
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseNew( struct AdbcDatabase* database, struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CNew<>( database, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseInit
 *  Descriptive Name = Initialize a database instance
 *  Function = C entry point for initializing the Db2 CLI environment.
 *  Input = database — pointer to allocated AdbcDatabase struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseInit( struct AdbcDatabase* database, struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CDatabaseInit( database, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseRelease
 *  Descriptive Name = Release a database instance
 *  Function = C entry point for freeing Db2 CLI database resources.
 *  Input = database — pointer to AdbcDatabase struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseRelease( struct AdbcDatabase* database,
                                    struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CRelease<>( database, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseSetOption
 *  Descriptive Name = Set string option on database
 *  Function = C entry point for configuring database string options.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *          value — option value string
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseSetOption( struct AdbcDatabase* database,
                                      const char* key,
                                      const char* value,
                                      struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOption<>( database, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseGetOption
 *  Descriptive Name = Get string option from database
 *  Function = C entry point for querying database string options.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *  Output = value — buffer to receive option string
 *           length — length of returned value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseGetOption( struct AdbcDatabase* database,
                                      const char* key,
                                      char* value,
                                      size_t* length,
                                      struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOption<>( database, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseSetOptionInt
 *  Descriptive Name = Set integer option on database
 *  Function = C entry point for setting int64 database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *          value — integer option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseSetOptionInt( struct AdbcDatabase* database,
                                         const char* key,
                                         int64_t value,
                                         struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionInt<>( database, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseSetOptionDouble
 *  Descriptive Name = Set double option on database
 *  Function = C entry point for setting floating-point database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *          value — double option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseSetOptionDouble( struct AdbcDatabase* database,
                                            const char* key,
                                            double value,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionDouble<>( database, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseSetOptionBytes
 *  Descriptive Name = Set byte buffer option on database
 *  Function = C entry point for setting binary database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *          value — byte buffer
 *          length — length of byte buffer
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseSetOptionBytes( struct AdbcDatabase* database,
                                           const char* key,
                                           const uint8_t* value,
                                           size_t length,
                                           struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionBytes<>( database, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseGetOptionInt
 *  Descriptive Name = Get integer option from database
 *  Function = C entry point for querying int64 database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *  Output = value — pointer to receive int64 value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseGetOptionInt( struct AdbcDatabase* database,
                                         const char* key,
                                         int64_t* value,
                                         struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionInt<>( database, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseGetOptionDouble
 *  Descriptive Name = Get double option from database
 *  Function = C entry point for querying double database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *  Output = value — pointer to receive double value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseGetOptionDouble( struct AdbcDatabase* database,
                                            const char* key,
                                            double* value,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionDouble<>( database, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcDatabaseGetOptionBytes
 *  Descriptive Name = Get byte buffer option from database
 *  Function = C entry point for querying binary database option.
 *  Input = database — pointer to AdbcDatabase struct
 *          key — option key string
 *  Output = value — buffer to receive byte data
 *           length — length of received data
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcDatabaseGetOptionBytes( struct AdbcDatabase* database,
                                           const char* key,
                                           uint8_t* value,
                                           size_t* length,
                                           struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionBytes<>( database, key, value, length, error );
}

// ---- Connection ---------------------------------------------------------

/**************************************************************************
 *  Function Name = AdbcConnectionNew
 *  Descriptive Name = Allocate and initialize an uninitialized AdbcConnection
 *  Function = C entry point for creating a new Db2 connection instance.
 *  Input = connection — pointer to AdbcConnection struct to initialize
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionNew( struct AdbcConnection* connection,
                                  struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CNew<>( connection, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionInit
 *  Descriptive Name = Initialize and establish a database connection
 *  Function = C entry point for establishing a connection to IBM Db2.
 *  Input = connection — pointer to allocated AdbcConnection struct
 *          database — pointer to initialized AdbcDatabase struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionInit( struct AdbcConnection* connection,
                                   struct AdbcDatabase* database,
                                   struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionInit( connection, database, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionRelease
 *  Descriptive Name = Close and release a database connection
 *  Function = C entry point for closing connection and freeing CLI resources.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionRelease( struct AdbcConnection* connection,
                                      struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CRelease<>( connection, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionCommit
 *  Descriptive Name = Commit active transaction on connection
 *  Function = C entry point for committing Db2 transaction.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionCommit( struct AdbcConnection* connection,
                                     struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionCommit( connection, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionRollback
 *  Descriptive Name = Rollback active transaction on connection
 *  Function = C entry point for rolling back Db2 transaction.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionRollback( struct AdbcConnection* connection,
                                       struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionRollback( connection, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionCancel
 *  Descriptive Name = Cancel operations on connection
 *  Function = C entry point for cancelling in-flight operations.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionCancel( struct AdbcConnection* connection,
                                     struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionCancel( connection, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionSetOption
 *  Descriptive Name = Set string option on connection
 *  Function = C entry point for configuring connection options.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *          value — option value string
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionSetOption( struct AdbcConnection* connection,
                                        const char* key,
                                        const char* value,
                                        struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOption<>( connection, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetOption
 *  Descriptive Name = Get string option from connection
 *  Function = C entry point for querying connection string options.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *  Output = value — buffer to receive string value
 *           length — length of returned value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetOption( struct AdbcConnection* connection,
                                        const char* key,
                                        char* value,
                                        size_t* length,
                                        struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOption<>( connection, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionSetOptionInt
 *  Descriptive Name = Set integer option on connection
 *  Function = C entry point for setting int64 connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *          value — integer option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionSetOptionInt( struct AdbcConnection* connection,
                                           const char* key,
                                           int64_t value,
                                           struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionInt<>( connection, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionSetOptionDouble
 *  Descriptive Name = Set double option on connection
 *  Function = C entry point for setting floating-point connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *          value — double option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionSetOptionDouble( struct AdbcConnection* connection,
                                              const char* key,
                                              double value,
                                              struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionDouble<>( connection, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionSetOptionBytes
 *  Descriptive Name = Set byte buffer option on connection
 *  Function = C entry point for setting binary connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *          value — byte buffer
 *          length — length of byte buffer
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionSetOptionBytes( struct AdbcConnection* connection,
                                             const char* key,
                                             const uint8_t* value,
                                             size_t length,
                                             struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionBytes<>(
        connection, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetOptionInt
 *  Descriptive Name = Get integer option from connection
 *  Function = C entry point for querying int64 connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *  Output = value — pointer to receive int64 value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetOptionInt( struct AdbcConnection* connection,
                                           const char* key,
                                           int64_t* value,
                                           struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionInt<>( connection, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetOptionDouble
 *  Descriptive Name = Get double option from connection
 *  Function = C entry point for querying double connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *  Output = value — pointer to receive double value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetOptionDouble( struct AdbcConnection* connection,
                                              const char* key,
                                              double* value,
                                              struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionDouble<>( connection, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetOptionBytes
 *  Descriptive Name = Get byte buffer option from connection
 *  Function = C entry point for querying binary connection option.
 *  Input = connection — pointer to AdbcConnection struct
 *          key — option key string
 *  Output = value — buffer to receive byte data
 *           length — length of received data
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetOptionBytes( struct AdbcConnection* connection,
                                             const char* key,
                                             uint8_t* value,
                                             size_t* length,
                                             struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionBytes<>(
        connection, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetInfo
 *  Descriptive Name = Get metadata about database and driver
 *  Function = C entry point for querying ADBC GetInfo metadata.
 *  Input = connection — pointer to AdbcConnection struct
 *          info_codes — array of info codes
 *          info_codes_length — number of codes
 *  Output = stream — ArrowArrayStream to export info stream into
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetInfo( struct AdbcConnection* connection,
                                      const uint32_t* info_codes,
                                      size_t info_codes_length,
                                      struct ArrowArrayStream* stream,
                                      struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionGetInfo(
        connection, info_codes, info_codes_length, stream, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetObjects
 *  Descriptive Name = Query hierarchical database catalog objects
 *  Function = C entry point for querying database catalog objects.
 *  Input = connection — pointer to AdbcConnection struct
 *          depth — catalog depth
 *          catalog — catalog filter
 *          db_schema — schema filter
 *          table_name — table filter
 *          table_types — table types filter
 *          column_name — column filter
 *  Output = stream — ArrowArrayStream to export objects stream into
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetObjects( struct AdbcConnection* connection,
                                         int depth,
                                         const char* catalog,
                                         const char* db_schema,
                                         const char* table_name,
                                         const char** table_types,
                                         const char* column_name,
                                         struct ArrowArrayStream* stream,
                                         struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionGetObjects( connection,
                                                        depth,
                                                        catalog,
                                                        db_schema,
                                                        table_name,
                                                        table_types,
                                                        column_name,
                                                        stream,
                                                        error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetTableSchema
 *  Descriptive Name = Get Arrow schema for a Db2 table
 *  Function = C entry point for retrieving Arrow schema for a named table.
 *  Input = connection — pointer to AdbcConnection struct
 *          catalog — optional catalog filter
 *          db_schema — optional schema filter
 *          table_name — table name
 *  Output = schema — ArrowSchema populated with table schema
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetTableSchema( struct AdbcConnection* connection,
                                             const char* catalog,
                                             const char* db_schema,
                                             const char* table_name,
                                             struct ArrowSchema* schema,
                                             struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionGetTableSchema(
        connection, catalog, db_schema, table_name, schema, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetTableTypes
 *  Descriptive Name = Get supported Db2 table types
 *  Function = C entry point for retrieving list of Db2 table types.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = stream — ArrowArrayStream populated with table types
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetTableTypes( struct AdbcConnection* connection,
                                            struct ArrowArrayStream* stream,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionGetTableTypes( connection, stream, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionGetStatisticNames
 *  Descriptive Name = Get names of database statistics
 *  Function = C entry point for retrieving statistics names.
 *  Input = connection — pointer to AdbcConnection struct
 *  Output = out — ArrowArrayStream populated with statistics
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionGetStatisticNames( struct AdbcConnection* connection,
                                                struct ArrowArrayStream* out,
                                                struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionGetStatisticNames( connection, out, error );
}

/**************************************************************************
 *  Function Name = AdbcConnectionReadPartition
 *  Descriptive Name = Read serialized partition into an Arrow stream
 *  Function = C entry point for reading serialized partitions.
 *  Input = connection — pointer to AdbcConnection struct
 *          serialized_partition — byte buffer of serialized partition
 *          serialized_length — length of serialized partition
 *  Output = out — ArrowArrayStream populated with partition data
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcConnectionReadPartition( struct AdbcConnection* connection,
                                            const uint8_t* serialized_partition,
                                            size_t serialized_length,
                                            struct ArrowArrayStream* out,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CConnectionReadPartition(
        connection, serialized_partition, serialized_length, out, error );
}

// ---- Statement ----------------------------------------------------------

/**************************************************************************
 *  Function Name = AdbcStatementNew
 *  Descriptive Name = Allocate and initialize an uninitialized AdbcStatement
 *  Function = C entry point for creating a new statement on a connection.
 *  Input = connection — pointer to parent AdbcConnection struct
 *          statement — pointer to AdbcStatement struct to initialize
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementNew( struct AdbcConnection* connection,
                                 struct AdbcStatement* statement,
                                 struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementNew( connection, statement, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementRelease
 *  Descriptive Name = Release a statement instance
 *  Function = C entry point for releasing statement handle and resources.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementRelease( struct AdbcStatement* statement,
                                     struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CRelease<>( statement, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementPrepare
 *  Descriptive Name = Prepare SQL statement
 *  Function = C entry point for preparing SQL statement text.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementPrepare( struct AdbcStatement* statement,
                                     struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementPrepare( statement, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementExecuteQuery
 *  Descriptive Name = Execute statement and return Arrow result stream
 *  Function = C entry point for executing query and streaming results.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = output — ArrowArrayStream to export result stream into
 *           rows_affected — optional pointer to receive affected row count
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementExecuteQuery( struct AdbcStatement* statement,
                                          struct ArrowArrayStream* output,
                                          int64_t* rows_affected,
                                          struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementExecuteQuery(
        statement, output, rows_affected, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementExecuteSchema
 *  Descriptive Name = Get result schema without executing query
 *  Function = C entry point for querying result ArrowSchema.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = schema — ArrowSchema populated with query schema
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementExecuteSchema( struct AdbcStatement* statement,
                                           struct ArrowSchema* schema,
                                           struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementExecuteSchema( statement, schema, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementExecutePartitions
 *  Descriptive Name = Execute query and return serialized partitions
 *  Function = C entry point for partitioned query execution.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = schema — ArrowSchema populated with query schema
 *           partitions — AdbcPartitions populated with partition blobs
 *           rows_affected — pointer to receive affected row count
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementExecutePartitions( struct AdbcStatement* statement,
                                               struct ArrowSchema* schema,
                                               struct AdbcPartitions* partitions,
                                               int64_t* rows_affected,
                                               struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementExecutePartitions(
        statement, schema, partitions, rows_affected, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementCancel
 *  Descriptive Name = Cancel in-flight query execution
 *  Function = C entry point for cancelling active statement.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementCancel( struct AdbcStatement* statement,
                                    struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementCancel( statement, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementBind
 *  Descriptive Name = Bind ArrowArray values to statement parameters
 *  Function = C entry point for binding single Arrow batch of parameters.
 *  Input = statement — pointer to AdbcStatement struct
 *          values — ArrowArray of parameter values
 *          schema — ArrowSchema describing parameter types
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementBind( struct AdbcStatement* statement,
                                  struct ArrowArray* values,
                                  struct ArrowSchema* schema,
                                  struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementBind( statement, values, schema, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementBindStream
 *  Descriptive Name = Bind ArrowArrayStream to statement parameters
 *  Function = C entry point for binding a stream of parameter batches.
 *  Input = statement — pointer to AdbcStatement struct
 *          stream — ArrowArrayStream of parameter batches
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementBindStream( struct AdbcStatement* statement,
                                        struct ArrowArrayStream* stream,
                                        struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementBindStream( statement, stream, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementSetSqlQuery
 *  Descriptive Name = Set SQL query text on statement
 *  Function = C entry point for specifying SQL query string.
 *  Input = statement — pointer to AdbcStatement struct
 *          query — null-terminated SQL text
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementSetSqlQuery( struct AdbcStatement* statement,
                                         const char* query,
                                         struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementSetSqlQuery( statement, query, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementGetParameterSchema
 *  Descriptive Name = Get expected parameter schema for prepared statement
 *  Function = C entry point for retrieving prepared statement parameter schema.
 *  Input = statement — pointer to AdbcStatement struct
 *  Output = schema — ArrowSchema populated with parameter schema
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementGetParameterSchema( struct AdbcStatement* statement,
                                                struct ArrowSchema* schema,
                                                struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CStatementGetParameterSchema( statement, schema, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementSetOption
 *  Descriptive Name = Set string option on statement
 *  Function = C entry point for configuring statement option string.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *          value — option value string
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementSetOption( struct AdbcStatement* statement,
                                       const char* key,
                                       const char* value,
                                       struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOption<>( statement, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementGetOption
 *  Descriptive Name = Get string option from statement
 *  Function = C entry point for querying statement option string.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *  Output = value — buffer to receive string value
 *           length — length of returned value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementGetOption( struct AdbcStatement* statement,
                                       const char* key,
                                       char* value,
                                       size_t* length,
                                       struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOption<>( statement, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementSetOptionInt
 *  Descriptive Name = Set integer option on statement
 *  Function = C entry point for configuring int64 statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *          value — integer option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementSetOptionInt( struct AdbcStatement* statement,
                                          const char* key,
                                          int64_t value,
                                          struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionInt<>( statement, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementSetOptionDouble
 *  Descriptive Name = Set double option on statement
 *  Function = C entry point for configuring double statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *          value — floating point option value
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementSetOptionDouble( struct AdbcStatement* statement,
                                             const char* key,
                                             double value,
                                             struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionDouble<>( statement, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementSetOptionBytes
 *  Descriptive Name = Set byte buffer option on statement
 *  Function = C entry point for configuring binary statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *          value — byte buffer
 *          length — length of byte buffer
 *  Output = error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementSetOptionBytes( struct AdbcStatement* statement,
                                            const char* key,
                                            const uint8_t* value,
                                            size_t length,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CSetOptionBytes<>(
        statement, key, value, length, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementGetOptionInt
 *  Descriptive Name = Get integer option from statement
 *  Function = C entry point for querying int64 statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *  Output = value — pointer to receive int64 value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementGetOptionInt( struct AdbcStatement* statement,
                                          const char* key,
                                          int64_t* value,
                                          struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionInt<>( statement, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementGetOptionDouble
 *  Descriptive Name = Get double option from statement
 *  Function = C entry point for querying double statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *  Output = value — pointer to receive double value
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementGetOptionDouble( struct AdbcStatement* statement,
                                             const char* key,
                                             double* value,
                                             struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionDouble<>( statement, key, value, error );
}

/**************************************************************************
 *  Function Name = AdbcStatementGetOptionBytes
 *  Descriptive Name = Get byte buffer option from statement
 *  Function = C entry point for querying binary statement option.
 *  Input = statement — pointer to AdbcStatement struct
 *          key — option key string
 *  Output = value — buffer to receive byte data
 *           length — length of received data
 *           error — optional error output struct
 *  Return Values = ADBC_STATUS_OK on success, error code otherwise
 **************************************************************************/
AdbcStatusCode AdbcStatementGetOptionBytes( struct AdbcStatement* statement,
                                            const char* key,
                                            uint8_t* value,
                                            size_t* length,
                                            struct AdbcError* error )
{
    return adbc::db2::Db2Driver::CGetOptionBytes<>(
        statement, key, value, length, error );
}

#endif /* ADBC_NO_COMMON_ENTRYPOINTS */

// ---- Driver registration ------------------------------------------------
//
// Outside the ADBC_NO_COMMON_ENTRYPOINTS guard: the driver manager loads
// drivers through AdbcDriverInit (or the name-derived AdbcDriverDb2Init),
// so these must be exported even when the common Adbc* wrappers above are
// compiled out to avoid symbol collisions with other statically linked drivers.

extern "C"
{

    /**************************************************************************
     *  Function Name = AdbcDriverInit
     *  Descriptive Name = Entry point for ADBC driver manager
     *  Function = Populates the ADBC driver function table for IBM Db2 driver.
     *  Input = version — ADBC version requested by driver manager
     *          raw_driver — pointer to AdbcDriver struct
     *  Output = error — optional error output struct
     *  Return Values = ADBC_STATUS_OK on success, error code otherwise
     **************************************************************************/
    [[maybe_unused]] ADBC_EXPORT AdbcStatusCode AdbcDriverInit( int version,
                                                                void* raw_driver,
                                                                AdbcError* error )
    {
        return adbc::db2::Db2Driver::Init( version, raw_driver, error );
    }

    /**************************************************************************
     *  Function Name = AdbcDriverDb2Init
     *  Descriptive Name = Explicit entry point for Db2 ADBC driver
     *  Function = Populates the ADBC driver function table for IBM Db2 driver.
     *  Input = version — ADBC version requested by driver manager
     *          raw_driver — pointer to AdbcDriver struct
     *  Output = error — optional error output struct
     *  Return Values = ADBC_STATUS_OK on success, error code otherwise
     **************************************************************************/
    [[maybe_unused]] ADBC_EXPORT AdbcStatusCode AdbcDriverDb2Init( int version,
                                                                   void* raw_driver,
                                                                   AdbcError* error )
    {
        return adbc::db2::Db2Driver::Init( version, raw_driver, error );
    }

} // extern "C"
