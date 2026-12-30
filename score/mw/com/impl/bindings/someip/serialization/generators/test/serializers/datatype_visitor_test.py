# *******************************************************************************
# Copyright (c) 2026 Contributors to the Eclipse Foundation
#
# See the NOTICE file(s) distributed with this work for additional
# information regarding copyright ownership.
#
# This program and the accompanying materials are made available under the
# terms of the Apache License Version 2.0 which is available at
# https://www.apache.org/licenses/LICENSE-2.0
#
# SPDX-License-Identifier: Apache-2.0
# *******************************************************************************

"""Verify visitor generation from shared datatype headers."""

import tempfile
import unittest
from pathlib import Path

from score.ecu_model.data_types.array import ArrayDataType
from score.ecu_model.data_types.common import DataTypeSource
from score.ecu_model.data_types.composite import DataTypeField
from score.ecu_model.data_types.enum import EnumDataType, EnumValue
from score.ecu_model.data_types.primitives import PrimitiveDataType
from score.ecu_model.data_types.struct import StructDataType
from score.ecu_model.data_types.typedef import TypedefDataType
from score.ecu_model.model import ModelRegistry
from score.generators.cpp_datatypes.datatypes.datatype_utils import DatatypeUtils
from score.mw.com.impl.bindings.someip.serialization.generators.src.serializers.serializer_generator import (
    _datatype_header_callback,
)


