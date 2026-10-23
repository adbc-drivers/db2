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

#ifndef ADBC_DRIVER_DB2_GET_OBJECTS_H
#define ADBC_DRIVER_DB2_GET_OBJECTS_H

#include <deque>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "driver/framework/objects.h"
#include "driver/framework/status.h"

#include "db2_odbc.h"

namespace adbc::db2
{

using adbc::driver::Status;

/// Implements AdbcConnectionGetObjects by querying Db2 catalog metadata.
///
/// Each Load* method allocates a temporary SQLHSTMT, fetches all matching
/// rows into a std::vector, then frees the statement before returning.
/// The corresponding Next* method serves results one-at-a-time from that
/// vector.  This avoids interleaving multiple open cursors.
///
/// Lifecycle (called by BuildGetObjects in the framework):
///   Load()         — no-op; each Load* is self-contained
///   LoadCatalogs() — SQLGetInfo(SQL_DATABASE_NAME) → one catalog
///   LoadSchemas()  — SQLTables with schema LIKE pattern → deduplicated list
///   LoadTables()   — SQLTables with table + type filters
///   LoadColumns()  — SQLColumns with full xdbc metadata
class Db2GetObjectsHelper : public adbc::driver::GetObjectsHelper
{
  public:
    explicit Db2GetObjectsHelper( SQLHDBC hdbc );
    ~Db2GetObjectsHelper() override = default;

    Status Load( adbc::driver::GetObjectsDepth depth,
                 std::optional<std::string_view> catalog_filter,
                 std::optional<std::string_view> schema_filter,
                 std::optional<std::string_view> table_filter,
                 std::optional<std::string_view> column_filter,
                 const std::vector<std::string_view>& table_types ) override;

    Status LoadCatalogs( std::optional<std::string_view> catalog_filter ) override;

    adbc::driver::Result<std::optional<std::string_view>> NextCatalog() override;

    Status LoadSchemas( std::string_view catalog,
                        std::optional<std::string_view> schema_filter ) override;

    adbc::driver::Result<std::optional<std::string_view>> NextSchema() override;

    Status LoadTables( std::string_view catalog,
                       std::string_view schema,
                       std::optional<std::string_view> table_filter,
                       const std::vector<std::string_view>& table_types ) override;

    adbc::driver::Result<std::optional<Table>> NextTable() override;

    Status LoadColumns( std::string_view catalog,
                        std::string_view schema,
                        std::string_view table,
                        std::optional<std::string_view> column_filter ) override;

    adbc::driver::Result<std::optional<Column>> NextColumn() override;

    /// Constraints deferred to a later milestone — always returns nullopt.
    adbc::driver::Result<std::optional<Constraint>> NextConstraint() override;

  private:
    /// Internal storage for one SQLTables row (name + type strings).
    struct TableRow
    {
        std::string name;
        std::string type;
    };

    SQLHDBC hdbc_;

    std::vector<std::string> catalogs_;
    size_t catalog_idx_;

    std::vector<std::string> schemas_;
    size_t schema_idx_;

    std::vector<TableRow> tables_;
    size_t table_idx_;

    std::vector<Column> columns_;
    size_t column_idx_;

    /// Stable string storage for string_views held in Column entries.
    /// std::deque is used because push_back does not invalidate existing
    /// element addresses (unlike std::vector).
    std::deque<std::string> col_names_;
    std::deque<std::string> remarks_;
    std::deque<std::string> type_names_;
    std::deque<std::string> is_nullable_strs_;

}; // end class Db2GetObjectsHelper

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_GET_OBJECTS_H
