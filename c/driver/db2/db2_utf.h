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

#ifndef ADBC_DRIVER_DB2_DB2_UTF_H
#define ADBC_DRIVER_DB2_DB2_UTF_H

#include <cstddef>
#include <vector>

#include "driver/framework/status.h"

#include "db2_constants.h"
#include "db2_errmsg.h"
#include "simdutf/simdutf.h"

namespace adbc::db2
{

/**************************************************************************
 *  Function Name = Db2Utf16LeToUtf8
 *  Descriptive Name = Transcode UTF-16LE to UTF-8
 *  Function = Validates and converts in_units UTF-16LE code units to UTF-8
 *             with simdutf.  Surrogate pairs are decoded to 4-byte UTF-8.
 *             An unpaired surrogate is rejected, not replaced.
 *             out is grown when it is smaller than the worst-case size
 *             (DB2ADBC_UTF8_MAX_EXPANSION_FACTOR bytes per code unit).
 *  Input = in       — UTF-16LE code units (may be null when in_units is 0)
 *          in_units — number of 2-byte code units in in
 *  Output = out       — receives the UTF-8 bytes from index 0
 *           out_bytes — number of UTF-8 bytes written to out
 *  Return Values = ok Status on success; IO Status on invalid UTF-16
 **************************************************************************/
inline adbc::driver::Status Db2Utf16LeToUtf8( const char16_t* in,
                                              size_t in_units,
                                              std::vector<char>& out,
                                              size_t& out_bytes )
{
    adbc::driver::Status st;
    simdutf::result res;
    size_t need = in_units * DB2ADBC_UTF8_MAX_EXPANSION_FACTOR;

    out_bytes = 0;

    if( need > out.size() )
    {
        out.resize( need );
    }

    if( in_units > 0 )
    {
        res = simdutf::convert_utf16le_to_utf8_with_errors( in, in_units, out.data() );

        if( res.is_err() )
        {
            st = adbc::driver::status::IO( DB2ADBC_MSG_WCHAR_TRANSCODE_FAILED );
        }
        else
        {
            out_bytes = res.count;
        }
    }

    return ( st );
}

} // end namespace adbc::db2

#endif // ADBC_DRIVER_DB2_DB2_UTF_H
