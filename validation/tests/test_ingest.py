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
from adbc_drivers_validation.tests.ingest import TestIngest as BaseTestIngest
from adbc_drivers_validation.tests.ingest import generate_tests

from . import db2


def pytest_generate_tests(metafunc) -> None:
    return generate_tests(db2.QUIRKS, metafunc)


class TestIngest(BaseTestIngest):
    @pytest.mark.skip(
        reason="Ingestion creates fixed-size VARCHAR/VARBINARY columns that truncate long values."
    )
    def test_create_long_values(self, driver, conn, long_values) -> None:
        return super().test_create_long_values(driver, conn, long_values)

    @pytest.mark.skip(
        reason="The Db2 driver ingests dictionary indices instead of their values."
    )
    def test_create_dictionary(self, driver, conn, query) -> None:
        return super().test_create_dictionary(driver, conn, query)
