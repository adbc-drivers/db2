# Copyright (c) 2026 ADBC Drivers Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#         http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import pytest
from adbc_drivers_validation.tests.connection import (
    TestConnection as BaseTestConnection,
)
from adbc_drivers_validation.tests.connection import generate_tests

from . import db2


def pytest_generate_tests(metafunc) -> None:
    return generate_tests(db2.QUIRKS, metafunc)


class TestConnection(BaseTestConnection):
    @pytest.mark.skip(
        reason="Db2 returns null decimal digits for character columns, conflicting with the validation declaration."
    )
    def test_get_objects_column_xdbc(self, conn, driver, get_objects_table) -> None:
        return super().test_get_objects_column_xdbc(conn, driver, get_objects_table)