class DatatypeVisitorTest(unittest.TestCase):
    """Verify visitor generation from shared datatype headers."""

    def setUp(self):
        """Isolate model objects registered during each test."""
        ModelRegistry.elements.clear()
        self.addCleanup(ModelRegistry.elements.clear)

    def test_struct_preserves_field_order_and_renders_primitive_members(self):
        """Primitive fields use direct types with deduplicated definition includes."""
        record = StructDataType(
            name="Record",
            namespace="example",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="count", data_type=PrimitiveDataType.UINT16),
                DataTypeField(name="enabled", data_type=PrimitiveDataType.BOOL),
                DataTypeField(name="text", data_type=PrimitiveDataType.STRING),
            ],
        )
        with tempfile.TemporaryDirectory() as temporary_directory:
            output_dir = Path(temporary_directory)
            DatatypeUtils.build_type_registry([record], _datatype_header_callback(output_dir, {}))
            content = (output_dir / "datatype_headers/example/Record.h").read_text(encoding="utf-8")
            self.assertIn(
                "struct Record {\n    std::uint16_t count;\n    bool enabled;\n    score::cpp::pmr::string text;\n};",
                content,
            )
            self.assertNotIn("SCORE_STRUCT_VISITABLE", content)
            self.assertNotIn("static_reflection_with_serialization", content)
            visitor = (output_dir / "datatype_visitors/example/Record.h").read_text(encoding="utf-8")
            macro = "SCORE_STRUCT_VISITABLE(Record, count, enabled, text)"
            self.assertEqual(visitor.count(macro), 1)
            self.assertEqual(
                visitor.count('#include "static_reflection_with_serialization/visitor/visit_as_struct.h"'), 1
            )
            self.assertLess(visitor.index("namespace example {"), visitor.index(macro))
            self.assertLess(visitor.index(macro), visitor.index("}  // namespace example"))

    def test_struct_named_fields_share_dependencies_and_render_usage_aliases(self):
        """Nested type references emit once before their owners and retain field order."""
        mode = EnumDataType(
            name="Mode",
            namespace="shared",
            source_kind=DataTypeSource.FRANCA,
            values=[EnumValue(name="Idle", value=0)],
        )
        child = StructDataType(
            name="Child",
            namespace="shared",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="mode", data_type=mode)],
        )
        child_alias = TypedefDataType(
            name="ChildAlias",
            namespace="example",
            source_kind=DataTypeSource.FRANCA,
            data_type=child,
        )
        parent = StructDataType(
            name="Parent",
            namespace="example",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="first", data_type=child_alias),
                DataTypeField(name="second", data_type=child),
                DataTypeField(name="third", data_type=child),
                DataTypeField(name="mode", data_type=mode),
            ],
        )
        with tempfile.TemporaryDirectory() as temporary_directory:
            output_dir = Path(temporary_directory)

            DatatypeUtils.build_type_registry([parent], _datatype_header_callback(output_dir, {}))

            content = (output_dir / "datatype_headers/example/Parent.h").read_text(encoding="utf-8")
            self.assertIn("    ::example::ChildAlias first;", content)
            self.assertIn("    ::shared::Child second;", content)
            self.assertIn("    ::shared::Mode mode;", content)
            self.assertEqual(content.count('#include "datatype_headers/shared/Child.h"'), 1)
            visitor = (output_dir / "datatype_visitors/example/Parent.h").read_text(encoding="utf-8")
            self.assertIn("SCORE_STRUCT_VISITABLE(Parent, first, second, third, mode)", visitor)
            self.assertEqual(visitor.count('#include "datatype_visitors/shared/Child.h"'), 1)
            child_content = (output_dir / "datatype_visitors/shared/Child.h").read_text(encoding="utf-8")
            self.assertEqual(child_content.count("SCORE_STRUCT_VISITABLE(Child, mode)"), 1)
            for path in ("datatype_headers/example/ChildAlias.h", "datatype_headers/shared/Mode.h"):
                dependency_content = (output_dir / path).read_text(encoding="utf-8")
                self.assertNotIn("SCORE_STRUCT_VISITABLE", dependency_content)
                self.assertNotIn("static_reflection_with_serialization", dependency_content)
            self.assertEqual(len(list(output_dir.rglob("*.h"))), 6)
            self.assertEqual(
                sorted(str(path.relative_to(output_dir)) for path in (output_dir / "datatype_visitors").rglob("*.h")),
                ["datatype_visitors/example/Parent.h", "datatype_visitors/shared/Child.h"],
            )

    def test_visitor_dependencies_propagate_through_aliases_and_arrays(self):
        child = StructDataType(
            name="Child",
            source_kind=DataTypeSource.FRANCA,
            fields=[DataTypeField(name="number", data_type=PrimitiveDataType.UINT16)],
        )
        alias = TypedefDataType(name="Alias", source_kind=DataTypeSource.FRANCA, data_type=child)
        array = ArrayDataType(
            name="Children",
            source_kind=DataTypeSource.FRANCA,
            data_type=alias,
            dimension_min=2,
            dimension_max=2,
        )
        for field_type in (alias, array):
            with self.subTest(field_type=field_type.name), tempfile.TemporaryDirectory() as temporary_directory:
                record = StructDataType(
                    name="Record",
                    source_kind=DataTypeSource.FRANCA,
                    fields=[DataTypeField(name="value", data_type=field_type)],
                )
                output_dir = Path(temporary_directory)
                DatatypeUtils.build_type_registry([record], _datatype_header_callback(output_dir, {}))
                visitor = (output_dir / "datatype_visitors/Record.h").read_text(encoding="utf-8")
                self.assertIn('#include "datatype_visitors/Child.h"', visitor)
                self.assertEqual(
                    sorted(path.name for path in (output_dir / "datatype_visitors").glob("*.h")),
                    ["Child.h", "Record.h"],
                )

    def test_struct_inheritance_flattens_fields_and_reuses_parent_headers(self):
        """Local fields precede cached ancestors, preserving cross-namespace type dependencies."""
        count = TypedefDataType(
            name="Count", namespace="shared", source_kind=DataTypeSource.FRANCA, data_type=PrimitiveDataType.UINT16
        )
        mode = EnumDataType(
            name="Mode",
            namespace="shared",
            source_kind=DataTypeSource.FRANCA,
            values=[EnumValue(name="Idle", value=0)],
        )
        ancestor = StructDataType(
            name="Root",
            namespace="base",
            source_kind=DataTypeSource.FRANCA,
            fields=[
                DataTypeField(name="count", data_type=count),
                DataTypeField(name="text", data_type=PrimitiveDataType.STRING),
            ],
        )
        parent = StructDataType(
            name="Middle",
            namespace="base",
            source_kind=DataTypeSource.FRANCA,
            extends=ancestor,
            fields=[DataTypeField(name="mode", data_type=mode)],
        )
        derived = StructDataType(
            name="Record",
            namespace="app",
            source_kind=DataTypeSource.FRANCA,
            extends=parent,
            fields=[
                DataTypeField(name="enabled", data_type=PrimitiveDataType.BOOL),
                DataTypeField(name="other", data_type=count),
            ],
        )
        with tempfile.TemporaryDirectory() as temporary_directory:
            output_dir = Path(temporary_directory)

            DatatypeUtils.build_type_registry(
                [derived], _datatype_header_callback(output_dir, {}), emit_base_headers=False
            )

            content = (output_dir / "datatype_headers/app/Record.h").read_text(encoding="utf-8")
            self.assertIn("struct Record {", content)
            self.assertIn("    ::shared::Mode mode;", content)
            self.assertIn("    ::shared::Count count;", content)
            self.assertIn("    score::cpp::pmr::string text;", content)
            self.assertNotIn("datatype_headers/base/Root.h", content)
            self.assertNotIn("datatype_headers/base/Middle.h", content)
            visitor = (output_dir / "datatype_visitors/app/Record.h").read_text(encoding="utf-8")
            self.assertIn("SCORE_STRUCT_VISITABLE(Record, enabled, other, mode, count, text)", visitor)
            self.assertNotIn("datatype_visitors/base/", visitor)
            self.assertEqual(len(list(output_dir.rglob("*.h"))), 4)
            self.assertFalse((output_dir / "datatype_headers/base").exists())
            self.assertFalse((output_dir / "datatype_visitors/base").exists())


if __name__ == "__main__":
    unittest.main()
