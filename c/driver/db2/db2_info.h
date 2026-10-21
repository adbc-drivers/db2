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

#ifndef ADBC_DRIVER_DB2_DB2_INFO_H
#define ADBC_DRIVER_DB2_DB2_INFO_H

/*
 *  Human-readable name reported via ADBC_INFO_DRIVER_NAME.
 */
#define DB2ADBC_DRIVER_NAME          "ADBC Db2 Driver"

/*
 *  Semantic version of this driver reported via ADBC_INFO_DRIVER_VERSION.
 *  Bump when releasing a new version.
 */
#define DB2ADBC_DRIVER_VERSION       "0.0.1"

/*
 *  Version of the Arrow C Data Interface / nanoarrow this driver was
 *  built against.  Reported via ADBC_INFO_DRIVER_ARROW_VERSION and
 *  ADBC_INFO_VENDOR_ARROW_VERSION.
 */
#define DB2ADBC_ARROW_VERSION        "21.0.0"

#endif  // ADBC_DRIVER_DB2_DB2_INFO_H
