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

#ifndef ADBC_DRIVER_DB2_DATABASE_H
#define ADBC_DRIVER_DB2_DATABASE_H

#include <string>

#include <arrow-adbc/adbc.h> // ADBC spec types: AdbcStatusCode, AdbcError, etc.

#include "driver/framework/database.h"
#include "driver/framework/status.h"

#include "db2_odbc.h"

namespace adbc::db2
{

using adbc::driver::Option;
using adbc::driver::Result;
using adbc::driver::Status;
namespace status = adbc::driver::status;

class Db2Database : public adbc::driver::Database<Db2Database>
{
public:

    [[maybe_unused]] constexpr static std::string_view kErrorPrefix = "[Db2]";     // A compile-time string constant. The framework uses it to prefix error messages automatically — so every error from this class will read "[Db2] ...". Same in all three classes.

    Db2Database()  = default;
    ~Db2Database() = default;

    Status InitImpl()    override;
    Status ReleaseImpl() override;

    /*
     *  The ADBC spec allows options to be strings, integers, doubles, or byte
     *  arrays.  The framework wraps all four possibilities into one Option
     *  object; call .AsString(), .AsInt(), .AsBool(), or .AsDouble() on it.
     *
     *  Recognised keys:
     *    "uri"                              — Db2 CLI DSN connection string
     *    DB2ADBC_OPT_SSL_SECURITY           — "SSL" to enable TLS
     *    DB2ADBC_OPT_SSL_KEYSTOREDB         — path to client .kdb keystore
     *    DB2ADBC_OPT_SSL_KEYSTASH           — path to keystore .sth stash file
     *    DB2ADBC_OPT_SSL_SERVER_CERT        — path to server .arm certificate
     */
    Status SetOptionImpl(
        std::string_view key,
        Option value ) override;

    SQLHENV GetHenv() const;

    /*
     *  Returns the final Db2 CLI connection string by appending any SSL
     *  keyword=value pairs set via SetOptionImpl to the base uri_.
     *  Keywords already present verbatim in uri_ are not duplicated.
     *  Called by Db2Connection::InitImpl immediately before SQLDriverConnect.
     */
    std::string BuildConnStr() const;

private:

    SQLHENV      henv_            = SQL_NULL_HENV;
    std::string  uri_;
    std::string  ssl_security_;       ///< SECURITY keyword value (e.g. "SSL")
    std::string  ssl_keystoredb_;     ///< SSLClientKeystoredb path
    std::string  ssl_keystash_;       ///< SSLClientKeystash path
    std::string  ssl_server_cert_;    ///< SSLServerCertificate path

};  // end class Db2Database

}  // end namespace adbc::db2

#endif  // ADBC_DRIVER_DB2_DATABASE_H
