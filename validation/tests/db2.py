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

import re
from pathlib import Path

from adbc_drivers_validation import model, quirks


class Db2Quirks(model.DriverQuirks):
    name = "db2"
    driver = "adbc_driver_db2"
    driver_name = "ADBC Db2 Driver"
    vendor_name = "DB2/LINUXX8664"
    vendor_version = re.compile(r"\d+\.\d+\.\d+")
    short_version = "latest"
    features = model.DriverFeatures(
        connection_get_table_schema=True,
        connection_set_current_catalog=False,
        connection_set_current_schema=False,
        connection_transactions=True,
        get_objects=True,
        get_objects_constraints_foreign=False,
        get_objects_constraints_primary=False,
        get_objects_constraints_unique=False,
        statement_bind=True,
        statement_bulk_ingest=True,
        statement_bulk_ingest_catalog=False,
        statement_bulk_ingest_schema=True,
        statement_bulk_ingest_temporary=False,
        statement_execute_schema=False,
        statement_get_parameter_schema=True,
        statement_prepare=True,
        statement_rows_affected=True,
        current_catalog="TESTDB",
        current_schema="DB2INST1",
        secondary_schema="SECOND_SCHEMA",
        supported_xdbc_fields=[
            "xdbc_data_type",
            "xdbc_type_name",
            "xdbc_column_size",
            "xdbc_decimal_digits",
            "xdbc_nullable",
            "xdbc_is_nullable",
        ],
    )
    setup = model.DriverSetup(
        database={
            "uri": model.FromEnv("DB2_URI"),
        },
        connection={},
        statement={},
    )

    @property
    def queries_paths(self) -> tuple[Path]:
        return (Path(__file__).parent.parent / "queries",)

    def bind_parameter(self, index: int) -> str:
        return "?"

    def is_table_not_found(self, table_name: str | None, error: Exception) -> bool:
        return "42S02" in str(error) or "42704" in str(error)

    def quote_one_identifier(self, identifier: str) -> str:
        identifier = identifier.replace('"', '""')
        return f'"{identifier}"'

    def query_override(self, context: str, default: str) -> str:
        match context:
            case "TestStatement.test_parameter_execute":
                return "SELECT 1 + CAST(? AS INTEGER) FROM SYSIBM.SYSDUMMY1"
            case "TestStatement.test_parameter_schema::1":
                return "SELECT 1 + CAST(? AS INTEGER) FROM SYSIBM.SYSDUMMY1"
            case "TestStatement.test_parameter_schema::2":
                return "SELECT 1 + CAST(? AS INTEGER) + CAST(? AS INTEGER) FROM SYSIBM.SYSDUMMY1"
            case "TestStatement.test_transaction_toggle":
                return "SELECT 1 FROM SYSIBM.SYSDUMMY1"
            case "TestStatement.sample_table":
                return 'CREATE TABLE "sample_table" ("id" INT, "value" VARCHAR(1000))'
            case "TestStatement.test_nonascii_queries":
                return "SELECT 'Hello, 世界 🚀' AS \"greeting\" FROM SYSIBM.SYSDUMMY1"
            case "TestConnection.test_get_table_schema_schema":
                table = self.quote_identifier(
                    self.features.secondary_schema, "test_get_table_schema_schema"
                )
                return f'CREATE TABLE {table} ("spam" INT, "eggs" VARCHAR(1000))'
            case _:
                return default

    def split_statement(self, statement: str) -> list[str]:
        return quirks.split_statement(statement)


QUIRKS = [Db2Quirks()]
