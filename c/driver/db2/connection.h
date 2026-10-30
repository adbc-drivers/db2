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

#ifndef ADBC_DRIVER_DB2_CONNECTION_H
#define ADBC_DRIVER_DB2_CONNECTION_H

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <arrow-adbc/adbc.h>

#include "driver/framework/base_driver.h" // BaseConnection<T> CRTP base class
#include "driver/framework/status.h"
#include "driver/framework/utility.h" // InfoValue, Result

#include "db2_conn_control.h" // Db2ConnControl shared lifetime token
#include "get_objects.h"      // Db2GetObjectsHelper, GetObjectsHelper

#include "database.h" // needs Db2Database* — connection holds a pointer to it
#include "db2_odbc.h" // SQLHDBC, SQLHENV — Db2 CLI handle types

namespace adbc::db2
{

using adbc::driver::Option;
using adbc::driver::Status; // return type for all our Impl methods,Status is a class — it
                            // holds an error code + message. You create instances of it:
namespace status =
    adbc::driver::status; // adbc::driver::status (lowercase) is a namespace that contains
                          // a collection of free functions — helper functions for
                          // creating Status objects of different error types:

class Db2Connection : public adbc::driver::BaseConnection<Db2Connection>
{
  public:
    [[maybe_unused]] constexpr static std::string_view kErrorPrefix = "[Db2]";

    Db2Connection();
    ~Db2Connection() = default;

    /// Called by the framework after SetOption calls.
    /// parent is the Db2Database* owning the SQLHENV.
    Status InitImpl( void* parent ) override;

    /// Disconnects and frees the SQLHDBC.
    Status ReleaseImpl();

    /// Cancels any in-progress operation on the connection handle.
    Status CancelImpl();

    /// Issues SQL_COMMIT on the connection handle.
    Status CommitImpl();

    /// Issues SQL_ROLLBACK on the connection handle.
    Status RollbackImpl();

    /// Handles ADBC_CONNECTION_OPTION_AUTOCOMMIT; delegates others to base.
    Status SetOptionImpl( std::string_view key, Option value ) override;

    /// Reads current catalog, schema, and autocommit from the connection.
    Result<Option> GetOption( std::string_view key ) override;

    /// Returns the hardcoded list of Db2 table types.
    Status GetTableTypesImpl( struct ArrowArrayStream* out );

    /// Returns driver and vendor metadata for AdbcConnectionGetInfo.
    /// Builds an ArrowArrayStream directly via MakeGetInfoStream.
    /// If codes is empty, all known info values are returned.
    Status GetInfoImpl( const std::vector<uint32_t> codes, struct ArrowArrayStream* out );

    /// Returns an ArrowSchema describing the columns of the named table.
    /// Uses SQLColumns to fetch metadata without executing a query.
    Status GetTableSchemaImpl( std::optional<std::string_view> catalog,
                               std::optional<std::string_view> db_schema,
                               std::string_view table_name,
                               struct ArrowSchema* out );

    /// Implements AdbcConnectionGetObjects — populates out with catalog/
    /// schema/table/column metadata via SQLTables and SQLColumns.
    Status GetObjectsImpl( int c_depth,
                           std::optional<std::string_view> catalog_filter,
                           std::optional<std::string_view> schema_filter,
                           std::optional<std::string_view> table_filter,
                           std::optional<std::string_view> column_filter,
                           const std::vector<std::string_view>& table_types,
                           struct ArrowArrayStream* out );

    /// Returns the SQLHDBC for use by Db2Statement.
    SQLHDBC GetHdbc() const;

    /// Returns the shared connection lifetime token for result readers.
    std::shared_ptr<Db2ConnControl> GetControl() const;

  private:
    Db2Database* database_; ///< non-owning; lifetime managed by AdbcDatabase
    SQLHDBC hdbc_;
    std::shared_ptr<Db2ConnControl>
        control_;     ///< shared with result readers for safe teardown
    bool autocommit_; ///< mirrors SQL_ATTR_AUTOCOMMIT; default true

}; // end class Db2Connection

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_CONNECTION_H
